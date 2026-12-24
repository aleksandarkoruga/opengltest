
#include "GraphicsEngine.h"

#include <cmath>
#include <cstdlib>

namespace scGraphics{

	namespace {
		constexpr GLuint64 kFenceWaitNs = 1000000000ull; // 1 s: only matters if the GPU hangs

		// true once the GPU has passed the fence (or the wait failed: do not wait forever)
		bool FenceDone(GLsync fence, GLuint64 timeoutNs)
		{
			const GLenum r = glClientWaitSync(fence, GL_SYNC_FLUSH_COMMANDS_BIT, timeoutNs);
			return r == GL_ALREADY_SIGNALED || r == GL_CONDITION_SATISFIED || r == GL_WAIT_FAILED;
		}
	}

	GraphicsEngine::GraphicsEngine(std::string shaderFolderPath, int widthBackBuffer, int heightBackBuffer, int audioVectorSize, int nVectors, int nUniforms, double sampleRate, float viewAspect, WindowPlacement place) :
		m_path(shaderFolderPath),
		m_width(widthBackBuffer),
		m_height(heightBackBuffer),
		m_viewAspect(viewAspect > 0.f ? viewAspect : static_cast<float>(widthBackBuffer) / static_cast<float>(std::max(1, heightBackBuffer))),
		m_place(place),
		m_audioVectorSize(audioVectorSize),
		m_nVectors(nVectors),
		m_nUniforms(nUniforms),
		m_blockDuration(audioVectorSize / (sampleRate > 0.0 ? sampleRate : 48000.0)),
		m_uniforms(nUniforms, 0.f),      // pre-sized: SetData then copies without allocating
		m_frameUniforms(nUniforms, 0.f)
	{
		m_frameRate.store(static_cast<float>(1.0 / m_blockDuration)); // one frame per block until told otherwise
		// Start the thread only now that every member is constructed, and keep the big
		// buffers out of this constructor: it runs on the audio thread.
		m_graphicsThread = std::thread(&GraphicsEngine::RunEngine, this);
	}

	GraphicsEngine::~GraphicsEngine()
	{
		m_programState.store(PROGRAM_STATE::TERMINATE);

		if (m_graphicsThread.joinable()) {
			m_graphicsThread.join(); // Ensure thread finishes cleanup
		}
	}

	void GraphicsEngine::RunEngine()
	{
		const auto presentPeriod = std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double>(1.0 / kPresentHz));

		while (m_programState.load() != PROGRAM_STATE::TERMINATE)
		{
			switch (m_programState.load())
			{
			case PROGRAM_STATE::START:
			{
				if (InitEngine())
				{
					m_blocksSeen = m_blocks.load();
					m_lastFrameTime = m_nextPresent = Clock::now();
					m_nextStats = m_lastFrameTime + std::chrono::seconds(2);
					m_programState.store(PROGRAM_STATE::RUN);
				}
				else
				{
					std::cout << "OpenGLTest: graphics engine failed to start, the UGen outputs silence" << std::endl;
					m_programState.store(PROGRAM_STATE::TERMINATE);
				}
			}
			break;
			case PROGRAM_STATE::RUN:
			{
				// 1. as many shader steps as the frame clock asks for
				double frameDuration = 0.0;
				const int due = FramesDue(frameDuration);
				for (int i = 0; i < due && m_programState.load() == PROGRAM_STATE::RUN; ++i)
					RenderFrame(frameDuration);

				// 2. hand finished read-backs to the audio thread, start one for the newest frame
				RetireReadbacks(false);
				IssueReadback();

				// 3. the window, at its own pace
				const auto now = Clock::now();
				if (now >= m_nextPresent)
				{
					if (m_lastRendered >= 0)
						PresentFrame(m_textures[m_lastRendered]);
					m_window.PollEvents();
					m_nextPresent += presentPeriod;
					if (m_nextPresent < now)
						m_nextPresent = now + presentPeriod;
				}

				if (m_printStats && now >= m_nextStats)
				{
					std::cout << "OpenGLTest: " << m_framesSinceStats / 2 << " frames/s, "
						<< m_readbacksSinceStats / 2 << " read-backs/s";
					if (m_skippedReadbacks)
						std::cout << ", " << m_skippedReadbacks << " read-backs delayed (transfer busy)";
					if (m_droppedFrames)
						std::cout << ", " << m_droppedFrames << " frames dropped (GPU too slow)";
					std::cout << std::endl;
					m_framesSinceStats = m_readbacksSinceStats = m_skippedReadbacks = m_droppedFrames = 0;
					m_nextStats = now + std::chrono::seconds(2);
				}

				// 4. synced to audio and nothing due: wait for the next block
				if (due == 0)
					std::this_thread::sleep_for(std::chrono::microseconds(100));
			}
			break;
			default:
				break;
			}
		}

		TerminateEngine();
	}

	int GraphicsEngine::FramesDue(double& frameDuration)
	{
		const float rate = m_frameRate.load(std::memory_order_relaxed);
		const uint64_t blocks = m_blocks.load(std::memory_order_acquire);
		const uint64_t newBlocks = blocks - m_blocksSeen;
		m_blocksSeen = blocks;

		if (!(rate > 0.f)) // free-running (also for NaN)
		{
			const auto now = Clock::now();
			frameDuration = std::chrono::duration<double>(now - m_lastFrameTime).count();
			m_lastFrameTime = now;
			m_frameCredit = 0.0;
			return 1;
		}

		// frames owed for the audio that arrived; if the GPU falls further behind than the
		// SSBO holds audio, drop the excess (that input is gone anyway) instead of lagging more
		frameDuration = 1.0 / rate;
		m_frameCredit += static_cast<double>(newBlocks) * m_blockDuration * rate;
		const double maxLag = std::max(2.0, rate * m_blockDuration * m_nVectors);
		if (m_frameCredit > maxLag)
		{
			m_droppedFrames += static_cast<long>(m_frameCredit - maxLag);
			m_frameCredit = maxLag;
			if (!m_warnedBehind)
			{
				std::cout << "OpenGLTest: the GPU cannot render " << rate << " frames per second of audio with this shader and size; "
					"dropping frames, so the shader's time runs slower than the sound's" << std::endl;
				m_warnedBehind = true;
			}
		}
		const int due = static_cast<int>(m_frameCredit);
		m_frameCredit -= due;
		return due;
	}

	void GraphicsEngine::SetAuxUniforms(const std::vector<GLint>& locations)
	{
		const size_t n = std::min(locations.size(), m_frameUniforms.size());
		for (size_t i = 0; i < n; ++i)
			if (locations[i] >= 0)
				glUniform1f(locations[i], m_frameUniforms[i]);
	}

	void GraphicsEngine::RenderFrame(double deltaTime)
	{
		const int target = m_frameIdx;
		const int previous = (target + kFeedbackTextures - 1) % kFeedbackTextures;
		const int previous2 = (target + kFeedbackTextures - 2) % kFeedbackTextures;

		// keep at most kFeedbackTextures frames queued on the GPU: without a swap nothing
		// else stops the loop from queueing work far ahead of it
		if (m_renderFences[target])
		{
			FenceDone(m_renderFences[target], kFenceWaitNs);
			glDeleteSync(m_renderFences[target]);
			m_renderFences[target] = nullptr;
		}

		m_simTime += deltaTime;

		glBindFramebuffer(GL_FRAMEBUFFER, m_frameBuffers[target]);
		glViewport(0, 0, m_width, m_height);
		glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
		glClear(GL_COLOR_BUFFER_BIT);

		glUseProgram(m_pShader->GetShaderProgram());

		// previous frame and the one before (sampler units 4 and 5 are set once, in InitEngine)
		glActiveTexture(GL_TEXTURE4);
		glBindTexture(GL_TEXTURE_2D, m_textures[previous]);
		glActiveTexture(GL_TEXTURE5);
		glBindTexture(GL_TEXTURE_2D, m_textures[previous2]);

		if (m_loc.time >= 0)
			glUniform1f(m_loc.time, static_cast<float>(m_simTime));
		if (m_loc.deltaTime >= 0)
			glUniform1f(m_loc.deltaTime, static_cast<float>(deltaTime));

		// SSBO data and uniforms: only while holding the flag, and only release it if we took it
		auto expected = MEMSTATE::READY;
		if (m_bSSBO.compare_exchange_strong(expected, MEMSTATE::READING))
		{
			m_pShader->CommitData();
			m_frameUniforms = m_uniforms; // same size, no allocation
			m_committedIdx = m_cpyIdx.load(std::memory_order_relaxed); // the index that goes with this data
			m_bSSBO.store(MEMSTATE::READY);
		}
		if (m_loc.lastWriteIdx >= 0)
			glUniform1i(m_loc.lastWriteIdx, m_committedIdx * m_audioVectorSize);
		SetAuxUniforms(m_auxLocations);

		glBindVertexArray(m_VAO);
		glDrawElements(GL_TRIANGLES, 6, GL_UNSIGNED_INT, 0);
		glBindVertexArray(0);

		m_renderFences[target] = glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0);
		m_lastRendered = target;
		m_frameIdx = (target + 1) % kFeedbackTextures;
		m_newFrame = true;
		++m_framesSinceStats;
	}

	void GraphicsEngine::IssueReadback()
	{
		// only the newest frame, and at most once per audio block: the audio thread takes
		// one frame per block, more read-backs would only cost bandwidth
		const uint64_t blocks = m_blocks.load(std::memory_order_relaxed);
		if (!m_newFrame || m_lastRendered < 0 || blocks == m_blocksAtReadback)
			return;

		// both of our slots still transferring: skip, never wait (the frame clock must not
		// depend on the transfer); the audio thread keeps reading the frame it has
		if (m_freeSlots.empty())
		{
			if (blocks != m_blocksAtSkip) // count audio blocks that missed a frame, not loop turns
				++m_skippedReadbacks;
			m_blocksAtSkip = blocks;
			return;
		}

		const int s = m_freeSlots.back();
		m_freeSlots.pop_back();

		glBindFramebuffer(GL_READ_FRAMEBUFFER, m_frameBuffers[m_lastRendered]);
		glReadBuffer(GL_COLOR_ATTACHMENT0);
		glBindBuffer(GL_PIXEL_PACK_BUFFER, m_slots[s].pbo);
		glReadPixels(0, 0, m_width, m_height, GL_RGBA, GL_FLOAT, nullptr); // returns at once
		glBindBuffer(GL_PIXEL_PACK_BUFFER, 0);
		m_slots[s].fence = glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0);
		glFlush(); // start the work now, the loop may sleep next

		m_inFlight.push_back(s);
		m_newFrame = false;
		m_blocksAtReadback = blocks;
		++m_readbacksSinceStats;
	}

	void GraphicsEngine::RetireReadbacks(bool waitForOldest)
	{
		int newest = -1;
		while (!m_inFlight.empty())
		{
			const int s = m_inFlight.front();
			if (!FenceDone(m_slots[s].fence, waitForOldest ? kFenceWaitNs : 0))
				break;
			waitForOldest = false;
			glDeleteSync(m_slots[s].fence);
			m_slots[s].fence = nullptr;
			m_inFlight.erase(m_inFlight.begin());
			if (newest >= 0)
				m_freeSlots.push_back(newest); // superseded before anyone could see it
			newest = s;
		}
		if (newest < 0)
			return;

		ReadbackSlot& slot = m_slots[newest];
		if (!m_persistent)
		{
			const GLsizeiptr bytes = static_cast<GLsizeiptr>(slot.copy.size() * sizeof(float));
			glBindBuffer(GL_PIXEL_PACK_BUFFER, slot.pbo);
			if (const void* p = glMapBufferRange(GL_PIXEL_PACK_BUFFER, 0, bytes, GL_MAP_READ_BIT))
			{
				std::memcpy(slot.copy.data(), p, static_cast<size_t>(bytes));
				glUnmapBuffer(GL_PIXEL_PACK_BUFFER);
			}
			glBindBuffer(GL_PIXEL_PACK_BUFFER, 0);
		}

		// publish; whatever was in the middle comes back to us
		const int old = m_middle.exchange(newest | kFreshBit, std::memory_order_acq_rel);
		m_freeSlots.push_back(old & ~kFreshBit);
	}

	void GraphicsEngine::PresentFrame(GLuint texture)
	{
		int width = 0, height = 0;
		m_window.GetFramebufferSize(width, height);
		if (!m_window.IsVisible() || width <= 0 || height <= 0)
			return; // closed or minimised: keep rendering offscreen for the audio thread

		glBindFramebuffer(GL_FRAMEBUFFER, 0);  // Bind the default framebuffer (window)
		glViewport(0, 0, width, height);
		glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
		glClear(GL_COLOR_BUFFER_BIT);

		glUseProgram(m_pShader->GetPostProcessShaderProgram());

		// the quad keeps the texture's aspect ratio, with bars where the window differs
		float mvp[16];
		GetOrthoMVP(mvp, width, height, m_viewAspect);
		if (m_locPost.mvp >= 0)
			glUniformMatrix4fv(m_locPost.mvp, 1, GL_FALSE, mvp);
		if (m_locPost.resolution >= 0)
			glUniform2f(m_locPost.resolution, static_cast<float>(width), static_cast<float>(height));
		if (m_locPost.time >= 0)
			glUniform1f(m_locPost.time, static_cast<float>(m_simTime));
		SetAuxUniforms(m_auxLocationsPost);

		// the newest frame, on the unit the `frame` sampler was set to in InitEngine
		glActiveTexture(GL_TEXTURE4);
		glBindTexture(GL_TEXTURE_2D, texture);

		glBindVertexArray(m_VAO);
		glDrawElements(GL_TRIANGLES, 6, GL_UNSIGNED_INT, 0);
		glBindVertexArray(0);

		checkOpenGLError("present");

		m_window.SwapBuffers(); // swap interval 0: does not wait for the display
	}

	//cpyIdx is the nth vector last written in the audio engine
	void GraphicsEngine::SetData(const float* buf, const int& cpyIdx, const std::vector<float>& uniforms)
	{
		// RUN is stored after InitEngine created the shader and its data vector
		if (m_programState.load() != PROGRAM_STATE::RUN)
		{
			m_blocks.fetch_add(1, std::memory_order_release);
			return;
		}

		auto expected = MEMSTATE::READY;
		auto alternative = MEMSTATE::EMPTY;
		if ((m_bSSBO.compare_exchange_strong(expected, MEMSTATE::WRITING, std::memory_order_acquire))
			|| (m_bSSBO.compare_exchange_strong(alternative, MEMSTATE::WRITING, std::memory_order_acquire)))
		{
			float* pData = m_pShader->GetDataVector().data();
			int cpy = m_cpyIdx.load(std::memory_order_relaxed);

			if (pData)
			{
				//we need to reach cpyIdx
				if (cpy != cpyIdx)
				{
					//wrap around end of buffer
					if (cpy > cpyIdx)
					{
						auto nCpy = (m_nVectors - cpy);
						memcpy(pData + cpy * m_audioVectorSize, buf + cpy * m_audioVectorSize, m_audioVectorSize * nCpy * sizeof(float));
						cpy = 0;
					}
					if (cpy != cpyIdx)
					{
						//copy until cpy
						auto nCpy = (cpyIdx - cpy);
						memcpy(pData + cpy * m_audioVectorSize, buf + cpy * m_audioVectorSize, m_audioVectorSize * nCpy * sizeof(float));
						cpy += nCpy;
						cpy &= (m_nVectors - 1);
					}
				}
				//in case of same index copy whole buffer
				else
				{
					memcpy(pData, buf, m_audioVectorSize * m_nVectors * sizeof(float));
					cpy = 0;
				}
				m_cpyIdx.store(cpy, std::memory_order_relaxed);

				//COPY UNIFORMS (same size: no allocation on the audio thread)
				const size_t n = std::min(uniforms.size(), m_uniforms.size());
				std::copy(uniforms.begin(), uniforms.begin() + n, m_uniforms.begin());
			}
			m_bSSBO.store(MEMSTATE::READY);
		}

		// after the data: a render thread that sees the new count finds the block in place
		m_blocks.fetch_add(1, std::memory_order_release);
	}

	bool GraphicsEngine::CreateReadbackSlots(bool persistent)
	{
		const size_t floats = static_cast<size_t>(m_width) * m_height * 4;
		const GLsizeiptr bytes = static_cast<GLsizeiptr>(floats * sizeof(float));
		while (glGetError() != GL_NO_ERROR) {} // start clean, errors below decide

		bool ok = true;
		for (auto& slot : m_slots)
		{
			glGenBuffers(1, &slot.pbo);
			glBindBuffer(GL_PIXEL_PACK_BUFFER, slot.pbo);
#ifdef GL_MAP_PERSISTENT_BIT
			if (persistent)
			{
				const GLbitfield flags = GL_MAP_READ_BIT | GL_MAP_PERSISTENT_BIT | GL_MAP_COHERENT_BIT;
				glBufferStorage(GL_PIXEL_PACK_BUFFER, bytes, nullptr, flags | GL_CLIENT_STORAGE_BIT);
				slot.mapped = static_cast<float*>(glMapBufferRange(GL_PIXEL_PACK_BUFFER, 0, bytes, flags));
				slot.data = slot.mapped;
				ok = ok && slot.mapped;
				continue;
			}
#endif
			glBufferData(GL_PIXEL_PACK_BUFFER, bytes, nullptr, GL_STREAM_READ);
			slot.copy.assign(floats, 0.0f);
			slot.data = slot.copy.data();
		}
		glBindBuffer(GL_PIXEL_PACK_BUFFER, 0);

		if (!ok || glGetError() != GL_NO_ERROR)
		{
			DeleteReadbackSlots();
			return false;
		}
		m_persistent = persistent;

		// ownership: slot 0 is the middle (not fresh), 1 and 2 belong to the audio thread
		// (m_readCur, m_readPrev), the rest to the render thread
		m_middle.store(0);
		m_freeSlots.clear();
		m_inFlight.clear();
		m_freeSlots.reserve(kReadbackSlots);
		m_inFlight.reserve(kReadbackSlots);
		for (int i = 3; i < kReadbackSlots; ++i)
			m_freeSlots.push_back(i);
		return true;
	}

	void GraphicsEngine::DeleteReadbackSlots()
	{
		for (auto& slot : m_slots)
		{
			if (slot.fence)
				glDeleteSync(slot.fence);
			if (slot.pbo)
			{
				if (slot.mapped)
				{
					glBindBuffer(GL_PIXEL_PACK_BUFFER, slot.pbo);
					glUnmapBuffer(GL_PIXEL_PACK_BUFFER);
					glBindBuffer(GL_PIXEL_PACK_BUFFER, 0);
				}
				glDeleteBuffers(1, &slot.pbo);
			}
			slot = ReadbackSlot();
		}
	}

	bool GraphicsEngine::InitEngine()
	{
		m_printStats = std::getenv("SCGRAPHICS_STATS") != nullptr;

		// window with the view's aspect ratio (the texture's unless the UGen says otherwise),
		// 640 pixels on the long side
		const int longSide = 640;
		int winW = longSide, winH = longSide;
		if (m_viewAspect >= 1.f)
			winH = std::max(64, static_cast<int>(std::lround(longSide / m_viewAspect)));
		else
			winW = std::max(64, static_cast<int>(std::lround(longSide * m_viewAspect)));

		if (!m_window.Create(winW, winH, "SuperCollider Renderer", m_place))
			return false;

		checkOpenGLError();

		std::cout << "GPU Vendor: " << (const char*)glGetString(GL_VENDOR) << std::endl;
		std::cout << "GPU Renderer: " << (const char*)glGetString(GL_RENDERER) << std::endl;
		std::cout << "OpenGL Version: " << (const char*)glGetString(GL_VERSION) << std::endl;

		m_pShader = std::make_unique<Shader>(m_path, m_nVectors * m_audioVectorSize);

		if (!m_pShader->Compile())
			return false;

		const GLuint program = m_pShader->GetShaderProgram();
		const GLuint post = m_pShader->GetPostProcessShaderProgram();

		// uniform locations, looked up once instead of every frame
		m_loc.previousFrame = glGetUniformLocation(program, "previousFrame");
		m_loc.previousFrame2 = glGetUniformLocation(program, "previousFrame2");
		m_loc.resolution = glGetUniformLocation(program, "resolution");
		m_loc.lastWriteIdx = glGetUniformLocation(program, "lastWriteIdx");
		m_loc.time = glGetUniformLocation(program, "time");
		m_loc.deltaTime = glGetUniformLocation(program, "deltaTime");
		m_locPost.mvp = glGetUniformLocation(post, "MVP");
		m_locPost.resolution = glGetUniformLocation(post, "resolution");
		m_locPost.texResolution = glGetUniformLocation(post, "texResolution");
		m_locPost.viewAspect = glGetUniformLocation(post, "viewAspect");
		m_locPost.frame = glGetUniformLocation(post, "frame");
		m_locPost.time = glGetUniformLocation(post, "time");

		m_auxLocations.resize(m_nUniforms);
		m_auxLocationsPost.resize(m_nUniforms);
		for (int i = 0; i < m_nUniforms; ++i)
		{
			const std::string name = "aux" + std::to_string(i + 1);
			m_auxLocations[i] = glGetUniformLocation(program, name.c_str());
			m_auxLocationsPost[i] = glGetUniformLocation(post, name.c_str());
		}

		// values that never change: sampler units and sizes
		glUseProgram(program);
		if (m_loc.previousFrame >= 0)
			glUniform1i(m_loc.previousFrame, 4);
		if (m_loc.previousFrame2 >= 0)
			glUniform1i(m_loc.previousFrame2, 5);
		if (m_loc.resolution >= 0)
			glUniform2f(m_loc.resolution, static_cast<float>(m_width), static_cast<float>(m_height));
		glUseProgram(post);
		if (m_locPost.frame >= 0)
			glUniform1i(m_locPost.frame, 4);
		if (m_locPost.texResolution >= 0)
			glUniform2f(m_locPost.texResolution, static_cast<float>(m_width), static_cast<float>(m_height));
		if (m_locPost.viewAspect >= 0)
			glUniform1f(m_locPost.viewAspect, m_viewAspect);
		glUseProgram(0);

		//////////
		// feedback framebuffers: float textures the shader reads back as previousFrame/previousFrame2

		glGenFramebuffers(kFeedbackTextures, m_frameBuffers.data());
		glGenTextures(kFeedbackTextures, m_textures.data());

		for (int i = 0; i < kFeedbackTextures; ++i)
		{
			glBindFramebuffer(GL_FRAMEBUFFER, m_frameBuffers[i]);
			glBindTexture(GL_TEXTURE_2D, m_textures[i]);
			glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA32F, m_width, m_height, 0, GL_RGBA, GL_FLOAT, nullptr);
			glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
			glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
			glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, m_textures[i], 0);

			if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
				std::cout << "Framebuffer is not complete!" << std::endl;
				return false;
			}
			glClearColor(0.0f, 0.0f, 0.0f, 0.0f);
			glClear(GL_COLOR_BUFFER_BIT); // start the feedback from zero, not from undefined memory
		}
		glBindTexture(GL_TEXTURE_2D, 0);
		glBindFramebuffer(GL_FRAMEBUFFER, 0);

		//
		glGenVertexArrays(1, &m_VAO);
		glGenBuffers(1, &m_VBO);
		glGenBuffers(1, &m_EBO);

		glGenBuffers(1, m_pShader->GetSSBO());
		glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 2, *m_pShader->GetSSBO()); // binding = 2 in shader.frag

		glBindVertexArray(m_VAO);

		glBindBuffer(GL_ARRAY_BUFFER, m_VBO);
		glBufferData(GL_ARRAY_BUFFER, sizeof(m_pShader->GetVertexArray()[0]) * m_pShader->GetVertexArray().size(), m_pShader->GetVertexArray().data(), GL_STATIC_DRAW);

		glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, m_EBO);
		glBufferData(GL_ELEMENT_ARRAY_BUFFER, sizeof(m_pShader->GetIndexArray()[0]) * m_pShader->GetIndexArray().size(), m_pShader->GetIndexArray().data(), GL_STATIC_DRAW);

		// vPos is at location 0 in both vertex shaders
		glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 3 * sizeof(float), (void*)0);
		glEnableVertexAttribArray(0);

		glBindBuffer(GL_ARRAY_BUFFER, 0);
		// keep the EBO bound: it is part of the VAO state
		glBindVertexArray(0);

		// Drivers finish compiling shaders at their first draw, which can take tens of ms:
		// draw once now, before the frame clock starts, then start the feedback from zero
		RenderFrame(0.0);
		PresentFrame(m_textures[0]);
		glFinish();
		for (auto& fence : m_renderFences)
			if (fence)
			{
				glDeleteSync(fence);
				fence = nullptr;
			}
		for (int i = 0; i < kFeedbackTextures; ++i)
		{
			glBindFramebuffer(GL_FRAMEBUFFER, m_frameBuffers[i]);
			glClearColor(0.0f, 0.0f, 0.0f, 0.0f);
			glClear(GL_COLOR_BUFFER_BIT);
		}
		glBindFramebuffer(GL_FRAMEBUFFER, 0);
		m_frameIdx = 0;
		m_lastRendered = -1;
		m_newFrame = false;
		m_simTime = 0.0;
		m_framesSinceStats = 0;

		checkOpenGLError("init");

		// read-back buffers, made here rather than on the audio thread
		// SCGRAPHICS_READBACK_COPY=1 forces the copying path (if a driver's mapping misbehaves)
		const bool persistentOK = HasBufferStorage() && std::getenv("SCGRAPHICS_READBACK_COPY") == nullptr;
		if (!(persistentOK && CreateReadbackSlots(true)) && !CreateReadbackSlots(false))
		{
			std::cout << "OpenGLTest: could not create the read-back buffers" << std::endl;
			return false;
		}
		if (m_printStats)
			std::cout << "OpenGLTest: read-back " << (m_persistent ? "into persistently mapped buffers" : "with a copy per frame") << std::endl;

		return true;
	}

	void GraphicsEngine::TerminateEngine()
	{
		//TERMINATE CALLED: DELETE RESOURCES ON GRAPHICS THREAD, only if a context was ever made current
		if (m_window.HasContext())
		{
			for (auto& fence : m_renderFences)
				if (fence)
				{
					glDeleteSync(fence);
					fence = nullptr;
				}
			DeleteReadbackSlots();
			if (m_frameBuffers[0])
				glDeleteFramebuffers(kFeedbackTextures, m_frameBuffers.data());
			if (m_textures[0])
				glDeleteTextures(kFeedbackTextures, m_textures.data());
			if (m_pShader)
			{
				if (*m_pShader->GetSSBO())
					glDeleteBuffers(1, m_pShader->GetSSBO());
				m_pShader->ReleaseResources();
			}
			if (m_VBO)
				glDeleteBuffers(1, &m_VBO);
			if (m_VAO)
				glDeleteVertexArrays(1, &m_VAO); // was glDeleteBuffers
			if (m_EBO)
				glDeleteBuffers(1, &m_EBO);
		}
		m_pShader.reset();
		m_window.Destroy();
	}

}

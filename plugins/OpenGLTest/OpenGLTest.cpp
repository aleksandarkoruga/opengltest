// PluginOpenGLTest.cpp
// Aleksandar Koruga (aleksandar.koruga@gmail.com)

#include "SC_PlugIn.hpp"
#include "OpenGLTest.hpp"

static InterfaceTable* ft;



namespace OpenGLTest {
	enum  UGenInputs{
			AUDIO_INPUT = 0,
			AUDIO_GAIN   ,
			X_INPUT_READ ,
			Y_INPUT_READ ,
			TEX_WIDTH    ,
			TEX_HEIGHT   ,
			N_VECTORS    ,
			FRAME_RATE   , // frames per second of audio time, <= 0: free-running
			N_UNIFORMS	 ,
			UNIFORMS	 ,
			PATH_INPUT   , // NOT VALID, PATH_INPUT = in0(N_UNIFORMS) + N_UNIFORMS
	};

	OpenGLTest::OpenGLTest() :
		m_buf() ,
		m_cpyIdx(0),
		m_engine(nullptr),
		m_width(512), 
		m_height(512),
		m_nUniforms(0),
		m_interpState()
		
		
	{
		m_nVectors = std::pow(2, static_cast<int>( in0(UGenInputs::N_VECTORS) ));

		m_buf = std::vector<float>(mWorld->mBufLength * m_nVectors, 0.f);

		std::cout << std::setprecision(2) << std::fixed;
		std::cout << "Number of samples available to shader = signal vector size("<<mWorld->mBufLength<<")*nVectors("<<m_nVectors<<"): " << m_buf.size() << " = "<< m_buf.size()/(float)mWorld->mSampleRate << " seconds" << std::endl;

		m_width = in0(UGenInputs::TEX_WIDTH);
		m_height = in0(UGenInputs::TEX_HEIGHT);

		m_nUniforms = static_cast<int>(in0(UGenInputs::N_UNIFORMS));
		m_uniforms = std::vector<float>(m_nUniforms, 0.f);

		auto nInputPath = m_nUniforms + UGenInputs::UNIFORMS;

		int filename_length = in0(nInputPath);
		
		auto path = std::string(filename_length, '!');
		for (int i = 0; i < filename_length; i++) {
			path[i] = static_cast<char>(in0(i + 1 + nInputPath));
		}

		// optional, after the path (so a class library without them still works):
		// viewAspect (<= 0: the texture's), fullscreen, window x, y, width, height (< 0: default)
		const int afterPath = nInputPath + 1 + filename_length;
		auto optional = [&](int i, float fallback) {
			return static_cast<int>(numInputs()) > afterPath + i ? in0(afterPath + i) : fallback;
		};
		const float viewAspect = optional(0, 0.f);
		scGraphics::WindowPlacement place;
		place.fullscreen = optional(1, 0.f) > 0.5f;
		place.x = static_cast<int>(optional(2, -1.f));
		place.y = static_cast<int>(optional(3, -1.f));
		place.width = static_cast<int>(optional(4, -1.f));
		place.height = static_cast<int>(optional(5, -1.f));

		/* {
			auto inputIdx = static_cast<int>(UGenInputs::VERTEXBUF);
			auto unit = this;
			auto* pSBuf = &m_vertexBuf;
			GET_BUF_N
		}*/


		m_engine= std::make_unique<scGraphics::GraphicsEngine>(path, m_width, m_height, mWorld->mBufLength, m_nVectors, m_nUniforms, sampleRate(), viewAspect, place);
		m_engine->SetFrameRate(in0(UGenInputs::FRAME_RATE));
		mCalcFunc = make_calc_function<OpenGLTest, &OpenGLTest::next>();
		next(1);
		

	}

	OpenGLTest::~OpenGLTest()
	{
		if (m_engine)
		{
			// Destroying the engine joins its render thread (up to a frame plus GL teardown),
			// which must not happen on the audio thread: hand it to a short-lived thread.
			m_engine->RequestStop();
			std::thread([engine = std::move(m_engine)]() mutable { engine.reset(); }).detach();
		}
	}

	void OpenGLTest::next(int nSamples) {
		const float* input = in(UGenInputs::AUDIO_INPUT);
		const float* gain = in(UGenInputs::AUDIO_GAIN);
		const float* pix_x = in(UGenInputs::X_INPUT_READ);
		const float* pix_y = in(UGenInputs::Y_INPUT_READ);

		for (auto i = 0; i < m_nUniforms; ++i)
			m_uniforms[i] = in0(UGenInputs::UNIFORMS+i);


		memcpy(m_buf.data() + nSamples * m_cpyIdx, input, sizeof(float) * nSamples);
		++m_cpyIdx;
		m_cpyIdx &= (m_nVectors-1);

		m_engine->SetFrameRate(in0(UGenInputs::FRAME_RATE));
		m_engine->SetData(m_buf.data(), m_cpyIdx, m_uniforms);

		// simple gain function


		//const float* pixels = nullptr;
		bool newFrame = false;

		const auto* pixels = m_engine->GetPixels(newFrame);
	//		pixels = m_engine->GetPixels();
		const float* prevPixels = newFrame ? m_engine->GetPrevPixels() : nullptr;
	
		if(pixels)
		{
		

			if ((!newFrame) || (!prevPixels))
			{
				for (auto i = 0; i < nSamples; ++i) {
					for (auto j = 0; j < 4; ++j)
					{
						out(j)[i] = GetBilinear(pix_x[i], pix_y[i], pixels, j) * gain[i];
					}
				}
			}
			else
			{
				for (auto i = 0; i < nSamples; ++i) {
					for (auto j = 0; j < 4; ++j)
					{
						float crossFade = i / static_cast<float>(nSamples);
						out(j)[i] = ((1.0f - crossFade) * GetBilinear(pix_x[i], pix_y[i], prevPixels, j) + crossFade * GetBilinear(pix_x[i], pix_y[i], pixels,j)) * gain[i];
					}
				}
			}		
	
		}
		else
		{
			for (auto i = 0; i < nSamples; ++i) {
				for (auto j = 0; j < 4; ++j)
				{
					out(j)[i] = 0;
				}
			}
		}
	}

	float OpenGLTest::GetBilinear(const float& x, const float& y, const float* pixels, const int& channelOffset=0)
	{
		if (!pixels)
			return 0;

		// NaN would make the float -> int conversions below undefined
		const float xs = std::isfinite(x) ? x : 0.f;
		const float ys = std::isfinite(y) ? y : 0.f;

		m_interpState.xCoord = xs * static_cast<float>(m_width);
		m_interpState.yCoord = ys * static_cast<float>(m_height);

		m_interpState.xFrac = sc_frac(m_interpState.xCoord);
		m_interpState.yFrac = sc_frac(m_interpState.yCoord);


		m_interpState.x = sc_wrap(static_cast<int>(sc_floor(m_interpState.xCoord)), 0, m_width - 1);
		m_interpState.y = sc_wrap(static_cast<int>(sc_floor(m_interpState.yCoord)), 0, m_height - 1);

		m_interpState.x1 = sc_wrap(static_cast<int>(sc_floor(m_interpState.xCoord)) + 1, 0, m_width - 1);
		m_interpState.y1 = sc_wrap(static_cast<int>(sc_floor(m_interpState.yCoord)) + 1, 0, m_height - 1);

		// Indices of the four surrounding texels: 4 floats per texel, then the channel.
		// (Three of these had the channel offset inside the parentheses, i.e. multiplied by 4:
		// they read the wrong texel and could run past the end of the buffer.)
		m_interpState.srcIdx00 = 4 * (m_interpState.y * m_width + m_interpState.x) + channelOffset;      // (x, y)
		m_interpState.srcIdx10 = 4 * (m_interpState.y * m_width + m_interpState.x1) + channelOffset;     // (x1, y)
		m_interpState.srcIdx01 = 4 * (m_interpState.y1 * m_width + m_interpState.x) + channelOffset;     // (x, y1)
		m_interpState.srcIdx11 = 4 * (m_interpState.y1 * m_width + m_interpState.x1) + channelOffset;    // (x1, y1)



		// Retrieve the pixel values at the four surrounding points
		m_interpState.pixel00 = pixels[m_interpState.srcIdx00];
		m_interpState.pixel10 = pixels[m_interpState.srcIdx10];
		m_interpState.pixel01 = pixels[m_interpState.srcIdx01];
		m_interpState.pixel11 = pixels[m_interpState.srcIdx11];

		// Perform bilinear interpolation
		return
			m_interpState.pixel00 * (1.0f - m_interpState.xFrac) * (1.0f - m_interpState.yFrac) +
			m_interpState.pixel10 * m_interpState.xFrac * (1.0f - m_interpState.yFrac) +
			m_interpState.pixel01 * (1.0f - m_interpState.xFrac) * m_interpState.yFrac +
			m_interpState.pixel11 * m_interpState.xFrac * m_interpState.yFrac;

	}


} // namespace OpenGLTest

PluginLoad(OpenGLTestUGens) {
    // Plugin magic
    ft = inTable;
    registerUnit<OpenGLTest::OpenGLTest>(ft, "OpenGLTest", false);
}



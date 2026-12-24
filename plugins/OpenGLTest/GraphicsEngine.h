#pragma once
#include "SCGraphics.hpp"
#include "Shader.hpp"
#include "GLWindow.hpp"


namespace scGraphics{

// Renders shader.frag into a float texture on its own thread, reads every frame back for
// the audio thread (GetPixels) and shows the newest frame in a window through post.frag,
// at most kPresentHz times a second (presenting never holds the rendering back).
//
// Frame clock (SetFrameRate):
//   > 0  frames per second of *audio* time: the render thread steps the shader as audio
//        blocks arrive, so a simulation in shader.frag (the wave-equation reverb) runs at a
//        fixed number of steps per second of sound, whatever the GPU's speed. The default,
//        sampleRate / blockSize, is one frame per audio block.
//   <= 0 free-running: frames as fast as the GPU can render them.
//
// Threads: the constructor, SetData, SetFrameRate, GetPixels and GetPrevPixels run on the
// audio thread; everything else runs on m_graphicsThread, which owns the GL context.
class GraphicsEngine{
public:
	// viewAspect: width/height of the window and of the image the post pass draws (<= 0: the texture's)
	// place: window position/size and fullscreen (defaults: let the window manager decide)
	GraphicsEngine(std::string shaderFolderPath, int widthBackBuffer, int heightBackBuffer, int audioVectorSize, int nVectors, int nUniforms, double sampleRate, float viewAspect = 0.f, WindowPlacement place = WindowPlacement());
	~GraphicsEngine(); // joins the render thread: do not call on the audio thread
	void RequestStop() { m_programState.store(PROGRAM_STATE::TERMINATE); }

	// once per audio block
	void SetData(const float* buf, const int& cpyIdx, const std::vector<float>& uniforms);
	void SetFrameRate(float framesPerSecond) { m_frameRate.store(framesPerSecond, std::memory_order_relaxed); }

	// Audio thread, once per block: takes the newest finished frame, if there is a new one.
	// The pixels (RGBA floats, rows from the bottom) stay valid until the next call;
	// GetPrevPixels is the frame before it (for the cross-fade), or nullptr.
	const float* GetPixels(bool& isFrameNew)
	{
		isFrameNew = false;
		if (m_middle.load(std::memory_order_acquire) & kFreshBit)
		{
			// hand back the older of the two slots we hold, take the fresh one
			const int got = m_middle.exchange(m_readPrev, std::memory_order_acq_rel);
			m_readPrev = m_readCur;
			m_readCur = got & ~kFreshBit;
			m_readFrames = std::min(m_readFrames + 1, 2);
			isFrameNew = true;
		}
		return (m_readFrames > 0) ? m_slots[m_readCur].data : nullptr;
	}

	const float* GetPrevPixels() const
	{
		return (m_readFrames > 1) ? m_slots[m_readPrev].data : nullptr;
	}

private:
	void RunEngine();
	bool InitEngine();
	bool CreateReadbackSlots(bool persistent);
	void DeleteReadbackSlots();
	int FramesDue(double& frameDuration);
	void RenderFrame(double deltaTime);
	void IssueReadback();
	void RetireReadbacks(bool waitForOldest);
	void PresentFrame(GLuint texture);
	void TerminateEngine();
	void SetAuxUniforms(const std::vector<GLint>& locations);

protected:

	static constexpr int kFeedbackTextures = 3; // target, previous frame, frame before that
	static constexpr double kPresentHz = 60.0;  // window updates; rendering is not tied to them

	// Read-back. glReadPixels into a pixel buffer object returns at once and a fence says
	// when the copy has landed, so the render loop never waits for the transfer (plain
	// glReadPixels into client memory stalled until the GPU had finished the frame).
	// Slots change hands like in a lock-free triple buffer: the audio thread holds two
	// (current and previous frame), one is the "middle" (newest finished frame, flagged
	// fresh until the audio thread takes it), and the render thread owns the rest: idle
	// ones and the ones with a read-back in flight.
	// With GL 4.4 / ARB_buffer_storage the buffers stay mapped and the audio thread reads
	// them in place; without it each finished frame is mapped and copied once.
	static constexpr int kReadbackSlots = 5;
	static constexpr int kFreshBit = 0x100;
	struct ReadbackSlot {
		GLuint pbo = 0;
		GLsync fence = nullptr;
		float* mapped = nullptr;     // persistent mapping
		std::vector<float> copy;     // used when the buffer cannot stay mapped
		const float* data = nullptr; // what the audio thread reads
	};
	std::array<ReadbackSlot, kReadbackSlots> m_slots;
	std::atomic<int> m_middle{ 0 };  // slot index, | kFreshBit while not yet taken
	int m_readCur = 1, m_readPrev = 2, m_readFrames = 0; // audio thread only
	std::vector<int> m_freeSlots;    // render thread only
	std::vector<int> m_inFlight;     // render thread only, oldest first
	bool m_persistent = false;

	std::string m_path;
	int m_width;
	int m_height;
	float m_viewAspect;              // width/height of the window and of the drawn image
	WindowPlacement m_place;
	int m_audioVectorSize;
	int m_nVectors;
	int m_nUniforms;
	double m_blockDuration;         // seconds of audio per block
	std::atomic<int> m_cpyIdx{ 0 }; // written by the audio thread (SetData), read when rendering
	int m_committedIdx = 0;         // m_cpyIdx of the data last uploaded to the SSBO

	// frame clock
	std::atomic<uint64_t> m_blocks{ 0 }; // audio blocks so far (SetData calls)
	std::atomic<float> m_frameRate{ 0.f };
	uint64_t m_blocksSeen = 0;          // render thread
	double m_frameCredit = 0.0;         // frames owed to the audio clock
	bool m_warnedBehind = false;
	uint64_t m_blocksAtReadback = ~0ull; // audio block count at the last read-back
	uint64_t m_blocksAtSkip = ~0ull;
	bool m_newFrame = false;            // rendered since the last read-back
	std::array<GLsync, kFeedbackTextures> m_renderFences{};
	double m_simTime = 0.0;             // `time` uniform: audio-clock seconds, or wall clock when free-running

	enum class PROGRAM_STATE { START, RUN, TERMINATE };
	std::atomic<PROGRAM_STATE> m_programState{ PROGRAM_STATE::START };

	GLWindow m_window;

	std::unique_ptr<Shader> m_pShader;
	enum class MEMSTATE {READY,READING,WRITING,EMPTY};
	std::atomic<MEMSTATE> m_bSSBO{ MEMSTATE::EMPTY };

	unsigned int m_VBO = 0, m_VAO = 0, m_EBO = 0;

	std::array<GLuint, kFeedbackTextures> m_frameBuffers{};
	std::array<GLuint, kFeedbackTextures> m_textures{};
	int m_frameIdx = 0;      // texture rendered into next
	int m_lastRendered = -1; // texture of the newest frame

	// uniform locations, looked up once (-1 = not used by the shader)
	struct {
		GLint previousFrame = -1, previousFrame2 = -1, resolution = -1, lastWriteIdx = -1, time = -1, deltaTime = -1;
	} m_loc;
	struct {
		GLint mvp = -1, resolution = -1, texResolution = -1, viewAspect = -1, frame = -1, time = -1;
	} m_locPost;
	std::vector<GLint> m_auxLocations;     // aux1..auxN in shader.frag
	std::vector<GLint> m_auxLocationsPost; // aux1..auxN in post.frag

	// timing (render thread)
	using Clock = std::chrono::steady_clock;
	Clock::time_point m_lastFrameTime, m_nextPresent, m_nextStats;
	long m_framesSinceStats = 0, m_readbacksSinceStats = 0, m_skippedReadbacks = 0, m_droppedFrames = 0;
	bool m_printStats = false; // SCGRAPHICS_STATS=1 prints the frame rate every 2 s

	std::vector<float> m_uniforms;      // written by the audio thread under m_bSSBO
	std::vector<float> m_frameUniforms; // render thread copy

	std::thread m_graphicsThread; // started last, in the constructor body
};

} //namespace scGraphics

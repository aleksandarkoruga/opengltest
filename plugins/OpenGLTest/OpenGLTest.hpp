// PluginOpenGLTest.hpp
// Aleksandar Koruga (aleksandar.koruga@gmail.com)

#pragma once
#include "GraphicsEngine.h"

#include "headers.h"


namespace OpenGLTest {

class OpenGLTest : public SCUnit {
public:
    OpenGLTest();

    // Destructor
    ~OpenGLTest();

private:




    // Calc function
    void next(int nSamples);
	/*GLFWwindow* m_pWindow;
	uint64_t m_samps;
	uint64_t m_prevFrame;
	
    GLuint vertex_buffer, vertex_shader, fragment_shader, program;
    GLint mvp_location, vpos_location, vcol_location;
    GLuint frameBuffer;*/

    float GetBilinear(const float& x, const float& y, const float* pixels, const int& channelOffset);

    std::vector<float> m_buf;

    int m_cpyIdx;
    std::unique_ptr< scGraphics::GraphicsEngine> m_engine;
    
    int m_nVectors;
    int m_width, m_height;
    int m_nUniforms;
    std::vector<float> m_uniforms;


    scGraphics::InterpolationState m_interpState;

    
    //scGraphics::Buffer m_vertexBuf;
};

} // namespace OpenGLTest

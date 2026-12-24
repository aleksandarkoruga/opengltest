#pragma once

// Linux: libepoxy loads the GL functions, the window is plain X11/GLX (GLWindow.cpp).
// Elsewhere: glad + GLFW, as on the original Windows build.
#if defined(SCGRAPHICS_X11)
#include <epoxy/gl.h>
#else
#include <glad/glad.h>
#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>
#endif

#include <vector>

namespace scGraphics {
	// glBufferStorage (GL 4.4 / ARB_buffer_storage) lets the read-back buffers stay mapped,
	// so the audio thread reads the pixels in place. Needs a glad generated with 4.4 or
	// the extension on Windows; otherwise the engine copies each frame once.
	inline bool HasBufferStorage()
	{
#if defined(SCGRAPHICS_X11)
		return epoxy_gl_version() >= 44 || epoxy_has_gl_extension("GL_ARB_buffer_storage");
#elif defined(GL_MAP_PERSISTENT_BIT)
		return glBufferStorage != nullptr;
#else
		return false;
#endif
	}
}

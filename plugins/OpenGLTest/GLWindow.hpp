#pragma once

// A window with an OpenGL 4.3 core context, owned and used by a single thread.
//
// Linux: X11 + GLX (through libepoxy). Every GLWindow opens its own X display
// connection, so several OpenGLTest instances can render from their own threads
// without sharing any Xlib state. On Wayland this runs through XWayland.
// On hybrid laptops the NVIDIA GPU is used through PRIME render offload when its driver
// is installed; set SCGRAPHICS_GPU=integrated in scsynth's environment to opt out.
// Other platforms: GLFW, as in the original Windows build.

#include "utils/GLHeaders.h"

#include <memory>

namespace scGraphics {

// where the window opens; -1 = let the window manager choose / the size given to Create
struct WindowPlacement {
	int x = -1, y = -1, width = -1, height = -1;
	bool fullscreen = false; // on the monitor the window opens on
};

class GLWindow {
public:
	GLWindow();
	~GLWindow();
	GLWindow(const GLWindow&) = delete;
	GLWindow& operator=(const GLWindow&) = delete;

	// creates the window and context and makes the context current on the calling thread.
	// In the window (X11): F or F11 or a double click toggles fullscreen, Esc leaves it.
	bool Create(int width, int height, const char* title, const WindowPlacement& place = WindowPlacement());
	void Destroy();

	bool HasContext() const;
	// false once the user closed the window: rendering continues offscreen
	bool IsVisible() const;
	void GetFramebufferSize(int& width, int& height) const;
	void SwapBuffers();
	void PollEvents();

private:
	bool CreateOnce(int width, int height, const char* title, const WindowPlacement& place);
	void SetFullscreen(bool on);

	struct Impl;
	std::unique_ptr<Impl> m_impl;
};

} // namespace scGraphics

#include "GLWindow.hpp"

#include <iostream>

#if defined(SCGRAPHICS_X11)

#include <epoxy/glx.h>
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <X11/Xatom.h>
#include <X11/keysym.h>
#include <unistd.h>
#include <cstdlib>
#include <cstring>
#include <dlfcn.h>
#include <atomic>
#include <mutex>

namespace scGraphics {

namespace {
// Xlib's default error handler prints and calls exit(), which would take scsynth down
// with it (for instance on a BadMatch while choosing a context). Log and carry on.
int NonFatalXErrorHandler(Display* display, XErrorEvent* event) {
	char text[256] = { 0 };
	XGetErrorText(display, event->error_code, text, sizeof(text) - 1);
	std::cout << "OpenGLTest: X error: " << text << " (request " << int(event->request_code) << ")" << std::endl;
	return 0;
}

void InstallXErrorHandlerOnce() {
	static std::once_flag once;
	std::call_once(once, [] { XSetErrorHandler(NonFatalXErrorHandler); });
}

// GPU choice on hybrid laptops (PRIME render offload). libglvnd picks the GLX vendor
// when a display connection is first used, so this must run before XOpenDisplay.
// Default: the NVIDIA GPU when its driver is installed. SCGRAPHICS_GPU=integrated keeps
// the default (usually Intel/AMD) GPU; variables the user set themselves are kept.
std::atomic<bool> g_triedDiscrete { false };

void ChooseGPUOnce() {
	static std::once_flag once;
	std::call_once(once, [] {
		const char* choice = std::getenv("SCGRAPHICS_GPU");
		if (choice && (!std::strcmp(choice, "integrated") || !std::strcmp(choice, "default")))
			return;
		if (std::getenv("__GLX_VENDOR_LIBRARY_NAME"))
			return;
		void* nv = dlopen("libGLX_nvidia.so.0", RTLD_LAZY | RTLD_LOCAL);
		if (!nv)
			return;
		dlclose(nv);
		setenv("__NV_PRIME_RENDER_OFFLOAD", "1", 0);
		setenv("__GLX_VENDOR_LIBRARY_NAME", "nvidia", 0);
		g_triedDiscrete = true;
	});
}

// if the NVIDIA context cannot be created, later windows use the default GPU
void FallBackToDefaultGPU() {
	static std::mutex m;
	std::lock_guard<std::mutex> lock(m);
	if (!g_triedDiscrete)
		return;
	g_triedDiscrete = false;
	unsetenv("__GLX_VENDOR_LIBRARY_NAME");
	unsetenv("__NV_PRIME_RENDER_OFFLOAD");
	std::cout << "OpenGLTest: NVIDIA (PRIME offload) failed, using the default GPU" << std::endl;
}
} // namespace

struct GLWindow::Impl {
	Display* display = nullptr;
	Window window = 0;
	Colormap colormap = 0;
	GLXContext context = nullptr;
	Atom wmDelete = 0;
	Atom netWmState = 0;
	Atom netWmStateFullscreen = 0;
	Cursor blankCursor = 0;
	Time lastClick = 0;
	int width = 0;
	int height = 0;
	bool visible = false;
	bool fullscreen = false;
};

GLWindow::GLWindow() : m_impl(std::make_unique<Impl>()) {}

GLWindow::~GLWindow() { Destroy(); }

bool GLWindow::Create(int width, int height, const char* title, const WindowPlacement& place) {
	InstallXErrorHandlerOnce();
	ChooseGPUOnce();
	if (CreateOnce(width, height, title, place))
		return true;
	if (std::getenv("__GLX_VENDOR_LIBRARY_NAME") && g_triedDiscrete) {
		FallBackToDefaultGPU();
		return CreateOnce(width, height, title, place);
	}
	return false;
}

// asks the window manager (EWMH) to put the window in or out of fullscreen, and hides the
// pointer while it is
void GLWindow::SetFullscreen(bool on) {
	auto& d = *m_impl;
	if (!d.display || !d.window)
		return;
	XEvent e {};
	e.xclient.type = ClientMessage;
	e.xclient.window = d.window;
	e.xclient.message_type = d.netWmState;
	e.xclient.format = 32;
	e.xclient.data.l[0] = on ? 1 : 0; // _NET_WM_STATE_ADD / _REMOVE
	e.xclient.data.l[1] = static_cast<long>(d.netWmStateFullscreen);
	e.xclient.data.l[3] = 1; // source: application
	XSendEvent(d.display, DefaultRootWindow(d.display), False, SubstructureRedirectMask | SubstructureNotifyMask, &e);
	if (on)
		XDefineCursor(d.display, d.window, d.blankCursor);
	else
		XUndefineCursor(d.display, d.window);
	XFlush(d.display);
	d.fullscreen = on;
}

bool GLWindow::CreateOnce(int width, int height, const char* title, const WindowPlacement& place) {
	auto& d = *m_impl;

	d.display = XOpenDisplay(nullptr);
	if (!d.display) {
		std::cout << "OpenGLTest: cannot open the X display (DISPLAY not set? On Wayland XWayland is required)" << std::endl;
		return false;
	}
	const int screen = DefaultScreen(d.display);

	if (!epoxy_has_glx_extension(d.display, screen, "GLX_ARB_create_context_profile")) {
		std::cout << "OpenGLTest: GLX_ARB_create_context_profile missing, cannot create a core context" << std::endl;
		Destroy();
		return false;
	}

	static const int fbAttribs[] = {
		GLX_X_RENDERABLE, True,
		GLX_DRAWABLE_TYPE, GLX_WINDOW_BIT,
		GLX_RENDER_TYPE, GLX_RGBA_BIT,
		GLX_X_VISUAL_TYPE, GLX_TRUE_COLOR,
		GLX_RED_SIZE, 8, GLX_GREEN_SIZE, 8, GLX_BLUE_SIZE, 8, GLX_ALPHA_SIZE, 8,
		GLX_DOUBLEBUFFER, True,
		None
	};
	int count = 0;
	GLXFBConfig* configs = glXChooseFBConfig(d.display, screen, fbAttribs, &count);
	if (!configs || count < 1) {
		std::cout << "OpenGLTest: no suitable GLX framebuffer config" << std::endl;
		if (configs)
			XFree(configs);
		Destroy();
		return false;
	}
	GLXFBConfig config = configs[0];
	XFree(configs);

	XVisualInfo* vi = glXGetVisualFromFBConfig(d.display, config);
	if (!vi) {
		std::cout << "OpenGLTest: no X visual for the GLX config" << std::endl;
		Destroy();
		return false;
	}
	const Window root = RootWindow(d.display, vi->screen);
	d.colormap = XCreateColormap(d.display, root, vi->visual, AllocNone);

	XSetWindowAttributes swa {};
	swa.colormap = d.colormap;
	swa.background_pixel = 0;
	swa.border_pixel = 0;
	swa.event_mask = StructureNotifyMask | KeyPressMask | ButtonPressMask;
	if (place.width > 0 && place.height > 0) {
		width = place.width;
		height = place.height;
	}
	const bool placed = place.x >= 0 && place.y >= 0;
	d.window = XCreateWindow(d.display, root, placed ? place.x : 0, placed ? place.y : 0, width, height, 0,
		vi->depth, InputOutput, vi->visual, CWColormap | CWBackPixel | CWBorderPixel | CWEventMask, &swa);
	XFree(vi);

	// a position given by the user: window managers honour USPosition
	XSizeHints* hints = XAllocSizeHints();
	if (hints) {
		hints->flags = PSize | (placed ? (USPosition | PPosition) : 0) | (place.width > 0 ? USSize : 0);
		hints->x = placed ? place.x : 0;
		hints->y = placed ? place.y : 0;
		hints->width = width;
		hints->height = height;
		XSetWMNormalHints(d.display, d.window, hints);
		XFree(hints);
	}
	// owner's process id (EWMH), so scripts and window managers can tell whose window it is
	const long pid = static_cast<long>(getpid());
	XChangeProperty(d.display, d.window, XInternAtom(d.display, "_NET_WM_PID", False), XA_CARDINAL, 32,
		PropModeReplace, reinterpret_cast<const unsigned char*>(&pid), 1);

	d.netWmState = XInternAtom(d.display, "_NET_WM_STATE", False);
	d.netWmStateFullscreen = XInternAtom(d.display, "_NET_WM_STATE_FULLSCREEN", False);
	{
		static char empty[1] = { 0 };
		XColor black {};
		const Pixmap pm = XCreateBitmapFromData(d.display, d.window, empty, 1, 1);
		d.blankCursor = XCreatePixmapCursor(d.display, pm, pm, &black, &black, 0, 0);
		XFreePixmap(d.display, pm);
	}
	if (place.fullscreen) {
		// before mapping: the window opens fullscreen
		XChangeProperty(d.display, d.window, d.netWmState, XA_ATOM, 32, PropModeReplace,
			reinterpret_cast<const unsigned char*>(&d.netWmStateFullscreen), 1);
		XDefineCursor(d.display, d.window, d.blankCursor);
		d.fullscreen = true;
	}

	XStoreName(d.display, d.window, title);
	XClassHint hint;
	hint.res_name = const_cast<char*>("scsynth");
	hint.res_class = const_cast<char*>("SuperCollider");
	XSetClassHint(d.display, d.window, &hint);
	d.wmDelete = XInternAtom(d.display, "WM_DELETE_WINDOW", False);
	XSetWMProtocols(d.display, d.window, &d.wmDelete, 1);
	XMapWindow(d.display, d.window);

	static const int ctxAttribs[] = {
		GLX_CONTEXT_MAJOR_VERSION_ARB, 4,
		GLX_CONTEXT_MINOR_VERSION_ARB, 3,
		GLX_CONTEXT_PROFILE_MASK_ARB, GLX_CONTEXT_CORE_PROFILE_BIT_ARB,
		None
	};
	d.context = glXCreateContextAttribsARB(d.display, config, nullptr, True, ctxAttribs);
	XSync(d.display, False);
	if (!d.context) {
		std::cout << "OpenGLTest: could not create an OpenGL 4.3 core context" << std::endl;
		Destroy();
		return false;
	}
	if (!glXMakeCurrent(d.display, d.window, d.context)) {
		std::cout << "OpenGLTest: glXMakeCurrent failed" << std::endl;
		Destroy();
		return false;
	}

	// no vsync: a swap that waited for the display would hold the render loop back; the
	// engine presents at most kPresentHz times a second itself
	if (epoxy_has_glx_extension(d.display, screen, "GLX_EXT_swap_control"))
		glXSwapIntervalEXT(d.display, d.window, 0);
	else if (epoxy_has_glx_extension(d.display, screen, "GLX_MESA_swap_control"))
		glXSwapIntervalMESA(0);

	d.width = width;
	d.height = height;
	d.visible = true;
	return true;
}

void GLWindow::Destroy() {
	auto& d = *m_impl;
	if (!d.display)
		return;
	if (d.context) {
		glXMakeCurrent(d.display, None, nullptr);
		glXDestroyContext(d.display, d.context);
		d.context = nullptr;
	}
	if (d.blankCursor) {
		XFreeCursor(d.display, d.blankCursor);
		d.blankCursor = 0;
	}
	if (d.window) {
		XDestroyWindow(d.display, d.window);
		d.window = 0;
	}
	if (d.colormap) {
		XFreeColormap(d.display, d.colormap);
		d.colormap = 0;
	}
	XCloseDisplay(d.display);
	d.display = nullptr;
	d.visible = false;
}

bool GLWindow::HasContext() const { return m_impl->context != nullptr; }

bool GLWindow::IsVisible() const { return m_impl->visible; }

void GLWindow::GetFramebufferSize(int& width, int& height) const {
	width = m_impl->width;
	height = m_impl->height;
}

void GLWindow::SwapBuffers() {
	auto& d = *m_impl;
	if (d.visible)
		glXSwapBuffers(d.display, d.window);
}

void GLWindow::PollEvents() {
	auto& d = *m_impl;
	if (!d.display)
		return;
	while (XPending(d.display)) {
		XEvent event;
		XNextEvent(d.display, &event);
		switch (event.type) {
		case ConfigureNotify:
			d.width = event.xconfigure.width;
			d.height = event.xconfigure.height;
			break;
		case KeyPress: {
			const KeySym key = XLookupKeysym(&event.xkey, 0);
			if (key == XK_f || key == XK_F || key == XK_F11)
				SetFullscreen(!d.fullscreen);
			else if (key == XK_Escape && d.fullscreen)
				SetFullscreen(false);
			break;
		}
		case ButtonPress:
			if (event.xbutton.button == Button1) {
				if (event.xbutton.time - d.lastClick < 400)
					SetFullscreen(!d.fullscreen);
				d.lastClick = event.xbutton.time;
			}
			break;
		case ClientMessage:
			if (static_cast<Atom>(event.xclient.data.l[0]) == d.wmDelete) {
				// keep the context: the audio side still reads the offscreen frames
				XUnmapWindow(d.display, d.window);
				d.visible = false;
			}
			break;
		default:
			break;
		}
	}
}

} // namespace scGraphics

#else // GLFW

#include <atomic>
#include <thread>

namespace scGraphics {

namespace {
std::atomic<bool> glfwInitializing { false };
std::atomic<bool> glfwInitialized { false };

void ErrorCallback(int error, const char* description) {
	std::cout << "OpenGLTest: GLFW error " << error << ": " << description << std::endl;
}

bool InitGLFWOnce() {
	if (glfwInitialized.load(std::memory_order_acquire))
		return true;
	bool expected = false;
	if (glfwInitializing.compare_exchange_strong(expected, true, std::memory_order_acq_rel)) {
		glfwSetErrorCallback(ErrorCallback);
		glfwInitialized.store(glfwInit() == GLFW_TRUE, std::memory_order_release);
		glfwInitializing.store(false, std::memory_order_release);
	} else {
		while (glfwInitializing.load(std::memory_order_acquire))
			std::this_thread::yield();
	}
	return glfwInitialized.load(std::memory_order_acquire);
}
} // namespace

struct GLWindow::Impl {
	GLFWwindow* window = nullptr;
	bool visible = false;
};

GLWindow::GLWindow() : m_impl(std::make_unique<Impl>()) {}

GLWindow::~GLWindow() { Destroy(); }

bool GLWindow::Create(int width, int height, const char* title, const WindowPlacement& place) {
	if (!InitGLFWOnce())
		return false;
	glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 4);
	glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
	glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
	if (place.width > 0 && place.height > 0) {
		width = place.width;
		height = place.height;
	}
	// GLFW build (Windows): position and fullscreen at start only, no key toggle (untested)
	GLFWmonitor* monitor = place.fullscreen ? glfwGetPrimaryMonitor() : nullptr;
	const GLFWvidmode* mode = monitor ? glfwGetVideoMode(monitor) : nullptr;
	m_impl->window = mode ? glfwCreateWindow(mode->width, mode->height, title, monitor, nullptr)
	                      : glfwCreateWindow(width, height, title, nullptr, nullptr);
	if (!m_impl->window)
		return false;
	if (!monitor && place.x >= 0 && place.y >= 0)
		glfwSetWindowPos(m_impl->window, place.x, place.y);
	glfwMakeContextCurrent(m_impl->window);
	gladLoadGL();
	glfwSwapInterval(0); // no vsync: the engine paces presenting itself
	m_impl->visible = true;
	return true;
}

void GLWindow::Destroy() {
	if (m_impl->window) {
		glfwDestroyWindow(m_impl->window);
		m_impl->window = nullptr;
	}
	m_impl->visible = false;
}

bool GLWindow::HasContext() const { return m_impl->window != nullptr; }

bool GLWindow::IsVisible() const { return m_impl->visible; }

void GLWindow::SetFullscreen(bool) {}

void GLWindow::GetFramebufferSize(int& width, int& height) const {
	glfwGetFramebufferSize(m_impl->window, &width, &height);
}

void GLWindow::SwapBuffers() {
	if (m_impl->visible)
		glfwSwapBuffers(m_impl->window);
}

void GLWindow::PollEvents() {
	if (!m_impl->window)
		return;
	glfwPollEvents();
	if (m_impl->visible && glfwWindowShouldClose(m_impl->window)) {
		glfwHideWindow(m_impl->window);
		m_impl->visible = false;
	}
}

} // namespace scGraphics

#endif


#pragma once
#include "utils/GLHeaders.h"

#include <algorithm>
#include <cstring>
#include <functional>
#include <iostream>
#include <fstream>
#include <sstream>
#include <filesystem>
#include <thread>
#include <chrono>
#include <atomic>
#include <array>
#include <string>

namespace scGraphics {

	struct Vertex
	{
		float x, y, z;
	};
	struct Index
	{
		int idx1, idx2, idx3;
	};

	struct InterpolationState {
		int x = 0;
		int y = 0;
		int x1 = 0;
		int y1 = 0;
		float xCoord = 0.f;
		float yCoord = 0.f;
		float xFrac = 0.f;
		float yFrac = 0.f;
		int srcIdx00 = 0;
		int srcIdx10 = 0;
		int srcIdx01 = 0;
		int srcIdx11 = 0;
		float pixel00 = 0;
		float pixel10 = 0;
		float pixel01 = 0;
		float pixel11 = 0;
	};
	/*
	struct Buffer
	{
		float bufNum = -1.f;
		bool bBufChanged = false;
		SndBuf* pBuf = nullptr;
	};*/

	// Column-major MVP that shows the full-window quad with the texture's aspect ratio,
	// centred, with bars where the window's shape differs:
	// scale(sx, sy, 1) followed by ortho(-1, 1, -1, 1, -1, 1) = diag(sx, sy, -1, 1).
	// The post shaders map gl_FragCoord to texture coordinates the same way (texResolution).
	inline void GetOrthoMVP(float mvp[16], int width, int height, float texAspect = 1.0f)
	{
		const float winAspect = (height > 0) ? (float)width / (float)height : 1.0f;
		if (!(texAspect > 0.0f))
			texAspect = 1.0f;
		float sx = 1.0f, sy = 1.0f;
		if (winAspect > texAspect)
			sx = texAspect / winAspect; // window wider than the texture: bars left and right
		else
			sy = winAspect / texAspect; // taller: bars top and bottom

		for (int i = 0; i < 16; ++i)
			mvp[i] = 0.0f;
		mvp[0] = sx;
		mvp[5] = sy;
		mvp[10] = -1.0f;
		mvp[15] = 1.0f;
	}

	inline void checkOpenGLError(const char* where = nullptr) {
		GLenum error = glGetError();
		if (error != GL_NO_ERROR) {
			std::cout << "OpenGL Error: " << error;
			if (where)
				std::cout << " at " << where;
			std::cout << std::endl;
		}
	}

} //namespace scGraphics

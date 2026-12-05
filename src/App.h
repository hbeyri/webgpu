#pragma once

#include "core/Pair.h"
#include "core/Result.h"
#include "core/String.h"

#include <webgpu/webgpu.h>
#include <GLFW/glfw3.h>

class App
{
public:
	// Initialize everything, or return an error message if something failed.
	// On failure, everything that was already initialized is released.
	HB::TResult<void, HB::CString> Initialize();

	// Uninitialize everything that was initialized. Safe to call after a
	// failed or partial Initialize(), and safe to call more than once.
	void Terminate();

	// Draw a frame and handle events
	void MainLoop();

	// Return true as long as the main loop should keep on running
	bool IsRunning();

	WGPUInstance GetInstance() const { return m_Instance; }
	WGPUDevice GetDevice() const { return m_Device; }
	WGPUQueue GetQueue() const { return m_Queue; }

private:
	GLFWwindow* m_Window = nullptr;
	WGPUInstance m_Instance = nullptr;
	WGPUDevice m_Device = nullptr;
	WGPUQueue m_Queue = nullptr;
	WGPUSurface m_Surface = nullptr;
	// Kept so the surface can be configured again when it becomes outdated.
	// The width and height are filled in by ConfigureSurface().
	WGPUSurfaceConfiguration m_SurfaceConfig = {};
	// True between a successful wgpuSurfaceConfigure and wgpuSurfaceUnconfigure
	bool m_SurfaceConfigured = false;

	// Configure the surface at the window's current framebuffer size. Leaves
	// m_SurfaceConfigured unchanged if the framebuffer is empty (minimized).
	void ConfigureSurface();

	// Unconfigure the surface if needed, then release it. Does nothing if
	// there is no surface.
	void ReleaseSurface();

	// Return the surface texture and a view of it, or a null view if there is
	// nothing to draw into this frame.
	HB::TPair<WGPUSurfaceTexture, WGPUTextureView> GetNextSurfaceViewData();
};

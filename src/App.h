#pragma once

#include "core/Pair.h"
#include "core/Result.h"
#include "core/String.h"

#include <webgpu/webgpu.h>
#include <GLFW/glfw3.h>

namespace HB
{

class CApp
{
public:
	// Initialize everything, or return an error message if something failed.
	// On failure, everything that was already initialized is released.
	TResult<void, CString> Initialize();

	// Uninitialize everything that was initialized. Safe to call after a
	// failed or partial Initialize(), and safe to call more than once.
	void Terminate();

	// Draw a frame and handle events
	void MainLoop();

	// Return true as long as the main loop should keep on running
	bool IsRunning() const;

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
	// Draws the triangle into the surface texture
	WGPURenderPipeline m_Pipeline = nullptr;

	// Create m_Pipeline, or return the WebGPU error message if creating it or
	// its shader failed. Needs the device and the surface format.
	TResult<void, CString> InitializePipeline();

	// Configure the surface at the window's current framebuffer size. Leaves
	// m_SurfaceConfigured unchanged if the framebuffer is empty (minimized).
	void ConfigureSurface();

	// Unconfigure the surface if needed, then release it. Does nothing if
	// there is no surface.
	void ReleaseSurface();

	// Return the surface texture and a view of it, or a null view if there is
	// nothing to draw into this frame.
	TPair<WGPUSurfaceTexture, WGPUTextureView> GetNextSurfaceViewData();

	WGPULimits GetRequiredLimits(WGPUAdapter adapter) const;
};

} // namespace HB

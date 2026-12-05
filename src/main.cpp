#include "App.h"

#include <cstdlib>
#include <iostream>

#ifdef __EMSCRIPTEN__
#include <emscripten.h>
#endif

int main(int, char**)
{
	HB::CApp app;
	auto init_result = app.Initialize();
	if(init_result.IsErr())
	{
		std::cerr<< init_result.GetError() << std::endl;
		return EXIT_FAILURE;
	}

#ifdef __EMSCRIPTEN__
	// A blocking loop would freeze the browser tab, so let the browser call
	// MainLoop once per frame instead. With simulate_infinite_loop = true this
	// call never returns, which keeps `app` alive. The page has no close
	// button, so Terminate() is not called on the web.
	emscripten_set_main_loop_arg(
		[](void* userData) { static_cast<HB::CApp*>(userData)->MainLoop(); },
		&app, 0, true);
#else
	while (app.IsRunning())
	{
		app.MainLoop();
	}

	std::cout << "Window is closed. Exiting..." << std::endl;
	app.Terminate();
#endif

	return 0;
}

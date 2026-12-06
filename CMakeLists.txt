cmake_minimum_required(VERSION 3.24)

project(webgpuapp LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# Use Dawn as the default WebGPU backend; override with -DWEBGPU_BACKEND=WGPU.
# On the web (Emscripten) the browser provides WebGPU, so the backend is
# emdawnwebgpu: Dawn's bindings from the C API to the browser's JavaScript API.
if(EMSCRIPTEN)
    set(WEBGPU_BACKEND "EMDAWNWEBGPU" CACHE STRING "Backend implementation of WebGPU. Possible values are EMSCRIPTEN, EMDAWNWEBGPU, WGPU and DAWN")
else()
    set(WEBGPU_BACKEND "DAWN" CACHE STRING "Backend implementation of WebGPU. Possible values are EMSCRIPTEN, EMDAWNWEBGPU, WGPU and DAWN")
endif()

# The emdawnwebgpu release to use on the web: a tag of github.com/google/dawn.
# This one is the release closest to where the chromium/8059 branch (see
# DAWN_VERSION below) was cut, so the API on the web matches the native one.
set(EMDAWNWEBGPU_VERSION "v20260914.212600" CACHE STRING "Version of emdawnwebgpu to use: a release tag of github.com/google/dawn")

# Build Dawn from source, using the branch that matches Chrome stable (Chrome 155)
option(WEBGPU_BUILD_FROM_SOURCE "Build the WebGPU backend from source instead of downloading a prebuilt one" ON)
set(DAWN_VERSION "8059" CACHE STRING "Dawn version to use: the number after 'chromium/' in a Dawn branch name")

# Share one copy of the Dawn source between all build folders (debug, release, ...).
# Each build folder still compiles Dawn on its own, but the source and its
# dependencies are only downloaded once. Each Dawn version gets its own
# subfolder, computed on every configure so that changing DAWN_VERSION in an
# existing build folder switches to the right one.
set(DAWN_SHARED_SOURCE_ROOT "${CMAKE_SOURCE_DIR}/build/_shared" CACHE PATH
    "Folder holding the shared Dawn source (one dawn-<version> subfolder per version)")
set(DAWN_SHARED_SOURCE_DIR "${DAWN_SHARED_SOURCE_ROOT}/dawn-${DAWN_VERSION}")

string(TOUPPER "${WEBGPU_BACKEND}" WEBGPU_BACKEND_UPPER)
# FetchContent saves FETCHCONTENT_SOURCE_DIR_DAWN in the cache once set, so
# only skip this block when it points outside our shared folder (set by hand on purpose)
string(FIND "${FETCHCONTENT_SOURCE_DIR_DAWN}" "${DAWN_SHARED_SOURCE_ROOT}/dawn-" dawn_dir_is_ours)
if(WEBGPU_BACKEND_UPPER STREQUAL "DAWN" AND WEBGPU_BUILD_FROM_SOURCE
        AND (NOT FETCHCONTENT_SOURCE_DIR_DAWN OR dawn_dir_is_ours EQUAL 0))
    # The stamp file is written only after a complete download, so an
    # interrupted download is retried on the next configure
    set(dawn_stamp "${DAWN_SHARED_SOURCE_DIR}/.webgpuapp-fetched")
    if(NOT EXISTS "${dawn_stamp}")
        find_package(Git REQUIRED)
        message(STATUS "Downloading Dawn chromium/${DAWN_VERSION} source into '${DAWN_SHARED_SOURCE_DIR}'")
        file(MAKE_DIRECTORY "${DAWN_SHARED_SOURCE_DIR}")
        foreach(git_args
                "init;--quiet"
                "fetch;--depth=1;https://dawn.googlesource.com/dawn;chromium/${DAWN_VERSION}"
                "reset;--hard;--quiet;FETCH_HEAD")
            execute_process(
                COMMAND "${GIT_EXECUTABLE}" ${git_args}
                WORKING_DIRECTORY "${DAWN_SHARED_SOURCE_DIR}"
                RESULT_VARIABLE git_result)
            if(NOT git_result EQUAL 0)
                message(FATAL_ERROR "Downloading the Dawn source failed: git ${git_args}")
            endif()
        endforeach()
        file(TOUCH "${dawn_stamp}")
    endif()

    # Apply our patch for this Dawn version, if there is one. It makes Dawn's
    # tools/fetch_dawn_dependencies.py skip dependencies we don't build (DXC,
    # DirectX headers, protobuf, googletest, google benchmark). This has to
    # happen before Dawn's own CMake runs that script.
    set(dawn_patch "${CMAKE_SOURCE_DIR}/cmake/patches/dawn-${DAWN_VERSION}.patch")
    if(EXISTS "${dawn_patch}")
        find_package(Git REQUIRED)
        # If the patch can be reversed, it's already applied
        execute_process(
            COMMAND "${GIT_EXECUTABLE}" apply --reverse --check "${dawn_patch}"
            WORKING_DIRECTORY "${DAWN_SHARED_SOURCE_DIR}"
            RESULT_VARIABLE patch_applied
            OUTPUT_QUIET ERROR_QUIET)
        if(NOT patch_applied EQUAL 0)
            execute_process(
                COMMAND "${GIT_EXECUTABLE}" apply "${dawn_patch}"
                WORKING_DIRECTORY "${DAWN_SHARED_SOURCE_DIR}"
                RESULT_VARIABLE patch_result
                ERROR_VARIABLE patch_error)
            if(NOT patch_result EQUAL 0)
                message(FATAL_ERROR "Applying '${dawn_patch}' to Dawn failed:\n${patch_error}")
            endif()
            message(STATUS "Applied '${dawn_patch}' to Dawn")
        endif()

        # Dawn's CMakeLists.txt defaults DAWN_BUILD_PROTOBUF to ON, but the patch
        # skips protobuf. A normal variable overrides that option, even if ON is cached.
        set(DAWN_BUILD_PROTOBUF OFF)
    endif()

    # Tell FetchContent (used by webgpu/dawn) to use this folder instead of
    # downloading Dawn into the build folder
    set(FETCHCONTENT_SOURCE_DIR_DAWN "${DAWN_SHARED_SOURCE_DIR}")
endif()

# Need to add glfw folder before adding webgpu folder, otherwise Dawn provides
# its own version
if (NOT EMSCRIPTEN)
    # Add the 'glfw' directory, which contains the definition of a 'glfw' target
    add_subdirectory(glfw)
else()
    # Create a mock 'glfw' target that just sets the `-sUSE_GLFW=3` link option:
    add_library(glfw INTERFACE)
    target_link_options(glfw INTERFACE -sUSE_GLFW=3)
endif()
# In both cases, we can now link to the 'glfw' target

# Stop GLFW/glfw3.h from including an OpenGL header: we draw with WebGPU.
# Without this it includes <GL/gl.h> on Linux, which needs an OpenGL
# development package installed.
target_compile_definitions(glfw INTERFACE GLFW_INCLUDE_NONE)

add_subdirectory(webgpu)
add_subdirectory(glfw3webgpu)
add_subdirectory(doctest)

# Every source file except main.cpp. Also compiled into the tests.
set(WEBGPUAPP_SOURCES
    "${CMAKE_CURRENT_SOURCE_DIR}/src/App.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/core/Abort.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/core/Array.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/core/Optional.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/core/Pair.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/core/Result.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/core/SmallArray.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/core/String.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/core/StringView.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/core/Variant.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/webgpu-utils.cpp"
)

add_executable(${PROJECT_NAME} src/main.cpp ${WEBGPUAPP_SOURCES})

# Warning flags for our own code only, not for dependencies like Dawn
function(webgpuapp_set_warnings target)
    # Treat warnings as errors
    set_target_properties(${target} PROPERTIES COMPILE_WARNING_AS_ERROR ON)
    if(MSVC)
        # C4324 ("structure was padded due to alignment specifier") only
        # reports the padding that alignas asks for, such as TSmallArray's
        # inline buffer holding an over-aligned type
        target_compile_options(${target} PRIVATE /W4 /wd4324)
    else()
        target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic -Wshadow -Wnon-virtual-dtor
            -Wno-missing-braces -Wno-switch)
    endif()
    # GCC's -Wstringop-overflow gives false positives in optimized builds: in
    # the CString tests, GCC 15 warns about TArrayBase moving chars into a
    # 2-byte allocation on a path that can't happen, since the array only
    # reallocates to grow. -Wmaybe-uninitialized does the same: in the TVariant
    # tests, GCC 15 warns that copy-assigning a TVariant holding an int reads
    # the std::vector member it never constructed, on the dispatch path for
    # the other index, which can't be taken
    if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
        target_compile_options(${target} PRIVATE -Wno-stringop-overflow -Wno-maybe-uninitialized)
    endif()
endfunction()
webgpuapp_set_warnings(${PROJECT_NAME})

target_link_libraries(${PROJECT_NAME} PRIVATE webgpu glfw glfw3webgpu doctest)

# Leave the unit tests out of the app
target_compile_definitions(${PROJECT_NAME} PRIVATE DOCTEST_CONFIG_DISABLE)

# When WebGPU is a shared library (.dll/.so/.dylib), the application's binary
# must find it at runtime, so we copy it next to the binary. Dawn built from
# source is a static library linked into the binary, so there's nothing to copy.
set(webgpu_is_static_dawn FALSE)
if(TARGET webgpu_dawn)
    get_target_property(webgpu_dawn_type webgpu_dawn TYPE)
    if(webgpu_dawn_type STREQUAL "STATIC_LIBRARY")
        set(webgpu_is_static_dawn TRUE)
    endif()
endif()
if(NOT webgpu_is_static_dawn)
    target_copy_webgpu_binaries(${PROJECT_NAME})
endif()

# Disable RTTI and exceptions
if(MSVC)
    # CMake's default CMAKE_CXX_FLAGS has /GR /EHsc; remove them so they don't conflict
    string(REPLACE "/GR" "" CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS}")
    string(REPLACE "/EHsc" "" CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS}")
    target_compile_options(${PROJECT_NAME} PRIVATE /GR- /EHs-c-)
    target_compile_definitions(${PROJECT_NAME} PRIVATE _HAS_EXCEPTIONS=0)
else()
    target_compile_options(${PROJECT_NAME} PRIVATE -fno-rtti -fno-exceptions)
endif()

# Options that are specific to Emscripten
if (EMSCRIPTEN)
    # Generate a full web page rather than a simple WebAssembly module
    set_target_properties(${PROJECT_NAME} PROPERTIES SUFFIX ".html")
    # Let C++ code pause while the browser finishes asynchronous work. Needed by
    # wgpuInstanceWaitAny with a timeout (used in RequestAdapterSync and
    # RequestDeviceSync), and it also enables emscripten_sleep()
    target_link_options(${PROJECT_NAME} PRIVATE -sASYNCIFY)
endif()

# Unit tests (native builds only), run with: ctest --preset debug
if(NOT EMSCRIPTEN)
    enable_testing()
    add_subdirectory(tests)
endif()

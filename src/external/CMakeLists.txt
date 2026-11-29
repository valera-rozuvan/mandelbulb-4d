# Third-party libraries. Everything is compiled from the sources in this
# directory; see README.md next to this file for versions and licenses.
#
# Targets provided for the application:
#   SDL3::SDL3   window, 2D renderer, process launching, PNG loading
#   imgui        Dear ImGui with its SDL3 + SDL_Renderer backends

set(MB4D_SDL_DIR         "${CMAKE_CURRENT_SOURCE_DIR}/sdl-3.4.20")
set(MB4D_IMGUI_DIR       "${CMAKE_CURRENT_SOURCE_DIR}/imgui-1.93.0")
set(MB4D_X11_HEADERS_DIR "${CMAKE_CURRENT_SOURCE_DIR}/x11-headers/include")

# Sets the default of an option of a bundled library. A value given on the
# command line (-D<name>=...) still wins.
macro(mb4d_default name value)
  set(${name} ${value} CACHE BOOL "")
endmacro()

### SDL ###

mb4d_default(SDL_SHARED       OFF)
mb4d_default(SDL_STATIC       ON)
mb4d_default(SDL_TEST_LIBRARY OFF)
mb4d_default(SDL_EXAMPLES     OFF)
mb4d_default(SDL_INSTALL      OFF)
mb4d_default(SDL_UNINSTALL    OFF)

# Parts of SDL the application does not use.
mb4d_default(SDL_AUDIO    OFF)
mb4d_default(SDL_CAMERA   OFF)
mb4d_default(SDL_GPU      OFF)
mb4d_default(SDL_HAPTIC   OFF)
mb4d_default(SDL_HIDAPI   OFF)
mb4d_default(SDL_JOYSTICK OFF)
mb4d_default(SDL_POWER    OFF)
mb4d_default(SDL_SENSOR   OFF)
mb4d_default(SDL_TRAY     OFF)

# Drawing goes through SDL_Renderer: Direct3D on Windows, Metal on macOS,
# OpenGL ES on Linux, with SDL's software renderer as the fallback everywhere.
# Desktop OpenGL and Vulkan are not needed (and on Linux they would require
# the system's GL / xcb headers).
mb4d_default(SDL_OPENGL OFF)
mb4d_default(SDL_VULKAN OFF)

if(UNIX AND NOT APPLE)
  # Everything below would make SDL pick up development packages from the
  # host when they happen to be installed. They are switched off so that the
  # build is the same on every machine. Any of them can be turned back on
  # with -D<name>=ON if the matching -dev packages are installed.
  mb4d_default(SDL_WAYLAND        OFF)  # needs wayland-scanner, libwayland, xkbcommon
  mb4d_default(SDL_KMSDRM         OFF)
  mb4d_default(SDL_DBUS           OFF)
  mb4d_default(SDL_IBUS           OFF)
  mb4d_default(SDL_FRIBIDI        OFF)
  mb4d_default(SDL_LIBTHAI        OFF)
  mb4d_default(SDL_LIBUDEV        OFF)
  mb4d_default(SDL_LIBURING       OFF)
  mb4d_default(SDL_X11_XSCRNSAVER OFF)  # headers not bundled
  mb4d_default(SDL_X11_XTEST      OFF)  # headers not bundled

  if(MB4D_USE_BUNDLED_X11_HEADERS)
    include("${CMAKE_CURRENT_SOURCE_DIR}/cmake/BundledX11.cmake")
  endif()
endif()

add_subdirectory("${MB4D_SDL_DIR}" sdl EXCLUDE_FROM_ALL)
set_target_properties(SDL3-static PROPERTIES FOLDER "external")

### Dear ImGui ###

add_library(imgui STATIC
  "${MB4D_IMGUI_DIR}/imgui.cpp"
  "${MB4D_IMGUI_DIR}/imgui_draw.cpp"
  "${MB4D_IMGUI_DIR}/imgui_tables.cpp"
  "${MB4D_IMGUI_DIR}/imgui_widgets.cpp"
  "${MB4D_IMGUI_DIR}/backends/imgui_impl_sdl3.cpp"
  "${MB4D_IMGUI_DIR}/backends/imgui_impl_sdlrenderer3.cpp"
  "${MB4D_IMGUI_DIR}/misc/cpp/imgui_stdlib.cpp"
)
target_include_directories(imgui PUBLIC
  "${MB4D_IMGUI_DIR}"
  "${MB4D_IMGUI_DIR}/backends"
  "${MB4D_IMGUI_DIR}/misc/cpp"
)
# imgui_demo.cpp is not part of the build.
target_compile_definitions(imgui PUBLIC IMGUI_DISABLE_DEMO_WINDOWS)
target_link_libraries(imgui PUBLIC SDL3::SDL3)
set_target_properties(imgui PROPERTIES FOLDER "external")

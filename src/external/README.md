# Third-party libraries

Everything the application needs besides the compiler and the operating system
SDK is in this directory and is built from source by `CMakeLists.txt`.

| Directory | Library | Version | License | Used on |
| --- | --- | --- | --- | --- |
| `sdl-3.4.20` | [SDL](https://github.com/libsdl-org/SDL) - window, input, 2D drawing, starting processes, reading PNG files | 3.4.20 | zlib | all |
| `imgui-1.93.0` | [Dear ImGui](https://github.com/ocornut/imgui) - user interface | 1.93.0 | MIT | all |
| `x11-headers` | X.Org header files | see below | MIT/X11 style, see `x11-headers/licenses` | Linux |

## What was taken from upstream

- **SDL**: `cmake/`, `include/`, `src/`, `wayland-protocols/`,
  `CMakeLists.txt`, `LICENSE.txt` and `README.md` of the `release-3.4.20` tag.
  The other top-level directories (tests, examples, documentation, IDE and
  Android projects) are not needed to build the library and are left out.
  `REVISION.txt` was added, as in SDL's own release archives, so that SDL does
  not ask git for its version. No file is modified.
  Note for committing: SDL's own `.gitignore` in `src/render/gpu/shaders`
  hides seven `.hlsl` shader sources from `git add`. They are not used by the
  build; `git add -f` includes them anyway.
- **Dear ImGui**: the core files (`imgui*.cpp`, `imgui*.h`, `imstb_*.h`,
  `imconfig.h`), the two backends used here
  (`backends/imgui_impl_sdl3.*`, `backends/imgui_impl_sdlrenderer3.*`),
  `misc/cpp/imgui_stdlib.*` and the license. `imgui_demo.cpp` is left out.
  No file is modified.
- **x11-headers**: the `X11/` include directory from the Ubuntu 24.04
  packages `libx11-dev` 1.8.7, `x11proto-dev` 2023.2, `libxrandr-dev` 1.5.2,
  `libxinerama-dev` 1.1.4, `libxcursor-dev` 1.2.1, `libxi-dev` 1.8.1,
  `libxext-dev` 1.3.4, `libxrender-dev` 0.9.10 and `libxfixes-dev` 6.0.0,
  with each package's copyright file in `x11-headers/licenses`.

## How SDL is configured

`CMakeLists.txt` switches off the parts of SDL the application does not use
(audio, camera, joystick, haptic, sensors, GPU API, ...). What remains is
video, events, the 2D renderer, processes, file dialogs and the PNG loader.

Drawing goes through SDL's 2D renderer, which picks Direct3D on Windows,
Metal on macOS and OpenGL ES on Linux, and falls back to its software
renderer. Desktop OpenGL and Vulkan are switched off.

## Building on Linux without development packages

SDL does not link against libX11 and friends. It opens them with `dlopen()`
when the program starts, so compiling only needs their header files and their
file names. `cmake/BundledX11.cmake` gives SDL both: the headers bundled in
`x11-headers/`, and the standard file names (`libX11.so.6`, ...). That is why
no `lib*-dev` package has to be installed.

For the same reason everything in SDL that would use a development package
when one happens to be installed is switched off: Wayland, D-Bus, IBus,
udev and a few more (the list is in `CMakeLists.txt`). Two consequences:

- The program uses X11. On a Wayland desktop it runs through XWayland.
- File dialogs ("Browse...") are shown through the `zenity` program. Without
  it the paths have to be typed.

Each of these can be turned back on with `-D<option>=ON` when the matching
development packages are installed. For the options the main README names,
the packages are (Debian and Ubuntu names):

| Option | Packages |
| --- | --- |
| `-DSDL_WAYLAND=ON` | `pkg-config libwayland-dev libxkbcommon-dev libegl-dev`, plus `libdecor-0-dev` for the title bar on desktops that do not draw one for the program (GNOME) |
| `-DSDL_DBUS=ON` | `pkg-config libdbus-1-dev` |
| `-DMB4D_USE_BUNDLED_X11_HEADERS=OFF` (SDL looks for the system's X11 headers and libraries in its usual way) | `libx11-dev libxext-dev libxcursor-dev libxi-dev libxfixes-dev libxrandr-dev libxrender-dev` |

SDL does not treat a missing package as an error. When `pkg-config` or one of
the packages is not there, the first `cmake` command still succeeds and the
feature is left out without further notice. The summary SDL prints at the end
of that command shows what was really decided:

```
--   SDL_WAYLAND                 (Wanted: ON): OFF
```

Only `-DMB4D_USE_BUNDLED_X11_HEADERS=OFF` without the X11 packages stops with
an error, because then no way to open a window is left.

Wayland, libdecor and D-Bus are opened with `dlopen()` like X11, so none of
the options adds a library the program is linked against.

## Updating a library

Replace the directory with the same selection of files from the new release,
rename it to the new version and adjust the matching path at the top of
`CMakeLists.txt`. After an SDL update, compare `cmake/BundledX11.cmake` with
the `CheckX11` macro in SDL's `cmake/sdlchecks.cmake`: it fills in variables
that macro computes.

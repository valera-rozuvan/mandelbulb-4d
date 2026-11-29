# mandelbulb-4d

```text
!! Work in progress !!

a lot remains to be done
```

artistic tool for 3D fractal generation, including the Mandelbulb

![Mandelbulb 4D showing a finished render](img/screenshot_frontend.png)

`mb4d_gui` is the application: you set the parameters of a picture in its
window and press "Render". The picture is calculated by a renderer of two
programs, `mb4d_server` and `mb4d_client`, on this machine or on several
machines together. Every machine produces exactly the same pixels, whatever
its system, compiler or processor.

**User manual: <https://valera-rozuvan.github.io/mandelbulb-4d/>** - building
on Linux, macOS and Windows, the application with screenshots, every parameter
with test renders, and the stand-alone renderer.

## Build instructions

All third-party libraries are part of this repository (see
[src/external](./src/external/README.md)) and are compiled along with the
programs. The only things you need to install are
[CMake](https://cmake.org/download/) 3.16 or newer and the C/C++ compiler of
your platform:

| System | Compiler |
| --- | --- |
| Linux | GCC (`gcc`, `g++`) and `make` |
| macOS | Clang - the Xcode command line tools (`xcode-select --install`) |
| Windows | MSVC - Visual Studio or the Build Tools, with the "Desktop development with C++" workload |

On Debian, Ubuntu and the systems based on them, the Linux line is
`sudo apt install git cmake gcc g++ make`; on Fedora it is
`sudo dnf install git cmake gcc gcc-c++ make`.

The steps are the same on every system:

```
  git clone https://github.com/valera-rozuvan/mandelbulb-4d
  cd mandelbulb-4d

  cmake -S . -B build
  cmake --build build --config Release
```

On Windows, run these from a "Developer PowerShell for VS" (or any terminal,
if CMake finds Visual Studio on its own).

The build leaves three programs side by side in `build/bin` (on Windows in
`build\bin\Release`): `mb4d_gui`, `mb4d_client` and `mb4d_server`. Start the
first one:

```
  ./build/bin/mb4d_gui                 # Linux, macOS
  .\build\bin\Release\mb4d_gui.exe    # Windows
```

A render needs at least one server: on the "Servers" tab, "Start server" runs
one on this machine. Then press "Render".

The renderer's two programs can also be built on their own, each by one
compiler command: see
[Building the renderer on its own](https://valera-rozuvan.github.io/mandelbulb-4d/renderer/one-line-build.html)
in the manual.

Cheers!

---

## license

The project `'mandelbulb-4d'` is licensed under the MIT License.

See [LICENSE](./LICENSE) for more details.

The bundled libraries keep their own licenses: see
[src/external](./src/external/README.md) and
[experiment/n1k12/LICENSE.txt](./experiment/n1k12/LICENSE.txt).

The latest source code is at
[github.com/valera-rozuvan/mandelbulb-4d](https://github.com/valera-rozuvan/mandelbulb-4d).

Copyright (c) 2016-2026 [Valera Rozuvan](https://valera.rozuvan.net/)

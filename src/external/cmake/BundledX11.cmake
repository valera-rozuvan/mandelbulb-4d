# Lets SDL build its X11 video driver without any X11 development package on
# the machine (MB4D_USE_BUNDLED_X11_HEADERS=ON).
#
# SDL does not link against the X11 libraries: it opens them by name with
# dlopen() when the program starts. To compile, it needs
#   1. the X11 header files          -> bundled in x11-headers/include
#   2. the file names to dlopen()    -> normally taken from the -dev packages
#
# This file supplies both by filling in, ahead of time, the cache variables
# that SDL's own detection (sdl-*/cmake/sdlchecks.cmake, macro CheckX11) would
# otherwise compute. The library names are the stable ABI names that every
# Linux distribution ships.
#
# When SDL is updated, compare this file with CheckX11 in the new version.

# SDL calls find_package(X11); answer with the bundled headers.
list(INSERT CMAKE_MODULE_PATH 0 "${CMAKE_CURRENT_LIST_DIR}")

# 1. Headers.
set(X11_INCLUDEDIR "${MB4D_X11_HEADERS_DIR}" CACHE PATH
  "X11 headers used to build SDL" FORCE)

# 2. Run-time library names. SDL only uses the file name part (it never links
#    these), so the directory does not have to exist on the build machine.
set(_mb4d_x11_libs
  X11:libX11.so.6
  XEXT:libXext.so.6
  XCURSOR:libXcursor.so.1
  XI:libXi.so.6
  XFIXES:libXfixes.so.3
  XRANDR:libXrandr.so.2
  XRENDER:libXrender.so.1
)
foreach(_mb4d_entry IN LISTS _mb4d_x11_libs)
  string(REPLACE ":" ";" _mb4d_entry "${_mb4d_entry}")
  list(GET _mb4d_entry 0 _mb4d_var)
  list(GET _mb4d_entry 1 _mb4d_soname)
  set(${_mb4d_var}_LIB "/usr/lib/${_mb4d_soname}" CACHE FILEPATH
    "Name SDL uses to dlopen() this library at run time" FORCE)
endforeach()
unset(_mb4d_x11_libs)
unset(_mb4d_entry)
unset(_mb4d_var)
unset(_mb4d_soname)

# 3. Three of SDL's feature tests link a test program against the libraries
#    above, which cannot work without the real files. Their answers depend
#    only on the headers, and the bundled headers (libXi 1.8.1, libX11 1.8.7)
#    provide all three.
set(HAVE_XINPUT2_SCROLLINFO          1 CACHE INTERNAL "XIScrollClassInfo (XInput 2.1)")
set(HAVE_XINPUT2_GESTURE             1 CACHE INTERNAL "XIGesturePinchEvent (XInput 2.4)")
set(SDL_VIDEO_DRIVER_X11_HAS_XKBLIB  1 CACHE INTERNAL "X11/XKBlib.h")

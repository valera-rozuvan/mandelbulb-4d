# FindX11 replacement used when MB4D_USE_BUNDLED_X11_HEADERS is ON
# (see BundledX11.cmake).
#
# SDL calls find_package(X11) while it looks for X11. With this file first in
# CMAKE_MODULE_PATH the answer is always the headers bundled in
# src/external/x11-headers, whether or not the machine has X11 development
# packages installed.

if(NOT MB4D_X11_HEADERS_DIR)
  message(FATAL_ERROR "MB4D_X11_HEADERS_DIR is not set")
endif()

foreach(_mb4d_header
    X11/Xlib.h
    X11/XKBlib.h
    X11/Xcursor/Xcursor.h
    X11/extensions/Xrandr.h
    X11/extensions/Xinerama.h
    X11/extensions/XInput2.h
    X11/extensions/shape.h)
  if(NOT EXISTS "${MB4D_X11_HEADERS_DIR}/${_mb4d_header}")
    message(FATAL_ERROR
      "Bundled X11 header missing: ${MB4D_X11_HEADERS_DIR}/${_mb4d_header}")
  endif()
endforeach()
unset(_mb4d_header)

set(X11_INCLUDE_DIR "${MB4D_X11_HEADERS_DIR}")
set(X11_LIBRARIES "")

foreach(_mb4d_component
    X11 Xrandr Xinerama Xkb Xcursor Xi Xshape Xext Xrender Xfixes)
  set(X11_${_mb4d_component}_INCLUDE_PATH "${MB4D_X11_HEADERS_DIR}")
  set(X11_${_mb4d_component}_FOUND TRUE)
endforeach()
unset(_mb4d_component)

set(X11_FOUND TRUE)

if(NOT X11_FIND_QUIETLY)
  message(STATUS "Using bundled X11 headers: ${MB4D_X11_HEADERS_DIR}")
endif()

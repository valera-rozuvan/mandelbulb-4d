# The renderer of experiment n1k12: a render server and the thin client that
# hands the work to one or more of them. See README.md in this folder.
#
# Targets:
#   mb4d_server   server.cpp, a render node
#   mb4d_client   client.cpp, the program the application starts
#
# Each program is one .cpp file that includes the three headers. The options
# below are the ones of the README's one-line build commands; the
# floating-point ones are what makes every machine render the same pixels, so
# they must not be changed:
#
#   g++, clang   -ffp-contract=off   no fused multiply-add
#   MSVC         /fp:precise         (its default, said out loud)
#
# The optimisation level and the language level (C++11) come from the build
# type and from the top-level CMakeLists.txt. "Fast math" options must never
# be added: samemath.h stops the compilation when it sees them.

set(THREADS_PREFER_PTHREAD_FLAG ON)
find_package(Threads REQUIRED)

set(MB4D_RENDERER_HEADERS
  renderer.h
  samemath.h
  net.h
)

foreach(program client server)
  set(target mb4d_${program})

  add_executable(${target} ${program}.cpp ${MB4D_RENDERER_HEADERS})

  if(MSVC)
    target_compile_options(${target} PRIVATE /fp:precise)
  else()
    target_compile_options(${target} PRIVATE -ffp-contract=off)
  endif()

  # std::thread: -pthread with g++ on Linux, nothing elsewhere.
  target_link_libraries(${target} PRIVATE Threads::Threads)

  # Winsock. Visual C++ also finds it through a #pragma in net.h; MinGW
  # needs it named here.
  if(WIN32)
    target_link_libraries(${target} PRIVATE ws2_32)
  endif()

  set_target_properties(${target} PROPERTIES FOLDER "renderer")
endforeach()

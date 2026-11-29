add_executable(mb4d_gui
  main.cpp
  app.hpp
  image_view.cpp
  image_view.hpp
  params.cpp
  params.hpp
  process_io.cpp
  process_io.hpp
  render_job.cpp
  render_job.hpp
  server_process.cpp
  server_process.hpp
  settings.cpp
  settings.hpp
  ui.cpp
)

target_include_directories(mb4d_gui PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")

target_compile_definitions(mb4d_gui PRIVATE
  $<$<CXX_COMPILER_ID:MSVC>:_CRT_SECURE_NO_WARNINGS>
)

target_link_libraries(mb4d_gui PRIVATE
  imgui
  SDL3::SDL3
)

if(MSVC)
  target_compile_options(mb4d_gui PRIVATE /W4 /MP)
elseif(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
  target_compile_options(mb4d_gui PRIVATE -Wall -Wextra -Wno-long-long -pedantic)
endif()

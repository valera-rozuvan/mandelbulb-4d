#ifndef PROCESS_IO_HPP
#define PROCESS_IO_HPP

#include <string>
#include <vector>
#include <SDL3/SDL.h>

// What the two child processes of this program have in common: the render
// client (render_job.hpp) and the local render server (server_process.hpp)
// are both started with their output connected to this program, and both
// are followed without ever waiting for them.

enum LogSource {
  LOG_APP,     // written by this program
  LOG_STDOUT,  // the child process, standard output
  LOG_STDERR   // the child process, standard error
};

struct LogLine {
  LogSource source;
  bool problem;      // shown highlighted
  std::string text;
};

// Why `program` cannot be started, or an empty text when nothing speaks
// against it. `what` names the program in the message ("client", "server").
//
// A name without a directory is looked up in PATH by the system; anything
// else is checked here, which gives a clearer message than a failed start.
std::string checkProgram(const std::string& program, const char* what);

// Starts `program` with `args`. It gets no input; what it writes to standard
// output and standard error can be read from `*out` and `*err`, which never
// block. Returns NULL (see SDL_GetError()) if the process cannot be started.
// The streams belong to the process: SDL_DestroyProcess() closes them.
SDL_Process* startProcess(
  const std::string& program, const std::vector<std::string>& args,
  SDL_IOStream** out, SDL_IOStream** err
);

// Moves everything that can be read from `stream` right now into `pending`
// and appends every complete line to `lines`, without its line end. Empty
// lines are dropped. Text after the last line end stays in `pending` for the
// next call. Returns true if anything was read.
bool readLines(SDL_IOStream* stream, std::string& pending, std::vector<std::string>& lines);

#endif // PROCESS_IO_HPP

#include <ctype.h>
#include "process_io.hpp"

std::string checkProgram(const std::string& program, const char* what)
{
  if (program.empty()) {
    return std::string("No ") + what + " executable is set.";
  }

  if (program.find_first_of("/\\") == std::string::npos) {
    return std::string();  // a bare name: left to the system's search in PATH
  }

  std::string name = what;
  if (!name.empty()) {
    name[0] = (char)toupper((unsigned char)name[0]);
  }

  SDL_PathInfo info;

  if (!SDL_GetPathInfo(program.c_str(), &info)) {
    return name + " executable not found: " + program;
  }
  if (info.type != SDL_PATHTYPE_FILE) {
    return std::string("The ") + what + " path is not a file: " + program;
  }

  return std::string();
}

SDL_Process* startProcess(
  const std::string& program, const std::vector<std::string>& args,
  SDL_IOStream** out, SDL_IOStream** err
)
{
  std::vector<const char*> argv;
  argv.push_back(program.c_str());
  for (size_t i = 0; i < args.size(); i += 1) {
    argv.push_back(args[i].c_str());
  }
  argv.push_back(NULL);

  SDL_PropertiesID props = SDL_CreateProperties();
  SDL_SetPointerProperty(props, SDL_PROP_PROCESS_CREATE_ARGS_POINTER, (void*)argv.data());
  SDL_SetNumberProperty(props, SDL_PROP_PROCESS_CREATE_STDIN_NUMBER, SDL_PROCESS_STDIO_NULL);
  SDL_SetNumberProperty(props, SDL_PROP_PROCESS_CREATE_STDOUT_NUMBER, SDL_PROCESS_STDIO_APP);
  SDL_SetNumberProperty(props, SDL_PROP_PROCESS_CREATE_STDERR_NUMBER, SDL_PROCESS_STDIO_APP);

  SDL_Process* process = SDL_CreateProcessWithProperties(props);
  SDL_DestroyProperties(props);

  *out = NULL;
  *err = NULL;

  if (process != NULL) {
    SDL_PropertiesID processProps = SDL_GetProcessProperties(process);

    *out = (SDL_IOStream*)SDL_GetPointerProperty(processProps, SDL_PROP_PROCESS_STDOUT_POINTER, NULL);
    *err = (SDL_IOStream*)SDL_GetPointerProperty(processProps, SDL_PROP_PROCESS_STDERR_POINTER, NULL);
  }

  return process;
}

bool readLines(SDL_IOStream* stream, std::string& pending, std::vector<std::string>& lines)
{
  char buffer[4096];
  bool any = false;

  if (stream == NULL) {
    return false;
  }

  for (;;) {
    const size_t count = SDL_ReadIO(stream, buffer, sizeof(buffer));
    if (count == 0) {
      break;  // nothing available at the moment, end of stream, or error
    }

    any = true;
    pending.append(buffer, count);
  }

  size_t lineStart = 0;
  for (;;) {
    const size_t lineEnd = pending.find('\n', lineStart);
    if (lineEnd == std::string::npos) {
      break;
    }

    std::string line = pending.substr(lineStart, lineEnd - lineStart);
    if (!line.empty() && line[line.size() - 1] == '\r') {
      line.erase(line.size() - 1);
    }
    if (!line.empty()) {
      lines.push_back(line);
    }

    lineStart = lineEnd + 1;
  }
  pending.erase(0, lineStart);

  return any;
}

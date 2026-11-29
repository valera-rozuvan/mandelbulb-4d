#include <stdio.h>
#include <stdlib.h>
#include <SDL3/SDL.h>
#include "app.hpp"
#include "settings.hpp"

int clampPort(int port)
{
  return port < 1 ? 1 : (port > 65535 ? 65535 : port);
}

int clampThreads(int threads)
{
  return threads < 0 ? 0 : (threads > 1024 ? 1024 : threads);
}

std::string settingsFilePath(void)
{
  std::string path;

  char* directory = SDL_GetPrefPath("mandelbulb-4d", "mb4d_gui");
  if (directory != NULL) {
    path = std::string(directory) + "settings.txt";
    SDL_free(directory);
  }

  return path;
}

void loadSettings(App& app)
{
  const std::string path = settingsFilePath();
  if (path.empty()) {
    return;
  }

  size_t size = 0;
  char* data = (char*)SDL_LoadFile(path.c_str(), &size);
  if (data == NULL) {
    return;  // first run: keep the defaults
  }

  const std::string text(data, size);
  SDL_free(data);

  size_t lineStart = 0;
  while (lineStart < text.size()) {
    size_t lineEnd = text.find('\n', lineStart);
    if (lineEnd == std::string::npos) {
      lineEnd = text.size();
    }

    std::string line = text.substr(lineStart, lineEnd - lineStart);
    lineStart = lineEnd + 1;

    if (!line.empty() && line[line.size() - 1] == '\r') {
      line.erase(line.size() - 1);
    }

    const size_t eq = line.find('=');
    if (eq == std::string::npos) {
      continue;
    }

    const std::string name = line.substr(0, eq);
    const std::string value = line.substr(eq + 1);

    // ("renderer", the key of the program's first version, named the old
    // stand-alone renderer and is ignored.)
    if (name == "client") {
      app.clientPath = value;
    } else if (name == "server") {
      app.serverPath = value;
    } else if (name == "server_port") {
      app.serverPort = clampPort(atoi(value.c_str()));
    } else if (name == "server_threads") {
      app.serverThreads = clampThreads(atoi(value.c_str()));
    } else if (name == "server_local_only") {
      app.serverLocalOnly = value == "1";
    } else if (name == "render_servers") {
      // The list follows, one "render_server" line each. It replaces the
      // default list, also when it is empty.
      app.servers.clear();
    } else if (name == "render_server") {
      // <0 or 1> <host>:<port>
      const size_t space = value.find(' ');
      const size_t colon = value.rfind(':');

      if (space != std::string::npos && colon != std::string::npos && colon > space) {
        ServerEntry entry;

        entry.enabled = value[0] == '1';
        entry.host = cleanHost(value.substr(space + 1, colon - space - 1));
        entry.port = clampPort(atoi(value.c_str() + colon + 1));
        app.servers.push_back(entry);
      }
    } else if (name == "out") {
      app.outFile = value;
    } else if (name == "omit_defaults") {
      app.omitDefaults = value == "1";
    } else if (name == "show_log") {
      app.showLog = value == "1";
    } else if (name.compare(0, 6, "param.") == 0) {
      const std::string key = name.substr(6);

      if (findParam(key.c_str(), NULL) >= 0) {
        app.params.set(key.c_str(), atof(value.c_str()));
      }
    }
  }
}

void saveSettings(const App& app)
{
  const std::string path = settingsFilePath();
  if (path.empty()) {
    return;
  }

  std::string text;

  char number[32];

  text += "client=" + app.clientPath + "\n";
  text += "out=" + app.outFile + "\n";
  text += std::string("omit_defaults=") + (app.omitDefaults ? "1" : "0") + "\n";
  text += std::string("show_log=") + (app.showLog ? "1" : "0") + "\n";

  for (int i = 0; i < paramCount(); i += 1) {
    const ParamDef& def = paramDef(i);
    const int components = def.type == PARAM_VEC3 ? 3 : 1;

    for (int c = 0; c < components; c += 1) {
      text += std::string("param.") + def.keys[c] + "=" + formatParamValue(def, app.params.at(i)[c]) + "\n";
    }
  }

  text += "server=" + app.serverPath + "\n";
  snprintf(number, sizeof(number), "%d", app.serverPort);
  text += std::string("server_port=") + number + "\n";
  snprintf(number, sizeof(number), "%d", app.serverThreads);
  text += std::string("server_threads=") + number + "\n";
  text += std::string("server_local_only=") + (app.serverLocalOnly ? "1" : "0") + "\n";

  snprintf(number, sizeof(number), "%d", (int)app.servers.size());
  text += std::string("render_servers=") + number + "\n";
  for (size_t i = 0; i < app.servers.size(); i += 1) {
    const ServerEntry& entry = app.servers[i];

    snprintf(number, sizeof(number), "%d", entry.port);
    text += std::string("render_server=") + (entry.enabled ? "1 " : "0 ") + cleanHost(entry.host) + ":" + number + "\n";
  }

  SDL_SaveFile(path.c_str(), text.data(), text.size());
}

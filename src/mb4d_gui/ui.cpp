#include <float.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "imgui.h"
#include "imgui_stdlib.h"
#include "app.hpp"
#include "settings.hpp"

static const ImVec4 COLOR_PROBLEM = ImVec4(1.00f, 0.62f, 0.35f, 1.0f);
static const ImVec4 COLOR_ERROR   = ImVec4(1.00f, 0.42f, 0.38f, 1.0f);
static const ImVec4 COLOR_OK      = ImVec4(0.55f, 0.85f, 0.55f, 1.0f);
static const ImVec4 COLOR_APP     = ImVec4(0.60f, 0.78f, 1.00f, 1.0f);
static const ImVec4 COLOR_DIM     = ImVec4(0.62f, 0.62f, 0.66f, 1.0f);

// The client writes a PNG only when the name ends in exactly ".png".
static bool endsWithPng(const std::string& path)
{
  return path.size() > 4 && path.compare(path.size() - 4, 4, ".png") == 0;
}

static std::string formatDuration(double seconds)
{
  char text[32];
  const int total = (int)(seconds + 0.5);

  if (total >= 3600) {
    snprintf(text, sizeof(text), "%d:%02d:%02d", total / 3600, (total / 60) % 60, total % 60);
  } else {
    snprintf(text, sizeof(text), "%d:%02d", total / 60, total % 60);
  }

  return text;
}

// -----------------------------------------------------------------------------
// Application logic
// -----------------------------------------------------------------------------

App::App(void)
{
  this->window = NULL;
  this->renderer = NULL;

  // The build puts the renderer's two programs next to this one, so that is
  // where they are looked for until the user says otherwise.
  const char* basePath = SDL_GetBasePath();
  const std::string folder = basePath != NULL ? basePath : "";

#if defined(_WIN32)
  this->clientPath = folder + "mb4d_client.exe";
  this->serverPath = folder + "mb4d_server.exe";
#else
  this->clientPath = folder + "mb4d_client";
  this->serverPath = folder + "mb4d_server";
#endif
  this->outFile = "render.png";
  this->omitDefaults = false;
  this->showLog = false;

  // A server on this machine, on the server's default port.
  ServerEntry local;
  local.enabled = true;
  local.host = "127.0.0.1";
  local.port = DEFAULT_SERVER_PORT;
  this->servers.push_back(local);

  this->serverPort = DEFAULT_SERVER_PORT;
  this->serverThreads = 0;
  this->serverLocalOnly = true;

  this->overlayDismissed = false;
  this->scrollLogToEnd = false;
  this->scrollServerLogToEnd = false;

  this->dialogMutex = SDL_CreateMutex();
  this->dialogTarget = BROWSE_NONE;
  this->dialogOpen = false;
  this->dialogDone = false;
}

App::~App(void)
{
  SDL_DestroyMutex(this->dialogMutex);
}

// The client's arguments for one kind of job.
static std::vector<std::string> clientArgs(const App& app, JobKind kind)
{
  // Only a render writes an image; the two listing modes do not need "out".
  // They do not need a server either (the client answers them itself), but
  // "help=1" shows the servers it was given, so they are passed all the same.
  std::vector<std::string> args = buildRendererArgs(
    app.params, kind == JOB_RENDER ? app.outFile : std::string(),
    formatServers(app.servers), app.omitDefaults
  );
  if (kind == JOB_POCKETS) {
    args.push_back("pockets=1");
  } else if (kind == JOB_HELP) {
    args.push_back("help=1");
  }

  return args;
}

void startJob(App& app, JobKind kind)
{
  if (app.job.isRunning()) {
    return;
  }

  app.overlayDismissed = false;
  app.loadFailure.clear();
  app.notice.clear();

  app.job.start(kind, app.clientPath, clientArgs(app, kind), app.outFile);

  saveSettings(app);
}

void startServer(App& app)
{
  if (app.server.isRunning()) {
    return;
  }

  app.server.start(app.serverPath, app.serverPort, app.serverThreads, app.serverLocalOnly);

  saveSettings(app);
}

bool updateApp(App& app)
{
  bool changed = false;

  // --- the local render server
  changed |= app.server.update();

  if (app.server.logChanged) {
    app.server.logChanged = false;
    app.scrollServerLogToEnd = true;
    changed = true;
  }

  // --- the client process
  const bool wasRunning = app.job.isRunning();

  changed |= app.job.update();

  if (wasRunning && !app.job.isRunning()) {
    changed = true;

    if (app.job.state == JOB_SUCCEEDED && app.job.kind == JOB_RENDER) {
      if (!app.image.load(app.job.outFile)) {
        app.loadFailure = app.image.error;
      }
    } else if (app.job.state == JOB_SUCCEEDED && app.job.kind == JOB_HELP) {
      app.showLog = true;  // the answer is the client's output
    }
  }

  if (app.job.logChanged) {
    app.job.logChanged = false;
    app.scrollLogToEnd = true;
    changed = true;
  }

  // --- a finished file dialog
  SDL_LockMutex(app.dialogMutex);
  if (app.dialogDone) {
    if (!app.dialogPath.empty()) {
      if (app.dialogTarget == BROWSE_CLIENT) {
        app.clientPath = app.dialogPath;
      } else if (app.dialogTarget == BROWSE_SERVER) {
        app.serverPath = app.dialogPath;
      } else if (app.dialogTarget == BROWSE_OUTPUT) {
        app.outFile = app.dialogPath;
        if (!endsWithPng(app.outFile)) {
          app.outFile += ".png";
        }
      }
    } else if (!app.dialogError.empty()) {
      // On Linux, SDL shows file dialogs through the "zenity" program.
      app.pathNotice = "No file dialog is available on this system. Type the path instead.";
    }

    app.dialogDone = false;
    app.dialogOpen = false;
    app.dialogTarget = BROWSE_NONE;
    app.dialogPath.clear();
    app.dialogError.clear();
    changed = true;
  }
  SDL_UnlockMutex(app.dialogMutex);

  return changed;
}

// Called by SDL when the user has closed a file dialog, possibly from another
// thread: only store the answer and wake the main loop up.
static void SDLCALL onFileDialogClosed(void* userdata, const char* const* fileList, int filter)
{
  App* app = (App*)userdata;
  (void)filter;

  SDL_LockMutex(app->dialogMutex);
  app->dialogPath.clear();
  app->dialogError.clear();
  if (fileList == NULL) {
    app->dialogError = SDL_GetError();
  } else if (fileList[0] != NULL) {
    app->dialogPath = fileList[0];
  }
  app->dialogDone = true;
  SDL_UnlockMutex(app->dialogMutex);

  SDL_Event wake;
  SDL_zero(wake);
  wake.type = SDL_EVENT_USER;
  SDL_PushEvent(&wake);
}

static void browse(App& app, BrowseTarget target)
{
  static const SDL_DialogFileFilter pngFilter[] = { { "PNG image", "png" } };

  if (app.dialogOpen) {
    return;
  }

  app.dialogOpen = true;
  app.dialogTarget = target;
  app.pathNotice.clear();

  if (target == BROWSE_OUTPUT) {
    SDL_ShowSaveFileDialog(onFileDialogClosed, &app, app.window, pngFilter, 1, NULL);
  } else {
    SDL_ShowOpenFileDialog(onFileDialogClosed, &app, app.window, NULL, 0, NULL, false);
  }
}

// -----------------------------------------------------------------------------
// Widgets of the left panel
// -----------------------------------------------------------------------------

static void paramTooltip(const ParamDef& def)
{
  if (!ImGui::IsItemHovered(ImGuiHoveredFlags_ForTooltip)) {
    return;
  }

  const int components = def.type == PARAM_VEC3 ? 3 : 1;
  std::string names;
  std::string defaults;

  for (int c = 0; c < components; c += 1) {
    if (c > 0) {
      names += " ";
      defaults += " ";
    }
    names += def.keys[c];
    defaults += formatParamValue(def, def.def[c]);
  }

  ImGui::BeginTooltip();
  ImGui::TextUnformatted(def.help);
  ImGui::Spacing();
  ImGui::TextDisabled("Argument: %s    Default: %s", names.c_str(), defaults.c_str());
  ImGui::TextDisabled("Double-click to type a value. Right-click to reset.");
  ImGui::EndTooltip();
}

static void drawParam(App& app, int index)
{
  const ParamDef& def = paramDef(index);
  double* value = app.params.at(index);

  const bool limited = def.min < def.max;
  const ImGuiSliderFlags flags = limited ? ImGuiSliderFlags_AlwaysClamp : ImGuiSliderFlags_None;
  const double* min = limited ? &def.min : NULL;
  const double* max = limited ? &def.max : NULL;

  ImGui::PushID(index);

  // The lamp position has no effect while the lamp rides on the camera.
  const bool disabled = strcmp(def.keys[0], "px") == 0 && app.params.get("headlamp") != 0.0;
  if (disabled) {
    ImGui::BeginDisabled();
  }

  switch (def.type) {
    case PARAM_BOOL: {
      bool checked = value[0] != 0.0;
      if (ImGui::Checkbox(def.label, &checked)) {
        value[0] = checked ? 1.0 : 0.0;
      }
      break;
    }

    case PARAM_INT: {
      int number = (int)llround(value[0]);
      if (ImGui::DragInt(def.label, &number, def.speed, (int)def.min, (int)def.max, "%d", flags)) {
        value[0] = (double)number;
      }
      break;
    }

    case PARAM_DOUBLE:
      ImGui::DragScalar(def.label, ImGuiDataType_Double, value, def.speed, min, max, "%.6g", flags);
      break;

    case PARAM_VEC3:
      ImGui::DragScalarN(def.label, ImGuiDataType_Double, value, 3, def.speed, min, max, "%.5g", flags);
      break;
  }

  if (disabled) {
    ImGui::EndDisabled();
  }

  paramTooltip(def);

  if (ImGui::BeginPopupContextItem("reset")) {
    if (ImGui::MenuItem("Reset to default", NULL, false, !app.params.isDefault(index))) {
      app.params.reset(index);
    }
    ImGui::EndPopup();
  }

  ImGui::PopID();
}

static void drawPathField(App& app, const char* label, const char* id, std::string& path, BrowseTarget target)
{
  const ImGuiStyle& style = ImGui::GetStyle();
  const float buttonWidth = ImGui::CalcTextSize("Browse...").x + style.FramePadding.x * 2.0f;

  ImGui::TextUnformatted(label);
  ImGui::PushID(id);
  ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x - buttonWidth - style.ItemSpacing.x);
  ImGui::InputText("##path", &path);
  ImGui::SameLine();
  ImGui::BeginDisabled(app.dialogOpen);
  if (ImGui::Button("Browse...")) {
    browse(app, target);
  }
  ImGui::EndDisabled();
  ImGui::PopID();
}

static void drawPathNotice(const App& app)
{
  if (app.pathNotice.empty()) {
    return;
  }

  ImGui::PushStyleColor(ImGuiCol_Text, COLOR_PROBLEM);
  ImGui::TextWrapped("%s", app.pathNotice.c_str());
  ImGui::PopStyleColor();
}

static void drawHint(const char* text)
{
  ImGui::PushStyleColor(ImGuiCol_Text, COLOR_DIM);
  ImGui::TextWrapped("%s", text);
  ImGui::PopStyleColor();
}

// Why "Render" cannot be pressed at the moment, or NULL.
static const char* renderObstacle(const App& app)
{
  if (app.clientPath.empty()) {
    return "No client executable is set (Servers tab).";
  }
  if (!endsWithPng(app.outFile)) {
    return "The name of the output image must end in .png (Picture tab).";
  }
  if (formatServers(app.servers).empty()) {
    return "No render server is switched on (Servers tab).";
  }

  return NULL;
}

// The buttons above the tabs.
static void drawActions(App& app)
{
  const bool running = app.job.isRunning();
  const char* obstacle = renderObstacle(app);

  const float fullWidth = ImGui::GetContentRegionAvail().x;
  const float renderWidth = fullWidth * 0.45f;

  if (running) {
    if (ImGui::Button("Cancel", ImVec2(renderWidth, ImGui::GetFrameHeight() * 1.4f))) {
      app.job.cancel();
    }
  } else {
    ImGui::BeginDisabled(obstacle != NULL);
    ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.16f, 0.50f, 0.28f, 1.0f));
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.20f, 0.62f, 0.34f, 1.0f));
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.14f, 0.44f, 0.24f, 1.0f));
    if (ImGui::Button("Render", ImVec2(renderWidth, ImGui::GetFrameHeight() * 1.4f))) {
      startJob(app, JOB_RENDER);
    }
    ImGui::PopStyleColor(3);
    ImGui::EndDisabled();
  }

  ImGui::SameLine();
  ImGui::BeginGroup();
  ImGui::BeginDisabled(running || app.clientPath.empty());
  if (ImGui::Button("Find pockets")) {
    startJob(app, JOB_POCKETS);
  }
  ImGui::SetItemTooltip(
    "Runs the client with pockets=1: instead of an image it lists empty\n"
    "spots near the globe where the camera can be placed. No server is needed."
  );
  ImGui::SameLine();
  if (ImGui::Button("Renderer help")) {
    startJob(app, JOB_HELP);
  }
  ImGui::SetItemTooltip(
    "Runs the client with help=1: it prints its parameter list with the\n"
    "values it would use. The answer appears in the log."
  );
  ImGui::EndDisabled();
  ImGui::EndGroup();

  if (!running && obstacle != NULL) {
    ImGui::PushStyleColor(ImGuiCol_Text, COLOR_PROBLEM);
    ImGui::TextWrapped("%s", obstacle);
    ImGui::PopStyleColor();
  }
}

// -----------------------------------------------------------------------------
// "Picture" tab: the image file, the parameters, the command line
// -----------------------------------------------------------------------------

static void drawPictureTab(App& app)
{
  drawPathField(app, "Output image", "output", app.outFile, BROWSE_OUTPUT);

  if (!endsWithPng(app.outFile)) {
    ImGui::PushStyleColor(ImGuiCol_Text, COLOR_PROBLEM);
    ImGui::TextWrapped("The name must end in .png, otherwise the client writes a file this program cannot show.");
    ImGui::PopStyleColor();
  }
  drawPathNotice(app);

  ImGui::Spacing();

  // ---- shortcuts for the whole set
  if (ImGui::Button("Preview quality")) {
    app.params.set("w", 360);
    app.params.set("h", 360);
    app.params.set("aa", 1);
    app.params.set("refl", 0);
    app.params.set("maxit", 24);
  }
  ImGui::SetItemTooltip(
    "Sets w=360 h=360 aa=1 refl=0 maxit=24: the renderer's own recipe for\n"
    "a fast preview. The defaults (1440 x 1440, 4 rays per pixel) take a long time."
  );
  ImGui::SameLine();
  if (ImGui::Button("Reset all")) {
    app.params.resetAll();
  }
  ImGui::SetItemTooltip("Sets every parameter back to the renderer's default.");

  ImGui::Spacing();

  // ---- the parameters, one collapsible section per group
  ImGui::PushItemWidth(ImGui::GetContentRegionAvail().x * 0.56f);

  const char* openGroup = NULL;
  bool groupVisible = false;

  for (int i = 0; i < paramCount(); i += 1) {
    const ParamDef& def = paramDef(i);

    if (openGroup == NULL || strcmp(openGroup, def.group) != 0) {
      openGroup = def.group;
      groupVisible = ImGui::CollapsingHeader(def.group, ImGuiTreeNodeFlags_DefaultOpen);
    }

    if (groupVisible) {
      drawParam(app, i);
    }
  }

  ImGui::PopItemWidth();

  // ---- the command line
  if (ImGui::CollapsingHeader("Command line", ImGuiTreeNodeFlags_DefaultOpen)) {
    const std::string commandLine = formatCommandLine(app.clientPath, clientArgs(app, JOB_RENDER));

    ImGui::Checkbox("Leave out default values", &app.omitDefaults);
    ImGui::SetItemTooltip(
      "Off: every parameter is passed to the client.\n"
      "On: only the ones that differ from the renderer's defaults."
    );

    if (ImGui::Button("Copy")) {
      SDL_SetClipboardText(commandLine.c_str());
      app.notice = "Command line copied.";
    }
    ImGui::SameLine();
    if (ImGui::Button("Paste")) {
      char* clipboard = SDL_GetClipboardText();
      const std::string text = clipboard != NULL ? clipboard : "";
      SDL_free(clipboard);

      const CommandLineResult result = applyCommandLine(text, app.params, app.outFile);

      if (result.applied == 0) {
        app.notice = "The clipboard does not hold a renderer command line (name=value ...).";
      } else {
        char count[64];
        snprintf(count, sizeof(count), "Applied %d values from the clipboard.", result.applied);
        app.notice = count;

        if (!result.unknown.empty()) {
          app.notice += " Not recognised:";
          for (size_t i = 0; i < result.unknown.size(); i += 1) {
            app.notice += " " + result.unknown[i];
          }
        }
      }
    }
    ImGui::SetItemTooltip(
      "Reads a renderer command line from the clipboard, for example a line\n"
      "from params.txt, and sets all parameters from it. Parameters that are\n"
      "not mentioned go back to their defaults. The list of render servers\n"
      "is not changed."
    );

    if (!app.notice.empty()) {
      ImGui::PushStyleColor(ImGuiCol_Text, COLOR_APP);
      ImGui::TextWrapped("%s", app.notice.c_str());
      ImGui::PopStyleColor();
    }

    ImGui::PushStyleColor(ImGuiCol_Text, COLOR_DIM);
    ImGui::TextWrapped("%s", commandLine.c_str());
    ImGui::PopStyleColor();
  }
}

// -----------------------------------------------------------------------------
// "Servers" tab: the client, the render servers it uses, the local server
// -----------------------------------------------------------------------------

// Lets through what a host name or an IPv4 address is made of.
static int filterHostCharacter(ImGuiInputTextCallbackData* data)
{
  const ImWchar ch = data->EventChar;
  const bool allowed =
    (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') || (ch >= '0' && ch <= '9') ||
    ch == '.' || ch == '-' || ch == '_';

  return allowed ? 0 : 1;
}

// Is a server on this machine with this port in the list, and switched on?
static bool listHasLocalServer(const App& app, int port)
{
  for (size_t i = 0; i < app.servers.size(); i += 1) {
    const ServerEntry& entry = app.servers[i];

    if (entry.enabled && entry.port == port && (entry.host == "127.0.0.1" || entry.host == "localhost")) {
      return true;
    }
  }

  return false;
}

static void drawServerList(App& app)
{
  drawHint(
    "The client hands the image to these servers, a few rows at a time, and "
    "puts together what they send back. At least one has to be running."
  );

  int removeIndex = -1;

  if (ImGui::BeginTable("servers", 4, ImGuiTableFlags_SizingFixedFit)) {
    ImGui::TableSetupColumn("On", ImGuiTableColumnFlags_WidthFixed);
    ImGui::TableSetupColumn("Address", ImGuiTableColumnFlags_WidthStretch);
    ImGui::TableSetupColumn("Port", ImGuiTableColumnFlags_WidthFixed, ImGui::GetFontSize() * 4.5f);
    ImGui::TableSetupColumn("", ImGuiTableColumnFlags_WidthFixed);
    ImGui::TableHeadersRow();

    for (size_t i = 0; i < app.servers.size(); i += 1) {
      ServerEntry& entry = app.servers[i];

      ImGui::PushID((int)i);
      ImGui::TableNextRow();

      ImGui::TableNextColumn();
      ImGui::Checkbox("##on", &entry.enabled);
      ImGui::SetItemTooltip("Use this server for the next render.");

      ImGui::TableNextColumn();
      ImGui::SetNextItemWidth(-FLT_MIN);
      ImGui::InputTextWithHint(
        "##host", "host name or IPv4 address", &entry.host,
        ImGuiInputTextFlags_CallbackCharFilter, filterHostCharacter
      );

      ImGui::TableNextColumn();
      ImGui::SetNextItemWidth(-FLT_MIN);
      if (ImGui::InputInt("##port", &entry.port, 0)) {
        entry.port = clampPort(entry.port);
      }

      ImGui::TableNextColumn();
      if (ImGui::Button("Remove")) {
        removeIndex = (int)i;
      }

      ImGui::PopID();
    }

    ImGui::EndTable();
  }

  if (removeIndex >= 0) {
    app.servers.erase(app.servers.begin() + removeIndex);
  }

  if (ImGui::Button("Add server")) {
    ServerEntry entry;
    entry.enabled = true;
    entry.port = DEFAULT_SERVER_PORT;
    app.servers.push_back(entry);
  }
  ImGui::SetItemTooltip(
    "Another machine that runs the render server, by name or IPv4 address.\n"
    "All servers have to be built from the same source as the client:\n"
    "the client does not use one whose fingerprint differs from its own."
  );
}

static void drawLocalServer(App& app)
{
  const ServerProcess& server = app.server;
  const bool running = server.isRunning();

  drawHint(
    "A render server on this machine, started and stopped from here. "
    "It is stopped when this window is closed."
  );

  drawPathField(app, "Server executable", "server", app.serverPath, BROWSE_SERVER);

  // These are read when the server starts.
  ImGui::BeginDisabled(running);
  ImGui::SetNextItemWidth(ImGui::GetFontSize() * 5.0f);
  if (ImGui::InputInt("Port", &app.serverPort, 0)) {
    app.serverPort = clampPort(app.serverPort);
  }
  ImGui::SetItemTooltip("The port the server listens on. The renderer's default is 9527.");
  ImGui::SameLine(0.0f, ImGui::GetFontSize() * 1.5f);
  ImGui::SetNextItemWidth(ImGui::GetFontSize() * 5.0f);
  if (ImGui::InputInt("Threads", &app.serverThreads, 0)) {
    app.serverThreads = clampThreads(app.serverThreads);
  }
  ImGui::SetItemTooltip("Threads the server renders with. 0 = all processors.");
  ImGui::Checkbox("Only accept clients on this machine", &app.serverLocalOnly);
  ImGui::SetItemTooltip(
    "On: the server is started with bind=127.0.0.1.\n"
    "Off: clients on other machines can use it too. A server has no password\n"
    "and no encryption: switch this off only on a network you trust."
  );
  ImGui::EndDisabled();

  ImGui::Spacing();

  if (running) {
    if (ImGui::Button("Stop server")) {
      app.server.stop();
    }
  } else {
    ImGui::BeginDisabled(app.serverPath.empty());
    if (ImGui::Button("Start server")) {
      startServer(app);
    }
    ImGui::EndDisabled();
  }

  ImGui::SameLine();
  ImGui::AlignTextToFramePadding();
  if (server.state == SERVER_LISTENING) {
    ImGui::TextColored(COLOR_OK, "listening on port %d, %d thread%s", server.port, server.threads, server.threads == 1 ? "" : "s");
    ImGui::PushStyleColor(ImGuiCol_Text, COLOR_DIM);
    ImGui::TextWrapped("fingerprint %s, %ld bands of rows rendered", server.fingerprint.c_str(), server.bands);
    ImGui::PopStyleColor();
  } else if (server.state == SERVER_STARTING) {
    ImGui::TextUnformatted("starting...");
  } else if (server.state == SERVER_FAILED) {
    ImGui::TextColored(COLOR_ERROR, "not running");
    ImGui::PushStyleColor(ImGuiCol_Text, COLOR_ERROR);
    ImGui::TextWrapped("%s", server.failure.c_str());
    ImGui::PopStyleColor();
  } else {
    ImGui::TextDisabled("not running");
  }

  if (server.state == SERVER_LISTENING && !listHasLocalServer(app, server.port)) {
    char label[64];
    snprintf(label, sizeof(label), "Add 127.0.0.1:%d", server.port);

    ImGui::PushStyleColor(ImGuiCol_Text, COLOR_PROBLEM);
    ImGui::TextWrapped("This server is not in the list of render servers, so a render will not use it.");
    ImGui::PopStyleColor();
    if (ImGui::Button(label)) {
      ServerEntry entry;
      entry.enabled = true;
      entry.host = "127.0.0.1";
      entry.port = server.port;
      app.servers.push_back(entry);
    }
  }

  ImGui::Spacing();

  // ---- what the server printed
  if (ImGui::SmallButton("Clear")) {
    app.server.clearLog();
  }
  ImGui::SameLine();
  ImGui::TextDisabled("What the server printed.");

  ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.05f, 0.05f, 0.06f, 1.0f));
  ImGui::BeginChild(
    "server-log", ImVec2(0.0f, ImGui::GetTextLineHeightWithSpacing() * 9.0f),
    ImGuiChildFlags_Borders, ImGuiWindowFlags_HorizontalScrollbar
  );
  ImGui::PopStyleColor();

  ImGuiListClipper clipper;
  clipper.Begin((int)server.log.size());
  while (clipper.Step()) {
    for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; i += 1) {
      const LogLine& line = server.log[(size_t)i];

      ImVec4 color = ImGui::GetStyleColorVec4(ImGuiCol_Text);
      if (line.problem) {
        color = COLOR_PROBLEM;
      } else if (line.source == LOG_APP) {
        color = COLOR_APP;
      }

      ImGui::PushStyleColor(ImGuiCol_Text, color);
      ImGui::TextUnformatted(line.text.c_str());
      ImGui::PopStyleColor();
    }
  }
  clipper.End();

  if (app.scrollServerLogToEnd) {
    ImGui::SetScrollHereY(1.0f);
    app.scrollServerLogToEnd = false;
  }

  ImGui::EndChild();
}

static void drawServersTab(App& app)
{
  drawHint("The renderer's client: the program \"Render\" starts.");
  drawPathField(app, "Client executable", "client", app.clientPath, BROWSE_CLIENT);
  drawPathNotice(app);

  ImGui::Spacing();

  if (ImGui::CollapsingHeader("Render servers", ImGuiTreeNodeFlags_DefaultOpen)) {
    drawServerList(app);
    ImGui::Spacing();
  }

  if (ImGui::CollapsingHeader("Local server", ImGuiTreeNodeFlags_DefaultOpen)) {
    drawLocalServer(app);
  }
}

// -----------------------------------------------------------------------------
// Left panel
// -----------------------------------------------------------------------------

static void drawParameterPanel(App& app)
{
  drawActions(app);

  ImGui::Spacing();

  // Each tab scrolls by itself; the buttons above stay where they are.
  if (ImGui::BeginTabBar("tabs")) {
    // (The space at the end of a tab keeps its last line of text clear of
    // the lower edge, which would otherwise cut the tails of g, p and y.)
    if (ImGui::BeginTabItem("Picture")) {
      ImGui::BeginChild("picture");
      drawPictureTab(app);
      ImGui::Spacing();
      ImGui::EndChild();
      ImGui::EndTabItem();
    }
    if (ImGui::BeginTabItem("Servers")) {
      ImGui::BeginChild("servers");
      drawServersTab(app);
      ImGui::Spacing();
      ImGui::EndChild();
      ImGui::EndTabItem();
    }
    ImGui::EndTabBar();
  }
}

// -----------------------------------------------------------------------------
// Image view and overlay
// -----------------------------------------------------------------------------

enum OverlayKind {
  OVERLAY_NONE,
  OVERLAY_RUNNING,
  OVERLAY_FAILED,
  OVERLAY_MESSAGES,  // finished, but the renderer had something to say
  OVERLAY_POCKETS
};

static OverlayKind currentOverlay(const App& app)
{
  if (app.job.isRunning()) {
    return OVERLAY_RUNNING;
  }
  if (app.overlayDismissed) {
    return OVERLAY_NONE;
  }
  if (app.job.state == JOB_FAILED || !app.loadFailure.empty()) {
    return OVERLAY_FAILED;
  }
  if (app.job.state == JOB_SUCCEEDED && app.job.kind == JOB_POCKETS) {
    return OVERLAY_POCKETS;
  }
  if (app.job.state == JOB_SUCCEEDED && !app.job.problems.empty()) {
    return OVERLAY_MESSAGES;
  }

  return OVERLAY_NONE;
}

// The renderer's warnings and errors, newest at the bottom.
static void drawProblemList(const App& app, const ImVec4& color)
{
  const std::vector<std::string>& problems = app.job.problems;
  if (problems.empty()) {
    return;
  }

  // As high as the text needs, wrapped lines included, up to seven lines;
  // beyond that the list scrolls.
  const float maxHeight = ImGui::GetTextLineHeightWithSpacing() * 7.0f + ImGui::GetStyle().WindowPadding.y * 2.0f;

  ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.0f, 0.0f, 0.0f, 0.35f));
  ImGui::SetNextWindowSizeConstraints(ImVec2(0.0f, 0.0f), ImVec2(FLT_MAX, maxHeight));
  ImGui::BeginChild("problems", ImVec2(0.0f, 0.0f), ImGuiChildFlags_Borders | ImGuiChildFlags_AutoResizeY);
  ImGui::PushStyleColor(ImGuiCol_Text, color);
  for (size_t i = 0; i < problems.size(); i += 1) {
    ImGui::TextWrapped("%s", problems[i].c_str());
  }
  ImGui::PopStyleColor();
  if (ImGui::GetScrollY() >= ImGui::GetScrollMaxY() - 1.0f || ImGui::IsWindowAppearing()) {
    ImGui::SetScrollHereY(1.0f);
  }
  ImGui::EndChild();
  ImGui::PopStyleColor();
}

static void drawOverlayContents(App& app, OverlayKind kind)
{
  const RenderJob& job = app.job;

  if (kind == OVERLAY_RUNNING) {
    const char* title =
      job.kind == JOB_RENDER ? "Rendering..." :
      job.kind == JOB_POCKETS ? "Looking for pockets..." : "Asking the renderer...";

    ImGui::TextUnformatted(title);
    ImGui::Spacing();

    const float done = job.fraction();
    char label[64];

    if (done >= 0.0f) {
      snprintf(label, sizeof(label), "rows %d / %d  (%d%%)", job.rowsDone, job.rowsTotal, (int)(done * 100.0f + 0.5f));
      ImGui::ProgressBar(done, ImVec2(-FLT_MIN, 0.0f), label);
    } else {
      // No progress report yet: an animated bar shows that the process is alive.
      ImGui::ProgressBar(-1.0f * (float)ImGui::GetTime(), ImVec2(-FLT_MIN, 0.0f), "working");
    }

    std::string timing = "Elapsed " + formatDuration(job.elapsedSeconds());
    const double remaining = job.remainingSeconds();
    if (remaining >= 0.0) {
      timing += "   about " + formatDuration(remaining) + " left";
    }
    ImGui::TextUnformatted(timing.c_str());

    if (!job.info.empty()) {
      ImGui::Spacing();
      ImGui::PushStyleColor(ImGuiCol_Text, COLOR_DIM);
      for (size_t i = 0; i < job.info.size(); i += 1) {
        ImGui::TextWrapped("%s", job.info[i].c_str());
      }
      ImGui::PopStyleColor();
    }

    if (!job.problems.empty()) {
      ImGui::Spacing();
      ImGui::TextColored(COLOR_PROBLEM, "Messages from the renderer:");
      drawProblemList(app, COLOR_PROBLEM);
    }

    // The client does not give up when no server can be reached: it waits.
    if (job.waitingForServer) {
      ImGui::Spacing();
      ImGui::PushStyleColor(ImGuiCol_Text, COLOR_PROBLEM);
      ImGui::TextWrapped(
        "No render server answers. The client waits and tries again every "
        "10 seconds; the render goes on as soon as one is there."
      );
      ImGui::PopStyleColor();

      if (app.server.state == SERVER_LISTENING) {
        ImGui::PushStyleColor(ImGuiCol_Text, COLOR_DIM);
        ImGui::TextWrapped(
          "The local server listens on port %d. The client finds it at its next "
          "attempt if 127.0.0.1 with that port is in the list of the Servers tab.",
          app.server.port
        );
        ImGui::PopStyleColor();
      }
    }

    ImGui::Spacing();
    if (ImGui::Button("Cancel")) {
      app.job.cancel();
    }
    if (job.waitingForServer && !app.server.isRunning()) {
      ImGui::SameLine();
      ImGui::BeginDisabled(app.serverPath.empty());
      if (ImGui::Button("Start local server")) {
        startServer(app);
      }
      ImGui::EndDisabled();
      ImGui::SetItemTooltip("Starts the server of the Servers tab, with the settings made there.");
    }

    return;
  }

  if (kind == OVERLAY_FAILED) {
    const bool jobFailed = job.state == JOB_FAILED;

    ImGui::TextColored(COLOR_ERROR, "%s", jobFailed ? "The renderer failed" : "The image could not be shown");
    ImGui::Spacing();
    ImGui::TextWrapped("%s", jobFailed ? job.failure.c_str() : app.loadFailure.c_str());

    if (!job.problems.empty()) {
      ImGui::Spacing();
      ImGui::TextUnformatted("Messages from the renderer:");
      drawProblemList(app, COLOR_ERROR);
    }
  } else if (kind == OVERLAY_MESSAGES) {
    ImGui::TextColored(COLOR_PROBLEM, "Finished, with messages from the renderer");
    ImGui::Spacing();
    drawProblemList(app, COLOR_PROBLEM);
  } else if (kind == OVERLAY_POCKETS) {
    ImGui::TextColored(COLOR_OK, "Free camera positions");
    ImGui::Spacing();

    if (job.pockets.empty()) {
      ImGui::TextWrapped("The renderer did not list any position. Its output is in the log.");
    } else {
      ImGui::TextWrapped(
        "Most free space first. \"Use\" copies a position to the camera; "
        "then choose a point to look at and render a preview."
      );

      const float tableHeight = ImGui::GetTextLineHeightWithSpacing() * 11.0f;
      const ImGuiTableFlags tableFlags =
        ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersOuter | ImGuiTableFlags_ScrollY | ImGuiTableFlags_SizingStretchProp;

      if (ImGui::BeginTable("pockets", 6, tableFlags, ImVec2(0.0f, tableHeight))) {
        ImGui::TableSetupScrollFreeze(0, 1);
        ImGui::TableSetupColumn("cx");
        ImGui::TableSetupColumn("cy");
        ImGui::TableSetupColumn("cz");
        ImGui::TableSetupColumn("free space");
        ImGui::TableSetupColumn("from centre");
        ImGui::TableSetupColumn("");
        ImGui::TableHeadersRow();

        for (size_t i = 0; i < job.pockets.size(); i += 1) {
          const Pocket& pocket = job.pockets[i];

          ImGui::TableNextRow();
          ImGui::TableNextColumn(); ImGui::Text("%.3f", pocket.x);
          ImGui::TableNextColumn(); ImGui::Text("%.3f", pocket.y);
          ImGui::TableNextColumn(); ImGui::Text("%.3f", pocket.z);
          ImGui::TableNextColumn();
          if (pocket.de < 1000.0) {
            ImGui::Text("%.4f", pocket.de);
          } else {
            // At some points the estimate has no meaning and the client prints
            // a number with dozens of digits.
            ImGui::Text("%.1e", pocket.de);
          }
          ImGui::TableNextColumn(); ImGui::Text("%.3f", pocket.r);
          ImGui::TableNextColumn();
          ImGui::PushID((int)i);
          if (ImGui::SmallButton("Use")) {
            app.params.set("cx", pocket.x);
            app.params.set("cy", pocket.y);
            app.params.set("cz", pocket.z);
          }
          ImGui::PopID();
        }

        ImGui::EndTable();
      }
    }

    if (!job.problems.empty()) {
      ImGui::Spacing();
      ImGui::TextColored(COLOR_PROBLEM, "Messages from the renderer:");
      drawProblemList(app, COLOR_PROBLEM);
    }
  }

  ImGui::Spacing();
  if (ImGui::Button("Close")) {
    app.overlayDismissed = true;
  }
  ImGui::SameLine();
  if (ImGui::Button("Show log")) {
    app.showLog = true;
    app.scrollLogToEnd = true;
  }
}

static void drawImageArea(App& app, const ImVec2& size)
{
  static float overlayHeight = 0.0f;

  ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.07f, 0.07f, 0.08f, 1.0f));
  ImGui::BeginChild("image", size, ImGuiChildFlags_None, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
  ImGui::PopStyleColor();

  const ImVec2 origin = ImGui::GetCursorScreenPos();
  const ImVec2 area = ImGui::GetContentRegionAvail();
  ImDrawList* drawList = ImGui::GetWindowDrawList();

  const OverlayKind overlay = currentOverlay(app);

  // ---- the image, as large as fits, keeping its proportions
  if (app.image.texture != NULL && area.x > 1.0f && area.y > 1.0f) {
    const float scaleX = area.x / (float)app.image.width;
    const float scaleY = area.y / (float)app.image.height;
    const float scale = scaleX < scaleY ? scaleX : scaleY;

    const ImVec2 shown((float)app.image.width * scale, (float)app.image.height * scale);
    const ImVec2 topLeft(origin.x + (area.x - shown.x) * 0.5f, origin.y + (area.y - shown.y) * 0.5f);

    drawList->AddImage(
      (ImTextureID)(intptr_t)app.image.texture,
      topLeft, ImVec2(topLeft.x + shown.x, topLeft.y + shown.y)
    );
  } else if (overlay == OVERLAY_NONE) {
    const char* hint = "No image yet. Press Render.";
    const ImVec2 hintSize = ImGui::CalcTextSize(hint);

    ImGui::SetCursorScreenPos(ImVec2(origin.x + (area.x - hintSize.x) * 0.5f, origin.y + (area.y - hintSize.y) * 0.5f));
    ImGui::TextDisabled("%s", hint);
  }

  // ---- the overlay: progress while the renderer runs, its errors afterwards
  if (overlay != OVERLAY_NONE) {
    // While the renderer runs, and after it failed, the image behind the
    // overlay is an older one: dim it.
    if (overlay == OVERLAY_RUNNING || overlay == OVERLAY_FAILED) {
      drawList->AddRectFilled(origin, ImVec2(origin.x + area.x, origin.y + area.y), IM_COL32(0, 0, 0, 150));
    }

    float width = ImGui::GetFontSize() * (overlay == OVERLAY_POCKETS ? 38.0f : 34.0f);
    if (width > area.x - ImGui::GetFontSize() * 2.0f) {
      width = area.x - ImGui::GetFontSize() * 2.0f;
    }
    if (width < ImGui::GetFontSize() * 10.0f) {
      width = ImGui::GetFontSize() * 10.0f;
    }

    float top = origin.y + (area.y - overlayHeight) * 0.5f;
    if (top < origin.y + ImGui::GetFontSize()) {
      top = origin.y + ImGui::GetFontSize();
    }

    ImGui::SetCursorScreenPos(ImVec2(origin.x + (area.x - width) * 0.5f, top));
    ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.13f, 0.13f, 0.15f, 0.97f));
    ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 6.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(ImGui::GetFontSize(), ImGui::GetFontSize() * 0.8f));
    ImGui::BeginChild(
      "overlay", ImVec2(width, 0.0f),
      ImGuiChildFlags_Borders | ImGuiChildFlags_AutoResizeY | ImGuiChildFlags_AlwaysUseWindowPadding
    );
    drawOverlayContents(app, overlay);
    overlayHeight = ImGui::GetWindowSize().y;
    ImGui::EndChild();
    ImGui::PopStyleVar(2);
    ImGui::PopStyleColor();
  }

  ImGui::EndChild();
}

static void drawLog(App& app, float height)
{
  if (ImGui::SmallButton("Clear")) {
    app.job.clearLog();
  }
  ImGui::SameLine();
  if (ImGui::SmallButton("Copy all")) {
    std::string all;
    for (size_t i = 0; i < app.job.log.size(); i += 1) {
      all += app.job.log[i].text + "\n";
    }
    SDL_SetClipboardText(all.c_str());
  }
  ImGui::SameLine();
  ImGui::TextDisabled("Everything the client printed.");

  const float listHeight = height - ImGui::GetFrameHeightWithSpacing();

  ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.05f, 0.05f, 0.06f, 1.0f));
  ImGui::BeginChild("log", ImVec2(0.0f, listHeight > 1.0f ? listHeight : 1.0f), ImGuiChildFlags_Borders, ImGuiWindowFlags_HorizontalScrollbar);
  ImGui::PopStyleColor();

  ImGuiListClipper clipper;
  clipper.Begin((int)app.job.log.size());
  while (clipper.Step()) {
    for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; i += 1) {
      const LogLine& line = app.job.log[(size_t)i];

      ImVec4 color = ImGui::GetStyleColorVec4(ImGuiCol_Text);
      if (line.problem) {
        color = COLOR_PROBLEM;
      } else if (line.source == LOG_APP) {
        color = COLOR_APP;
      } else if (line.source == LOG_STDERR) {
        color = COLOR_DIM;
      }

      ImGui::PushStyleColor(ImGuiCol_Text, color);
      ImGui::TextUnformatted(line.text.c_str());
      ImGui::PopStyleColor();
    }
  }
  clipper.End();

  if (app.scrollLogToEnd) {
    ImGui::SetScrollHereY(1.0f);
    app.scrollLogToEnd = false;
  }

  ImGui::EndChild();
}

static void drawViewPanel(App& app)
{
  const ImVec2 avail = ImGui::GetContentRegionAvail();
  const float statusHeight = ImGui::GetFrameHeightWithSpacing();

  float logHeight = 0.0f;
  if (app.showLog) {
    logHeight = ImGui::GetTextLineHeightWithSpacing() * 11.0f;
    if (logHeight > avail.y * 0.5f) {
      logHeight = avail.y * 0.5f;
    }
  }

  float imageHeight = avail.y - statusHeight - logHeight;
  if (app.showLog) {
    imageHeight -= ImGui::GetStyle().ItemSpacing.y;
  }
  if (imageHeight < 1.0f) {
    imageHeight = 1.0f;
  }

  drawImageArea(app, ImVec2(avail.x, imageHeight));

  // ---- status line: what is shown on the left, two controls on the right
  const ImGuiStyle& style = ImGui::GetStyle();
  const float reloadWidth = ImGui::CalcTextSize("Reload image").x + style.FramePadding.x * 2.0f;
  const float logWidth = ImGui::CalcTextSize("Log").x + ImGui::GetFrameHeight() + style.ItemInnerSpacing.x;
  const float controlsWidth = reloadWidth + logWidth + style.ItemSpacing.x;

  float textWidth = avail.x - controlsWidth - style.ItemSpacing.x;
  if (textWidth < 1.0f) {
    textWidth = 1.0f;
  }

  // A child window clips a long file name instead of letting it run into
  // the controls.
  ImGui::BeginChild("status", ImVec2(textWidth, ImGui::GetFrameHeight()), ImGuiChildFlags_None, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
  ImGui::AlignTextToFramePadding();
  if (app.image.texture != NULL) {
    ImGui::Text("%s    %d x %d", app.image.path.c_str(), app.image.width, app.image.height);
  } else {
    ImGui::TextDisabled("No image loaded");
  }

  if (app.job.state == JOB_SUCCEEDED && app.job.kind == JOB_RENDER) {
    ImGui::SameLine();
    ImGui::TextDisabled("   rendered in %s", formatDuration(app.job.elapsedSeconds()).c_str());
  } else if (app.job.state == JOB_CANCELLED) {
    ImGui::SameLine();
    ImGui::TextDisabled("   last run was cancelled");
  }
  ImGui::EndChild();

  ImGui::SameLine(avail.x - controlsWidth);
  if (ImGui::Button("Reload image")) {
    app.loadFailure.clear();
    if (!app.image.load(app.outFile)) {
      app.loadFailure = app.image.error;
      app.overlayDismissed = false;
    }
  }
  ImGui::SetItemTooltip("Reads the output image from disk again.");
  ImGui::SameLine();
  ImGui::Checkbox("Log", &app.showLog);

  if (app.showLog) {
    drawLog(app, logHeight);
  }
}

// -----------------------------------------------------------------------------
// Frame
// -----------------------------------------------------------------------------

void drawUi(App& app)
{
  const ImGuiViewport* viewport = ImGui::GetMainViewport();
  const ImGuiWindowFlags panelFlags =
    ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize |
    ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBringToFrontOnFocus;

  float panelWidth = ImGui::GetFontSize() * 31.0f;
  if (panelWidth > viewport->WorkSize.x * 0.5f) {
    panelWidth = viewport->WorkSize.x * 0.5f;
  }

  ImGui::SetNextWindowPos(viewport->WorkPos);
  ImGui::SetNextWindowSize(ImVec2(panelWidth, viewport->WorkSize.y));
  ImGui::Begin("Parameters", NULL, panelFlags | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
  drawParameterPanel(app);
  ImGui::End();

  ImGui::SetNextWindowPos(ImVec2(viewport->WorkPos.x + panelWidth, viewport->WorkPos.y));
  ImGui::SetNextWindowSize(ImVec2(viewport->WorkSize.x - panelWidth, viewport->WorkSize.y));
  ImGui::Begin("View", NULL, panelFlags | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
  drawViewPanel(app);
  ImGui::End();
}

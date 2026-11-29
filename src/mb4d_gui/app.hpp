#ifndef APP_HPP
#define APP_HPP

#include <string>
#include <vector>
#include <SDL3/SDL.h>
#include "image_view.hpp"
#include "params.hpp"
#include "render_job.hpp"
#include "server_process.hpp"

// Which text field a file dialog was opened for.
enum BrowseTarget {
  BROWSE_NONE,
  BROWSE_CLIENT,
  BROWSE_SERVER,
  BROWSE_OUTPUT
};

// Everything the user interface works with.
struct App {
  SDL_Window* window;
  SDL_Renderer* renderer;

  // Settings (saved between runs, see settings.hpp).
  std::string clientPath;    // the renderer's client: the program "Render" starts
  std::string outFile;       // image the client writes and the view shows
  ParamValues params;        // the renderer's name=value arguments
  bool omitDefaults;         // leave defaults out of the command line
  bool showLog;

  std::vector<ServerEntry> servers;  // render servers the client is told to use

  // The render server that can be started from this program.
  std::string serverPath;    // its executable
  int serverPort;
  int serverThreads;         // 0 = all processors
  bool serverLocalOnly;      // accept only clients on this machine

  RenderJob job;
  ServerProcess server;
  ImageView image;

  bool overlayDismissed;     // the user closed the result / error overlay
  std::string loadFailure;   // the rendered image could not be shown
  std::string notice;        // feedback line of the command line section
  std::string pathNotice;    // feedback line under the path fields
  bool scrollLogToEnd;
  bool scrollServerLogToEnd;

  // File dialogs report back through a callback that may run on another
  // thread; the result waits here until the main loop picks it up.
  SDL_Mutex* dialogMutex;
  BrowseTarget dialogTarget;
  bool dialogOpen;
  bool dialogDone;
  std::string dialogPath;
  std::string dialogError;

  App(void);
  ~App(void);
};

// Starts the client with the current settings.
void startJob(App& app, JobKind kind);

// Starts the local render server with the current settings.
void startServer(App& app);

// Per-frame work that is not drawing: follows the running job and the local
// server, loads the image when a render has finished, applies file dialog
// results. Returns true when the window needs to be redrawn.
bool updateApp(App& app);

// Draws the whole user interface for one frame.
void drawUi(App& app);

#endif // APP_HPP

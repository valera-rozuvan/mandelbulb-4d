// mandelbulb-4d: user interface for the fractal renderer of experiment/n1k12.
//
// This program does not render anything itself. The renderer is two programs:
// a client, which takes the parameters and writes the image, and render
// servers, which do the work for it, on this machine or on others. This
// program collects the parameters, starts the client as a separate process,
// shows its progress and its error messages, and displays the PNG file it
// writes. It can also start a render server on this machine.
//
//   main.cpp            window, main loop
//   ui.cpp              panels, tabs, overlay, log
//   params.cpp          the renderer's parameters and the client's command line
//   render_job.cpp      running the client process
//   server_process.cpp  running a local render server
//   process_io.cpp      what the two have in common
//   image_view.cpp      loading the PNG
//   settings.cpp        remembering the settings between runs

#include <stdio.h>
#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>
#include "imgui.h"
#include "imgui_impl_sdl3.h"
#include "imgui_impl_sdlrenderer3.h"
#include "app.hpp"
#include "settings.hpp"

// After the last input event the window keeps redrawing for this long, so
// that tooltips and other timed elements can appear. Then the program sleeps
// until something happens, leaving the processor to the renderer.
static const Uint64 ACTIVE_MILLISECONDS = 1000;

// Same idea after the program itself changed what is on screen (new output
// from the renderer, a finished render): a few frames let the layout settle.
static const Uint64 SETTLE_MILLISECONDS = 250;

// Size of the window at start-up, for a display at 100% scaling.
static const int START_WIDTH = 1360;
static const int START_HEIGHT = 860;
static const int MIN_WIDTH = 760;
static const int MIN_HEIGHT = 480;

// Room kept for what the desktop draws around the window: the title bar
// above it and a border on the other sides. Their real sizes are only known
// once the window is on screen, so these are estimates for the first size;
// fitFrame() corrects it afterwards.
static const int TITLE_BAR_ALLOWANCE = 36;
static const int BORDER_ALLOWANCE = 4;

// How long to wait for the desktop to say how large the frame around the
// window is. A desktop that draws no frame never does.
static const Uint64 FRAME_WAIT_MILLISECONDS = 2000;

// Where the window goes and how large it is at start-up.
struct StartGeometry {
  int x;
  int y;
  int width;
  int height;
};

// The window must fit into the part of the screen that panels, docks and
// task bars leave free, title bar included, and is centred in that part.
// A smaller screen gets a smaller window.
//
// On Wayland a program is told neither the free area nor where its window
// is placed: there the size is only limited to the screen here, and SDL
// limits it further to what the compositor recommends.
static StartGeometry startGeometry(float scale)
{
  StartGeometry geometry;

  geometry.x = (int)SDL_WINDOWPOS_CENTERED;
  geometry.y = (int)SDL_WINDOWPOS_CENTERED;
  geometry.width = (int)(START_WIDTH * scale);
  geometry.height = (int)(START_HEIGHT * scale);

  SDL_Rect usable;
  if (!SDL_GetDisplayUsableBounds(SDL_GetPrimaryDisplay(), &usable) || usable.w <= 0 || usable.h <= 0) {
    return geometry;
  }

  const int titleBar = (int)(TITLE_BAR_ALLOWANCE * scale);
  const int border = (int)(BORDER_ALLOWANCE * scale);

  // Largest contents that still leave room for the frame around them.
  const int maxWidth = usable.w - 2 * border;
  const int maxHeight = usable.h - titleBar - border;

  if (geometry.width > maxWidth) {
    geometry.width = maxWidth;
  }
  if (geometry.height > maxHeight) {
    geometry.height = maxHeight;
  }
  if (geometry.width < 1) {
    geometry.width = 1;
  }
  if (geometry.height < 1) {
    geometry.height = 1;
  }

  // The position is the one of the window's contents; the title bar sits
  // above it.
  geometry.x = usable.x + (usable.w - geometry.width) / 2;
  geometry.y = usable.y + titleBar + (maxHeight - geometry.height) / 2;

  return geometry;
}

// Second step, when the window is on screen and the size of its frame is
// known: if the frame reaches outside the free part of the screen, the window
// is moved and, where that is not enough, made smaller. It is never enlarged.
//
// Returns false as long as the frame is not known yet, true when there is
// nothing more to do.
static bool fitFrame(SDL_Window* window)
{
  int top = 0;
  int left = 0;
  int bottom = 0;
  int right = 0;

  if (!SDL_GetWindowBordersSize(window, &top, &left, &bottom, &right)) {
    return true;  // this system does not tell (Wayland)
  }
  if (top == 0 && left == 0 && bottom == 0 && right == 0) {
    return false;  // not framed yet
  }

  SDL_Rect usable;
  if (!SDL_GetDisplayUsableBounds(SDL_GetDisplayForWindow(window), &usable) || usable.w <= 0 || usable.h <= 0) {
    return true;
  }

  int x = 0;
  int y = 0;
  int width = 0;
  int height = 0;
  SDL_GetWindowPosition(window, &x, &y);
  SDL_GetWindowSize(window, &width, &height);

  int newWidth = width;
  int newHeight = height;
  if (newWidth > usable.w - left - right) {
    newWidth = usable.w - left - right;
  }
  if (newHeight > usable.h - top - bottom) {
    newHeight = usable.h - top - bottom;
  }
  if (newWidth < 1 || newHeight < 1) {
    return true;  // a screen smaller than the frame: leave the window alone
  }

  int newX = x;
  int newY = y;
  if (newX + newWidth + right > usable.x + usable.w) {
    newX = usable.x + usable.w - right - newWidth;
  }
  if (newX - left < usable.x) {
    newX = usable.x + left;
  }
  if (newY + newHeight + bottom > usable.y + usable.h) {
    newY = usable.y + usable.h - bottom - newHeight;
  }
  if (newY - top < usable.y) {
    newY = usable.y + top;
  }

  if (newWidth != width || newHeight != height) {
    SDL_SetWindowSize(window, newWidth, newHeight);
  }
  if (newX != x || newY != y) {
    SDL_SetWindowPosition(window, newX, newY);
  }

  return true;
}

static int fatal(const char* what)
{
  char message[512];

  snprintf(message, sizeof(message), "%s: %s", what, SDL_GetError());
  fprintf(stderr, "ERROR: %s\n", message);
  SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "mandelbulb-4d", message, NULL);

  return 1;
}

int main(int argc, char** argv)
{
  (void)argc;
  (void)argv;

  if (!SDL_Init(SDL_INIT_VIDEO)) {
    return fatal("SDL could not be initialised");
  }

  float scale = SDL_GetDisplayContentScale(SDL_GetPrimaryDisplay());
  if (scale <= 0.0f) {
    scale = 1.0f;
  }

  const StartGeometry start = startGeometry(scale);

  SDL_Window* window = SDL_CreateWindow(
    "mandelbulb-4d", start.width, start.height,
    SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIDDEN | SDL_WINDOW_HIGH_PIXEL_DENSITY
  );
  if (window == NULL) {
    return fatal("The window could not be created");
  }

  // The smallest size the user can drag the window to; never larger than
  // the size it starts with.
  const int minWidth = (int)(MIN_WIDTH * scale);
  const int minHeight = (int)(MIN_HEIGHT * scale);
  SDL_SetWindowMinimumSize(
    window,
    minWidth < start.width ? minWidth : start.width,
    minHeight < start.height ? minHeight : start.height
  );

  SDL_Renderer* renderer = SDL_CreateRenderer(window, NULL);
  if (renderer == NULL) {
    return fatal("The renderer for the window could not be created");
  }

  // Without vertical sync the loop below paces itself.
  const bool vsync = SDL_SetRenderVSync(renderer, 1);

  SDL_SetWindowPosition(window, start.x, start.y);
  SDL_ShowWindow(window);

  IMGUI_CHECKVERSION();
  ImGui::CreateContext();

  ImGuiIO& io = ImGui::GetIO();
  io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
  io.IniFilename = NULL;  // the layout is fixed, there is nothing to remember

  ImGui::StyleColorsDark();
  ImGuiStyle& style = ImGui::GetStyle();
  style.FrameRounding = 3.0f;
  style.GrabRounding = 3.0f;
  style.WindowBorderSize = 0.0f;
  style.ScaleAllSizes(scale);
  style.FontScaleDpi = scale;

  ImGui_ImplSDL3_InitForSDLRenderer(window, renderer);
  ImGui_ImplSDLRenderer3_Init(renderer);

  {
    App app;

    app.window = window;
    app.renderer = renderer;
    app.image.setRenderer(renderer);

    loadSettings(app);

    // Show the image of the previous session, if it is still there.
    SDL_PathInfo info;
    if (SDL_GetPathInfo(app.outFile.c_str(), &info) && info.type == SDL_PATHTYPE_FILE) {
      app.image.load(app.outFile);
    }

    bool done = false;
    Uint64 activeUntil = SDL_GetTicks() + ACTIVE_MILLISECONDS;

    bool frameFitted = false;
    const Uint64 frameDeadline = SDL_GetTicks() + FRAME_WAIT_MILLISECONDS;

    while (!done) {
      SDL_Event event;
      bool haveEvent;
      bool redraw = SDL_GetTicks() < activeUntil;

      if (redraw) {
        haveEvent = SDL_PollEvent(&event);
      } else {
        // Idle. Wake up regularly while there is something to follow: the
        // client's output, a server that is starting, or the blinking cursor
        // of a text field. (A server that listens is looked at with the slow
        // rhythm, which is enough to keep its output from piling up.)
        const bool following =
          app.job.isRunning() || app.server.state == SERVER_STARTING || io.WantTextInput;

        haveEvent = SDL_WaitEventTimeout(&event, following ? 100 : 500);
        redraw = following;
      }

      while (haveEvent) {
        ImGui_ImplSDL3_ProcessEvent(&event);

        if (event.type == SDL_EVENT_QUIT) {
          done = true;
        }
        if (event.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED && event.window.windowID == SDL_GetWindowID(window)) {
          done = true;
        }

        // The graphics device was reset (on Windows: the display driver was
        // restarted or stopped responding). SDL has dropped every texture;
        // they have to be made again, or nothing is drawn any more.
        if (event.type == SDL_EVENT_RENDER_DEVICE_RESET) {
          // ImGui uploads its font atlas again with the next frame.
          ImGui_ImplSDLRenderer3_DestroyDeviceObjects();
          app.image.reload();
        }

        activeUntil = SDL_GetTicks() + ACTIVE_MILLISECONDS;
        redraw = true;

        haveEvent = SDL_PollEvent(&event);
      }

      // Once, shortly after start-up: see fitFrame().
      if (!frameFitted) {
        frameFitted = fitFrame(window) || SDL_GetTicks() > frameDeadline;
      }

      if (updateApp(app)) {
        const Uint64 settledAt = SDL_GetTicks() + SETTLE_MILLISECONDS;

        if (activeUntil < settledAt) {
          activeUntil = settledAt;
        }
        redraw = true;
      }

      if (!redraw) {
        continue;
      }

      if ((SDL_GetWindowFlags(window) & SDL_WINDOW_MINIMIZED) != 0) {
        SDL_Delay(50);
        continue;
      }

      ImGui_ImplSDLRenderer3_NewFrame();
      ImGui_ImplSDL3_NewFrame();
      ImGui::NewFrame();

      drawUi(app);

      ImGui::Render();
      SDL_SetRenderScale(renderer, io.DisplayFramebufferScale.x, io.DisplayFramebufferScale.y);
      SDL_SetRenderDrawColor(renderer, 18, 18, 20, 255);
      SDL_RenderClear(renderer);
      ImGui_ImplSDLRenderer3_RenderDrawData(ImGui::GetDrawData(), renderer);
      SDL_RenderPresent(renderer);

      if (!vsync) {
        SDL_Delay(8);
      }
    }

    saveSettings(app);

    // Leaving this block stops a client that is still running and the local
    // server, and frees the image, all of which must happen before SDL shuts
    // down.
  }

  ImGui_ImplSDLRenderer3_Shutdown();
  ImGui_ImplSDL3_Shutdown();
  ImGui::DestroyContext();

  SDL_DestroyRenderer(renderer);
  SDL_DestroyWindow(window);
  SDL_Quit();

  return 0;
}

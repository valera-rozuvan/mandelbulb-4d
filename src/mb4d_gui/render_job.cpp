#include <stdio.h>
#include <string.h>
#include "params.hpp"
#include "render_job.hpp"

// Oldest lines are dropped when the log grows beyond this.
static const size_t MAX_LOG_LINES = 5000;

// Below this "camera clearance" the renderer produces a flat image (see the
// description of cx/cy/cz in experiment/n1k12/renderer.h).
static const double MIN_CAMERA_CLEARANCE = 0.001;

static bool startsWith(const std::string& text, const char* prefix)
{
  return text.compare(0, strlen(prefix), prefix) == 0;
}

RenderJob::RenderJob(void)
{
  this->process = NULL;
  this->outStream = NULL;
  this->errStream = NULL;

  this->startTicks = 0;
  this->endTicks = 0;
  this->progressTicks = 0;

  this->cancelRequested = false;

  this->outExisted = false;
  this->outModifyTime = 0;
  this->outSize = 0;

  this->kind = JOB_RENDER;
  this->state = JOB_IDLE;

  this->rowsDone = 0;
  this->rowsTotal = 0;

  this->exitCode = 0;
  this->waitingForServer = false;
  this->logChanged = false;
}

RenderJob::~RenderJob(void)
{
  if (this->process != NULL) {
    // Do not leave a client running behind a closed window.
    SDL_KillProcess(this->process, true);
    this->closeProcess();
  }
}

void RenderJob::addLog(LogSource source, bool problem, const std::string& text)
{
  LogLine line;
  line.source = source;
  line.problem = problem;
  line.text = text;

  this->log.push_back(line);
  if (this->log.size() > MAX_LOG_LINES) {
    this->log.erase(this->log.begin(), this->log.begin() + (this->log.size() - MAX_LOG_LINES));
  }

  this->logChanged = true;
}

void RenderJob::clearLog(void)
{
  this->log.clear();
  this->logChanged = true;
}

void RenderJob::closeProcess(void)
{
  if (this->process != NULL) {
    // Also closes the two streams.
    SDL_DestroyProcess(this->process);
  }

  this->process = NULL;
  this->outStream = NULL;
  this->errStream = NULL;
}

void RenderJob::fail(const std::string& reason)
{
  this->state = JOB_FAILED;
  this->failure = reason;
  this->endTicks = SDL_GetTicks();

  this->addLog(LOG_APP, true, reason);
}

bool RenderJob::start(
  JobKind kind_, const std::string& program,
  const std::vector<std::string>& args, const std::string& outFile_
)
{
  if (this->isRunning()) {
    return false;
  }

  this->kind = kind_;
  this->state = JOB_RUNNING;
  this->outFile = outFile_;
  this->commandLine = formatCommandLine(program, args);

  this->outPending.clear();
  this->errPending.clear();

  this->startTicks = SDL_GetTicks();
  this->endTicks = 0;
  this->progressTicks = 0;
  this->cancelRequested = false;

  this->rowsDone = 0;
  this->rowsTotal = 0;
  this->exitCode = 0;
  this->failure.clear();
  this->info.clear();
  this->problems.clear();
  this->pockets.clear();
  this->waitingForServer = false;

  this->addLog(LOG_APP, false, "> " + this->commandLine);

  const std::string obstacle = checkProgram(program, "client");
  if (!obstacle.empty()) {
    this->fail(obstacle);

    return false;
  }

  // Remember what the output file looks like now.
  SDL_PathInfo outInfo;
  this->outExisted = false;
  this->outModifyTime = 0;
  this->outSize = 0;
  if (kind_ == JOB_RENDER && SDL_GetPathInfo(outFile_.c_str(), &outInfo)) {
    this->outExisted = true;
    this->outModifyTime = outInfo.modify_time;
    this->outSize = outInfo.size;
  }

  this->process = startProcess(program, args, &this->outStream, &this->errStream);
  if (this->process == NULL) {
    this->fail(std::string("Could not start the client: ") + SDL_GetError());

    return false;
  }

  return true;
}

void RenderJob::handleLine(LogSource source, const std::string& line)
{
  if (source == LOG_STDOUT) {
    this->addLog(LOG_STDOUT, false, line);

    if (this->kind == JOB_POCKETS) {
      Pocket pocket;

      if (sscanf(line.c_str(), "cx=%lf cy=%lf cz=%lf de=%lf r=%lf",
                 &pocket.x, &pocket.y, &pocket.z, &pocket.de, &pocket.r) == 5) {
        this->pockets.push_back(pocket);
      }
    }

    return;
  }

  // Standard error: progress, information, or a problem.
  int done = 0;
  int total = 0;

  if (sscanf(line.c_str(), "rows %d/%d", &done, &total) == 2 && total > 0) {
    this->rowsDone = done;
    this->rowsTotal = total;
    this->progressTicks = SDL_GetTicks();
    this->addLog(LOG_STDERR, false, line);

    return;
  }

  const size_t clearanceAt = line.find("camera clearance de=");

  if (clearanceAt != std::string::npos) {
    double clearance = 0.0;

    this->info.push_back(line);
    this->addLog(LOG_STDERR, false, line);

    if (sscanf(line.c_str() + clearanceAt, "camera clearance de=%lf", &clearance) == 1 &&
        clearance < MIN_CAMERA_CLEARANCE) {
      const std::string warning =
        "The camera is inside or touching a surface (clearance below 0.001): "
        "the image will be one flat colour. \"Find pockets\" lists free positions.";

      this->problems.push_back(warning);
      this->addLog(LOG_APP, true, warning);
    }

    return;
  }

  // A server answered: "127.0.0.1:9527: ready, 12 threads", or "back" when it
  // was lost and has returned.
  if (line.find(": ready, ") != std::string::npos || line.find(": back, ") != std::string::npos) {
    this->waitingForServer = false;
    this->info.push_back(line);
    this->addLog(LOG_STDERR, false, line);

    return;
  }

  if (startsWith(line, "Mandelbulb (mass 1) at") || startsWith(line, "fingerprint ") ||
      startsWith(line, "rendered in ") || startsWith(line, "wrote ")) {
    this->info.push_back(line);
    this->addLog(LOG_STDERR, false, line);

    return;
  }

  // The summary at the end, one line per server: what it rendered, or why it
  // rendered nothing. Trouble with a server was reported when it happened.
  if (startsWith(line, "  ") && line.size() > 2 && line[2] != ' ' &&
      (line.find(" rows in ") != std::string::npos || line.find(" nothing (") != std::string::npos)) {
    this->addLog(LOG_STDERR, false, line);

    return;
  }

  if (startsWith(line, "no server is connected")) {
    this->waitingForServer = true;
  }

  // Not one of the client's routine messages: show it to the user.
  this->problems.push_back(line);
  this->addLog(LOG_STDERR, true, line);
}

// Handles the lines that can be read from `stream` right now. Returns true if
// anything was read.
bool RenderJob::readStream(SDL_IOStream* stream, std::string& pending, LogSource source)
{
  std::vector<std::string> lines;
  const bool any = readLines(stream, pending, lines);

  for (size_t i = 0; i < lines.size(); i += 1) {
    this->handleLine(source, lines[i]);
  }

  return any;
}

void RenderJob::finish(int exitCode_)
{
  char text[128];

  // Whatever is left in the pipes, including a last line without a newline.
  this->readStream(this->outStream, this->outPending, LOG_STDOUT);
  this->readStream(this->errStream, this->errPending, LOG_STDERR);
  if (!this->outPending.empty()) {
    this->handleLine(LOG_STDOUT, this->outPending);
    this->outPending.clear();
  }
  if (!this->errPending.empty()) {
    this->handleLine(LOG_STDERR, this->errPending);
    this->errPending.clear();
  }

  this->closeProcess();

  this->exitCode = exitCode_;
  this->endTicks = SDL_GetTicks();
  this->waitingForServer = false;

  if (this->cancelRequested) {
    this->state = JOB_CANCELLED;
    this->addLog(LOG_APP, false, "Cancelled.");

    return;
  }

  if (exitCode_ != 0) {
    if (exitCode_ == -255) {
      snprintf(text, sizeof(text), "The client ended abnormally.");
    } else if (exitCode_ < 0) {
      snprintf(text, sizeof(text), "The client was stopped by signal %d (it crashed or was killed).", -exitCode_);
    } else {
      snprintf(text, sizeof(text), "The client exited with error code %d.", exitCode_);
    }
    this->fail(text);

    return;
  }

  if (this->kind == JOB_RENDER) {
    // The client reports whether it wrote the image; the file itself is
    // checked all the same, because it is what will be shown.
    SDL_PathInfo outInfo;

    if (!SDL_GetPathInfo(this->outFile.c_str(), &outInfo) || outInfo.type != SDL_PATHTYPE_FILE) {
      this->fail("The client finished, but the image file was not written: " + this->outFile);

      return;
    }
    if (this->outExisted && outInfo.modify_time == this->outModifyTime && outInfo.size == this->outSize) {
      this->fail("The client finished without updating the image file: " + this->outFile);

      return;
    }
  }

  this->state = JOB_SUCCEEDED;

  snprintf(text, sizeof(text), "Finished in %.1f s.", this->elapsedSeconds());
  this->addLog(LOG_APP, false, text);
}

bool RenderJob::update(void)
{
  if (this->process == NULL) {
    return false;
  }

  bool changed = false;

  changed |= this->readStream(this->outStream, this->outPending, LOG_STDOUT);
  changed |= this->readStream(this->errStream, this->errPending, LOG_STDERR);

  int code = 0;
  if (SDL_WaitProcess(this->process, false, &code)) {
    this->finish(code);
    changed = true;
  }

  return changed;
}

void RenderJob::cancel(void)
{
  if (this->process == NULL || this->cancelRequested) {
    return;
  }

  this->cancelRequested = true;

#if defined(_WIN32)
  // On Windows SDL's polite kill does not reach a console program such as the
  // renderer: the Ctrl+Break it sends stays pending and is later delivered to
  // every program on the same console, this one included. The renderer keeps
  // no state that would need a clean shutdown, so end it directly.
  SDL_KillProcess(this->process, true);
#else
  SDL_KillProcess(this->process, false);
#endif
}

bool RenderJob::isRunning(void) const
{
  return this->state == JOB_RUNNING;
}

float RenderJob::fraction(void) const
{
  if (this->rowsTotal <= 0) {
    return -1.0f;
  }

  const float value = (float)this->rowsDone / (float)this->rowsTotal;

  return value > 1.0f ? 1.0f : value;
}

double RenderJob::elapsedSeconds(void) const
{
  if (this->state == JOB_IDLE) {
    return 0.0;
  }

  const Uint64 end = this->isRunning() ? SDL_GetTicks() : this->endTicks;

  return (double)(end - this->startTicks) / 1000.0;
}

double RenderJob::remainingSeconds(void) const
{
  const float done = this->fraction();

  if (!this->isRunning() || done <= 0.0f) {
    return -1.0;
  }

  // Total time estimated at the moment of the last progress report.
  const double atReport = (double)(this->progressTicks - this->startTicks) / 1000.0;
  const double remaining = atReport / (double)done - this->elapsedSeconds();

  return remaining > 0.0 ? remaining : 0.0;
}

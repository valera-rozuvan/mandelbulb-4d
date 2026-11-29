#include <stdio.h>
#include <string.h>
#include "params.hpp"
#include "server_process.hpp"

// Oldest lines are dropped when the log grows beyond this.
static const size_t MAX_SERVER_LOG_LINES = 1000;

ServerProcess::ServerProcess(void)
{
  this->process = NULL;
  this->outStream = NULL;
  this->errStream = NULL;

  this->stopRequested = false;

  this->state = SERVER_STOPPED;
  this->port = 0;
  this->threads = 0;
  this->bands = 0;
  this->logChanged = false;
}

ServerProcess::~ServerProcess(void)
{
  if (this->process != NULL) {
    // Do not leave a server running behind a closed window.
    SDL_KillProcess(this->process, true);
    this->closeProcess();
  }
}

void ServerProcess::addLog(LogSource source, bool problem, const std::string& text)
{
  LogLine line;
  line.source = source;
  line.problem = problem;
  line.text = text;

  this->log.push_back(line);
  if (this->log.size() > MAX_SERVER_LOG_LINES) {
    this->log.erase(this->log.begin(), this->log.begin() + (this->log.size() - MAX_SERVER_LOG_LINES));
  }

  this->logChanged = true;
}

void ServerProcess::clearLog(void)
{
  this->log.clear();
  this->logChanged = true;
}

void ServerProcess::closeProcess(void)
{
  if (this->process != NULL) {
    // Also closes the two streams.
    SDL_DestroyProcess(this->process);
  }

  this->process = NULL;
  this->outStream = NULL;
  this->errStream = NULL;
}

void ServerProcess::fail(const std::string& reason)
{
  this->state = SERVER_FAILED;
  this->failure = reason;

  this->addLog(LOG_APP, true, reason);
}

bool ServerProcess::start(const std::string& program, int port_, int threads_, bool localOnly)
{
  if (this->process != NULL) {
    return false;
  }

  char number[32];
  std::vector<std::string> args;

  snprintf(number, sizeof(number), "port=%d", port_);
  args.push_back(number);
  if (threads_ > 0) {
    snprintf(number, sizeof(number), "threads=%d", threads_);
    args.push_back(number);
  }
  if (localOnly) {
    args.push_back("bind=127.0.0.1");
  }

  this->state = SERVER_STARTING;
  this->commandLine = formatCommandLine(program, args);
  this->port = port_;
  this->threads = 0;
  this->bands = 0;
  this->fingerprint.clear();
  this->failure.clear();
  this->lastError.clear();
  this->outPending.clear();
  this->errPending.clear();
  this->stopRequested = false;

  this->addLog(LOG_APP, false, "> " + this->commandLine);

  const std::string obstacle = checkProgram(program, "server");
  if (!obstacle.empty()) {
    this->fail(obstacle);

    return false;
  }

  this->process = startProcess(program, args, &this->outStream, &this->errStream);
  if (this->process == NULL) {
    this->fail(std::string("Could not start the server: ") + SDL_GetError());

    return false;
  }

  return true;
}

void ServerProcess::handleLine(LogSource source, const std::string& line)
{
  if (source == LOG_STDERR) {
    // The server only uses standard error for what is wrong.
    this->lastError = line;
    this->addLog(LOG_STDERR, true, line);

    return;
  }

  // One line per band of rows: far too many to keep. They are counted.
  if (line[0] == '[' && line.find("] rows ") != std::string::npos &&
      line.find("rendered in") != std::string::npos) {
    this->bands += 1;

    return;
  }

  int listeningPort = 0;
  int listeningThreads = 0;

  if (sscanf(line.c_str(), "render server listening on port %d, %d thread", &listeningPort, &listeningThreads) == 2) {
    this->state = SERVER_LISTENING;
    this->port = listeningPort;
    this->threads = listeningThreads;

    const char* marker = "fingerprint ";
    const size_t at = line.find(marker);
    if (at != std::string::npos) {
      const size_t from = at + strlen(marker);
      const size_t to = line.find_first_not_of("0123456789abcdef", from);

      this->fingerprint = line.substr(from, to == std::string::npos ? to : to - from);
    }
  }

  this->addLog(LOG_STDOUT, false, line);
}

void ServerProcess::readOutput(void)
{
  std::vector<std::string> lines;

  readLines(this->outStream, this->outPending, lines);
  for (size_t i = 0; i < lines.size(); i += 1) {
    this->handleLine(LOG_STDOUT, lines[i]);
  }

  lines.clear();
  readLines(this->errStream, this->errPending, lines);
  for (size_t i = 0; i < lines.size(); i += 1) {
    this->handleLine(LOG_STDERR, lines[i]);
  }
}

void ServerProcess::finish(int exitCode)
{
  char text[128];

  // Whatever is left in the pipes, including a last line without a newline.
  this->readOutput();
  if (!this->outPending.empty()) {
    this->handleLine(LOG_STDOUT, this->outPending);
    this->outPending.clear();
  }
  if (!this->errPending.empty()) {
    this->handleLine(LOG_STDERR, this->errPending);
    this->errPending.clear();
  }

  this->closeProcess();

  if (this->stopRequested) {
    this->state = SERVER_STOPPED;
    this->addLog(LOG_APP, false, "Stopped.");

    return;
  }

  // It ended by itself: it could not listen, or something ended it.
  if (!this->lastError.empty()) {
    this->fail("The server ended: " + this->lastError);
  } else if (exitCode == -255) {
    this->fail("The server ended abnormally.");
  } else if (exitCode < 0) {
    snprintf(text, sizeof(text), "The server was stopped by signal %d (it crashed or was killed).", -exitCode);
    this->fail(text);
  } else {
    snprintf(text, sizeof(text), "The server ended by itself with exit code %d.", exitCode);
    this->fail(text);
  }
}

bool ServerProcess::update(void)
{
  if (this->process == NULL) {
    return false;
  }

  const ServerState stateBefore = this->state;
  const size_t logBefore = this->log.size();
  const long bandsBefore = this->bands;

  this->readOutput();

  int code = 0;
  if (SDL_WaitProcess(this->process, false, &code)) {
    this->finish(code);
  }

  return this->state != stateBefore || this->log.size() != logBefore || this->bands != bandsBefore;
}

void ServerProcess::stop(void)
{
  if (this->process == NULL) {
    return;
  }

  this->stopRequested = true;

  // The server has no other way to end and nothing to tidy up, so it is
  // ended directly. (SDL's polite way of ending a process is also the one
  // that does not reach a console program on Windows.)
  SDL_KillProcess(this->process, true);

  int code = 0;
  SDL_WaitProcess(this->process, true, &code);
  this->finish(code);
}

bool ServerProcess::isRunning(void) const
{
  return this->state == SERVER_STARTING || this->state == SERVER_LISTENING;
}

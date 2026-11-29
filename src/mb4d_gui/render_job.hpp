#ifndef RENDER_JOB_HPP
#define RENDER_JOB_HPP

#include <string>
#include <vector>
#include <SDL3/SDL.h>
#include "process_io.hpp"

// Runs the renderer's client as a child process and follows what it prints.
//
// The client (experiment/n1k12, client.cpp) renders nothing itself: it hands
// the image to the render servers named with "servers=..." and writes the
// file when they have delivered all of it. It writes its progress and its
// messages to the standard error stream, as text lines:
//
//   Mandelbulb (mass 1) at ...            information
//   camera clearance de=0.0736   ...      information
//   fingerprint 1e296fac48e88a0b          information
//   127.0.0.1:9527: ready, 12 threads     a server is connected (later: "back")
//   rows 20/900    2.2%  3 s              progress
//   rendered in 41.3 s                    information
//     127.0.0.1:9527   900 rows in ...    what each server did
//   wrote out.png                         done
//   <anything else>                       a warning or an error
//
// While no server can be reached the client does not fail: it says
// "no server is connected: waiting for one to come online" and keeps trying.
//
// RenderJob::update() has to be called regularly (once per frame). It never
// blocks: output is read from non-blocking pipes.

enum JobKind {
  JOB_RENDER,   // produce an image
  JOB_POCKETS,  // "pockets=1": list free camera positions, no image
  JOB_HELP      // "help=1": print the parameter list, no image
};

enum JobState {
  JOB_IDLE,       // nothing has been started yet
  JOB_RUNNING,
  JOB_SUCCEEDED,
  JOB_FAILED,
  JOB_CANCELLED
};

// One line of the "pockets=1" listing.
struct Pocket {
  double x, y, z;  // camera position
  double de;       // estimated free space around it
  double r;        // distance from the globe's centre
};

class RenderJob {
  private:
    SDL_Process* process;
    SDL_IOStream* outStream;
    SDL_IOStream* errStream;

    std::string outPending;  // text received that does not end in a newline yet
    std::string errPending;

    Uint64 startTicks;
    Uint64 endTicks;
    Uint64 progressTicks;  // time of the latest progress report

    bool cancelRequested;

    // State of the output file before the renderer was started, to tell a
    // fresh image from a stale one.
    bool outExisted;
    SDL_Time outModifyTime;
    Uint64 outSize;

    bool readStream(SDL_IOStream* stream, std::string& pending, LogSource source);
    void handleLine(LogSource source, const std::string& line);
    void finish(int exitCode);
    void fail(const std::string& reason);
    void closeProcess(void);
    void addLog(LogSource source, bool problem, const std::string& text);

  public:
    JobKind kind;
    JobState state;

    std::string commandLine;  // what was started, for display
    std::string outFile;      // image the client was asked to write

    int rowsDone;
    int rowsTotal;

    int exitCode;
    std::string failure;                // why the job failed; empty otherwise
    std::vector<std::string> info;      // information lines of the current job

    // The client has said that no server is connected and that it waits for
    // one. Cleared when a server answers.
    bool waitingForServer;

    std::vector<std::string> problems;  // warnings and errors of the current job
    std::vector<Pocket> pockets;        // result of JOB_POCKETS

    std::vector<LogLine> log;           // everything, across all jobs
    bool logChanged;                    // set when lines were added; cleared by the UI

    RenderJob(void);
    ~RenderJob(void);

    // Starts the client. Returns false (state JOB_FAILED, `failure` set) if
    // it could not be started.
    bool start(
      JobKind kind, const std::string& program,
      const std::vector<std::string>& args, const std::string& outFile
    );

    // Reads new output and notices when the process has ended. Returns true
    // when something changed since the previous call.
    bool update(void);

    // Asks the client to stop. The job ends as JOB_CANCELLED shortly after.
    // The servers finish the band they are at and wait for the next client.
    void cancel(void);

    bool isRunning(void) const;
    float fraction(void) const;          // 0..1, or -1 when not known yet
    double elapsedSeconds(void) const;
    double remainingSeconds(void) const;  // estimate, or -1 when not known yet

    void clearLog(void);
};

#endif // RENDER_JOB_HPP

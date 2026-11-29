#ifndef SERVER_PROCESS_HPP
#define SERVER_PROCESS_HPP

#include <string>
#include <vector>
#include <SDL3/SDL.h>
#include "process_io.hpp"

// Runs a render server of the renderer (experiment/n1k12, server.cpp) on this
// machine, as a child process, for as long as the user wants it.
//
// The server prints to standard output:
//
//   render server listening on port 9527, 12 threads, fingerprint ...   ready
//   [127.0.0.1:53514] connected                                         a client
//   [127.0.0.1:53514] scene: 360x360, 1 rays per pixel
//   [127.0.0.1:53514] rows 0-3  rendered in 0.02 s                      one per band
//   [127.0.0.1:53514] disconnected: 360 rows in 90 jobs, 2.9 s of rendering
//
// and what is wrong to standard error ("cannot listen on port 9527: ...").
// It has no way to end by itself once it listens: it is stopped by ending
// the process.
//
// ServerProcess::update() has to be called regularly. It never blocks.

enum ServerState {
  SERVER_STOPPED,    // never started, or stopped by the user
  SERVER_STARTING,   // started; it has not said yet that it listens
  SERVER_LISTENING,  // ready for clients
  SERVER_FAILED      // could not be started, or ended by itself
};

class ServerProcess {
  private:
    SDL_Process* process;
    SDL_IOStream* outStream;
    SDL_IOStream* errStream;

    std::string outPending;  // text received that does not end in a newline yet
    std::string errPending;

    bool stopRequested;
    std::string lastError;   // the latest line on standard error

    void readOutput(void);
    void handleLine(LogSource source, const std::string& line);
    void finish(int exitCode);
    void fail(const std::string& reason);
    void closeProcess(void);
    void addLog(LogSource source, bool problem, const std::string& text);

  public:
    ServerState state;

    std::string commandLine;  // what was started, for display
    int port;                 // the port it was started with
    int threads;              // as the server reports them; 0 until it listens
    std::string fingerprint;  // as the server reports it
    std::string failure;      // why the state is SERVER_FAILED
    long bands;               // bands of rows rendered since it was started

    std::vector<LogLine> log;  // what the server printed, without the line per band
    bool logChanged;           // set when lines were added; cleared by the UI

    ServerProcess(void);
    ~ServerProcess(void);

    // Starts the server. `threads_` 0 leaves the choice to the server (all
    // processors). With `localOnly` it only accepts clients on this machine.
    // Returns false (state SERVER_FAILED, `failure` set) if it could not be
    // started.
    bool start(const std::string& program, int port_, int threads_, bool localOnly);

    // Reads new output and notices when the process has ended. Returns true
    // when something changed since the previous call.
    bool update(void);

    // Ends the server. It is gone when this returns.
    void stop(void);

    bool isRunning(void) const;  // starting or listening

    void clearLog(void);
};

#endif // SERVER_PROCESS_HPP

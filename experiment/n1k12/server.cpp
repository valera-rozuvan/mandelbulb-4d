// =====================================================================================
//  server.cpp - a render node
//
//  Waits for clients (client.cpp). A client sends the scene once and then asks for one
//  band of image rows after another; the server renders each band with all its threads
//  and sends back the finished pixels. Delivering a band is also how the server asks for
//  the next one. The conversation itself is described at the top of net.h.
//
//  BUILD      one command, see README.md. In short:
//               Linux     g++ -std=c++11 -O3 -ffp-contract=off -pthread server.cpp -o server
//               macOS     clang++ -std=c++11 -O3 -ffp-contract=off server.cpp -o server
//               Windows   cl /O2 /fp:precise /EHsc server.cpp
//             Do not add "fast math" options: every machine must calculate exactly alike.
//
//  RUN        ./server                    listen on port 9527, use every processor
//             ./server port=9600          another port (to run several servers on one machine)
//             ./server threads=6          leave some processors free
//             ./server bind=127.0.0.1     accept only clients on this machine
//             ./server help=1
//             Stop it with Ctrl-C.
//
//  A server has no scene parameters of its own; they all arrive from the client.
//
//  Several clients may be connected at once. Their bands are rendered one after another
//  (each band already uses every thread), so the clients simply share the machine.
//
//  There is no password and no encryption: anyone who can reach the port can make this
//  machine render. Use it on a network you trust.
// =====================================================================================

#ifdef _MSC_VER
#define _CRT_SECURE_NO_WARNINGS        // Visual C++: do not warn about standard C functions
#endif

#include "renderer.h"
#include "net.h"
#include <chrono>
#include <future>
#include <mutex>

static int THREADS = 1;                // [threads] threads used for a band
static unsigned long long FINGERPRINT; // render_fingerprint() of this build, told to every client

// The renderer keeps its scene in the global variables of renderer.h, so one band is
// rendered at a time. RENDER_LOCK guards those variables, and LOADED remembers which
// session's scene they currently hold, so that it is only reloaded when clients alternate.
static std::mutex RENDER_LOCK;
static long LOADED = -1;

static double seconds_since(std::chrono::steady_clock::time_point t0) {
    return std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
}

// Runs work() on another thread and meanwhile tells the client every HEARTBEAT_SECONDS
// that we are alive (see PING in net.h). Returns false if the client has gone away.
template <class Work> static bool busy_with(sock_t s, Work work) {
    std::future<void> done = std::async(std::launch::async, work);
    bool client_alive = true;
    while (done.wait_for(std::chrono::seconds(HEARTBEAT_SECONDS)) != std::future_status::ready)
        if (client_alive && !send_msg(s, "PING", NULL, 0)) client_alive = false;   // keep waiting: the work must finish first
    done.get();
    return client_alive;
}

// One client, from HELO to BYE. Runs on its own thread.
static void session(sock_t s, std::string who, long id) {
    std::string scene;                       // this client's parameters, as sent
    int W = 0, H = 0;                        // its image size (0 = no scene yet)
    long jobs = 0, rows = 0; double busy = 0;
    char tag[5]; std::vector<unsigned char> msg, band;

    unsigned char hello[16]; put_u32(hello, PROTOCOL_VERSION); put_u32(hello + 4, (unsigned)THREADS); put_u64(hello + 8, FINGERPRINT);
    bool talking = send_msg(s, "HELO", hello, sizeof hello);

    while (talking && recv_msg(s, tag, msg, MAX_REQUEST, 0)) {
        if (!strcmp(tag, "SCNE")) {
            scene.assign(msg.begin(), msg.end());
            const char *err = NULL; int aa = 0;
            talking = busy_with(s, [&] {     // (the renderer may be busy with another client's band)
                std::lock_guard<std::mutex> lock(RENDER_LOCK);
                err = scene_from_text(scene); LOADED = err ? -1 : id;
                W = IMG_W; H = IMG_H; aa = AA;
            });
            if (err) {
                printf("[%s] scene refused: %s\n", who.c_str(), err); fflush(stdout);
                send_text(s, "ERR ", err); break;
            }
            printf("[%s] scene: %dx%d, %d rays per pixel\n", who.c_str(), W, H, aa * aa); fflush(stdout);
            talking = talking && send_msg(s, "OK  ", NULL, 0);
        }
        else if (!strcmp(tag, "JOB ")) {
            unsigned y0 = msg.size() == 8 ? get_u32(msg.data()) : 0, y1 = msg.size() == 8 ? get_u32(msg.data() + 4) : 0;
            if (W == 0 || !(y0 < y1 && y1 <= (unsigned)H) || (size_t)(y1 - y0) * (size_t)W * 3 > MAX_BAND_BYTES) {
                printf("[%s] bad job refused\n", who.c_str()); fflush(stdout);
                send_text(s, "ERR ", W == 0 ? "JOB before SCNE" : "JOB: rows outside the image, or too many at once"); break;
            }
            // the reply is put together in place: y0, y1, then the pixels
            band.resize(8 + (size_t)(y1 - y0) * (size_t)W * 3);
            put_u32(band.data(), y0); put_u32(band.data() + 4, y1);
            std::chrono::steady_clock::time_point t0 = std::chrono::steady_clock::now();
            const char *err = NULL; double took = 0;
            talking = busy_with(s, [&] {
                std::lock_guard<std::mutex> lock(RENDER_LOCK);
                if (LOADED != id) { err = scene_from_text(scene); LOADED = err ? -1 : id; }   // another client was served in between
                std::chrono::steady_clock::time_point t1 = std::chrono::steady_clock::now();
                if (!err) render_rows((int)y0, (int)y1, band.data() + 8, THREADS);
                took = seconds_since(t1);
            });
            if (err) { send_text(s, "ERR ", err); break; }
            talking = talking && send_msg(s, "ROWS", band.data(), band.size());
            jobs++; rows += (long)(y1 - y0); busy += took;
            printf("[%s] rows %u-%u  rendered in %.2f s", who.c_str(), y0, y1 - 1, took);
            if (seconds_since(t0) - took > 0.5) printf("  (after waiting %.1f s for another client's band)", seconds_since(t0) - took);
            printf("\n"); fflush(stdout);
        }
        else if (!strcmp(tag, "BYE ")) break;
        else { send_text(s, "ERR ", "unknown message"); break; }
    }
    net_close(s);
    printf("[%s] disconnected: %ld rows in %ld jobs, %.1f s of rendering\n", who.c_str(), rows, jobs, busy); fflush(stdout);
}

int main(int argc, char **argv) {
    int port = DEFAULT_PORT, help = 0; const char *bind_to = "";
    THREADS = default_threads();
    for (int i = 1; i < argc; i++) {
        char *eq = strchr(argv[i], '='); if (!eq) { fprintf(stderr, "ignored '%s' (use name=value)\n", argv[i]); continue; }
        std::string k(argv[i], eq); const char *val = eq + 1;
        if (k == "port") port = atoi(val);
        else if (k == "threads") THREADS = atoi(val);
        else if (k == "bind") bind_to = val;
        else if (k == "help") help = atoi(val);
        else fprintf(stderr, "unknown option '%s' (a server only knows port, threads, bind, help)\n", k.c_str());
    }
    if (help) {
        printf("server  port=%d threads=%d bind=%s\n", port, THREADS, *bind_to ? bind_to : "(every interface)");
        printf("        scene parameters come from the client; see the top of server.cpp\n");
        return 0;
    }
    if (port < 1 || port > 65535) { fprintf(stderr, "port must be between 1 and 65535\n"); return 1; }
    if (THREADS < 1 || THREADS > 1024) { fprintf(stderr, "threads must be between 1 and 1024\n"); return 1; }

    // ---- test this build's arithmetic and take its fingerprint (this uses the renderer,
    //      so it is done before any client can connect)
    check_arithmetic();
    FINGERPRINT = render_fingerprint();

    std::string err;
    if (!net_start()) { fprintf(stderr, "cannot start networking\n"); return 1; }
    sock_t listener = tcp_listen(bind_to, port, &err);
    if (listener == BAD_SOCK) { fprintf(stderr, "cannot listen on port %d: %s\n", port, err.c_str()); return 1; }
    printf("render server listening on port %d, %d thread%s, fingerprint %s. Ctrl-C to stop.\n", port, THREADS, THREADS == 1 ? "" : "s", hex64(FINGERPRINT).c_str()); fflush(stdout);

    for (long id = 0;; id++) {
        sock_t s = accept(listener, NULL, NULL);
        if (s == BAD_SOCK) { std::this_thread::sleep_for(std::chrono::milliseconds(200)); continue; }
        tune_connection(s);
        std::string who = peer_name(s);
        printf("[%s] connected\n", who.c_str()); fflush(stdout);
        try { std::thread(session, s, who, id).detach(); }
        catch (...) { net_close(s); }      // the system refused another thread: drop this client, keep serving
    }
}

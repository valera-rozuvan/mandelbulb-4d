// =====================================================================================
//  client.cpp - the program you run to get an image
//
//  A thin client: it renders nothing itself. It takes the same  name=value  parameters as
//  the original spacetime_hybrid_pbr (all of SECTION A in renderer.h), cuts the image into
//  bands of rows ("jobs"), has the render servers named with servers=... render them
//  (server.cpp, one per machine), and puts the finished bands together into the file.
//  Every server is handed one band; the moment it delivers it, it gets the next band
//  that nobody has taken yet. Fast machines therefore simply come back more often.
//
//  BUILD      one command, see README.md. In short:
//               Linux     g++ -std=c++11 -O3 -ffp-contract=off -pthread client.cpp -o client
//               macOS     clang++ -std=c++11 -O3 -ffp-contract=off client.cpp -o client
//               Windows   cl /O2 /fp:precise /EHsc client.cpp
//             Do not add "fast math" options: every machine must calculate exactly alike.
//
//  RUN        ./client servers=192.168.1.20,192.168.1.21      the reference image, rendered by two servers
//             ./client servers=box1,box2:9600 key=value ...   any parameter of SECTION A (renderer.h)
//             ./client help=1                                 prints the parameter list and current values
//             Without servers= the client stops with a message: there would be nobody to render.
//
//  QUICK RECIPES (each needs servers=... as well, except pockets=1)
//    fast preview of any view:
//        ./client w=360 h=360 aa=1 refl=0 maxit=24 out=preview.png
//    find empty places to put the camera inside the globe (a calculation, not a render: it
//    is done by the client and needs no server):
//        ./client pockets=1
//    move the camera and look somewhere else (world coordinates, see "GEOMETRY" in renderer.h):
//        ./client cx=1.01 cy=-0.40 cz=0.28  lx=-1.3 ly=0.1 lz=0   fov=100
//    change the physics (mass ratio, mixing law, bulb power):
//        ./client m1=0.03 m2=0.06 wa=1 wb=3 pn=3 ...   (then use pockets=1 again: the globe moves)
//
//  OUTPUT     A .png (uncompressed, written by the small encoder in SECTION L)
//             when the file name ends in .png, otherwise a binary .ppm.
//
//  WHEN THINGS GO WRONG
//    A server that dies, hangs or is unplugged in the middle of a band is noticed (see
//    PING in net.h); its band goes back in the queue and another server renders it. The
//    client then keeps trying to reach that server, and likewise one that could not be
//    reached at the start: when it is back (restarted, network repaired, started late) it
//    is given work again. While no server at all is connected the client simply waits,
//    for as long as it takes; nothing that was already delivered is lost. The picture is
//    the same, to the last bit of the file, whoever rendered which band: every build
//    calculates exactly alike (samemath.h), and a server that does not (wrong compiler
//    options, another version of renderer.h) is recognised by its fingerprint and not
//    used. The one thing the client computes itself is that fingerprint, a 0.1 second
//    self-test at the start; it renders no part of the image.
//
//  HOW THE FILE IS ORGANISED
//    SECTION K  options of the client
//    SECTION L  pocket finder, PNG writer          (from the original program)
//    SECTION M  the job queue
//    SECTION N  workers: one per server
//    SECTION O  main
// =====================================================================================

#ifdef _MSC_VER
#define _CRT_SECURE_NO_WARNINGS        // Visual C++: do not warn about fopen and friends
#endif

#include "renderer.h"
#include "net.h"
#include <chrono>
#include <condition_variable>
#include <deque>
#include <functional>
#include <mutex>

// =====================================================================================
//  SECTION K - OPTIONS OF THE CLIENT
//  Set on the command line as  name=value , like the parameters of renderer.h. These do
//  not change the picture, so they are not sent to the servers.
// =====================================================================================
static const char *OUT_FILE = "inside_the_globe.png";   // [out]  .png or .ppm
static std::string SERVERS;          // [servers] render servers, separated by commas: host or host:port
                                     //       (name or IPv4 address; the port defaults to 9527). May be given
                                     //       more than once. Required: the client does not render.
static int    ROWS_PER_JOB = 4;      // [rows]  image rows per job. Small bands keep every server busy to the
                                     //       end and cost almost nothing (one tiny network round trip per
                                     //       band); larger bands only make sense on a very slow network.
static int    REPLY_TIMEOUT = 30;    // [timeout] seconds of complete silence after which a server counts as
                                     //       lost. Busy servers send a heartbeat every 2 seconds, so this
                                     //       does not limit how long a band may take.
static int    RETRY_SECONDS = 10;    // [retry] seconds between attempts to reach a server that could not be
                                     //       reached or was lost. The client keeps trying for as long as it takes.
static int    ALLOW_MIXED = 0;       // [mixed] 1 = also use servers whose fingerprint differs from this
                                     //       program's. Their bands may then differ in a few pixels.
static int    POCKETS = 0;           // [pockets] 1 = list empty spots near the globe instead of asking for an image.
static int    HELP    = 0;           // [help]    1 = print parameters and exit.

// =====================================================================================
//  SECTION L - UTILITIES
// =====================================================================================
static double rnd01(unsigned *s) { *s = *s * 1664525u + 1013904223u; return (*s >> 8) / 16777216.0; }

// Pocket finder: samples 60000 random points between 0.2 and 0.8 from the globe's centre
// and prints the ones with the most free space around them. "de" is the estimated
// clearance (an estimate, not a guarantee), "r" the distance from the globe's centre.
// Pick one as cx cy cz, choose a look-at point, and do a fast preview.
static void find_pockets() {
    struct Pk { V p; double de; }; std::vector<Pk> all; unsigned s = 7;
    for (int i = 0; i < 60000; i++) {
        // Three random numbers, drawn in a fixed order: z first, then y, then x. (The original wrote the three
        // calls as arguments of one function call, which leaves their order to the compiler: g++ took z first,
        // clang x first, and the two printed different lists. This is the g++ order, on every compiler.)
        double uz = rnd01(&s) * 2 - 1, uy = rnd01(&s) * 2 - 1, ux = rnd01(&s) * 2 - 1;
        V u = v(ux, uy, uz); double l = len(u); if (l > 1 || l < 0.25) continue;
        V p = add(P2, mul(u, 0.8)); all.push_back({p, map(p).de});
    }
    std::sort(all.begin(), all.end(), [](const Pk &a, const Pk &b) { return a.de > b.de; });
    printf("globe centre (mass 2) at %.3f %.3f %.3f\n", P2.x, P2.y, P2.z);
    for (int q = 0; q < 20 && q < (int)all.size(); q++)
        printf("cx=%.3f cy=%.3f cz=%.3f   de=%.4f  r=%.3f\n", all[q].p.x, all[q].p.y, all[q].p.z, all[q].de, len(sub(all[q].p, P2)));
}

// Minimal PNG writer (8-bit RGB, no compression, no library needed). It writes the whole
// image as one PNG chunk, which limits it to about 2 GB of pixels (main checks this).
static unsigned crc_tab[256];
static unsigned crc32(const unsigned char *d, size_t n, unsigned c) { c = ~c; for (size_t i = 0; i < n; i++) c = crc_tab[(c ^ d[i]) & 255] ^ (c >> 8); return ~c; }
static void put32(std::vector<unsigned char> &b, unsigned x) { b.push_back((unsigned char)(x >> 24)); b.push_back((unsigned char)(x >> 16)); b.push_back((unsigned char)(x >> 8)); b.push_back((unsigned char)x); }
static void chunk(FILE *f, const char *tag, const std::vector<unsigned char> &data) {
    std::vector<unsigned char> b; put32(b, (unsigned)data.size()); fwrite(b.data(), 1, 4, f);
    std::vector<unsigned char> body(tag, tag + 4); body.insert(body.end(), data.begin(), data.end());
    fwrite(body.data(), 1, body.size(), f);
    b.clear(); put32(b, crc32(body.data(), body.size(), 0)); fwrite(b.data(), 1, 4, f);
}
static bool write_png(const char *fn, const unsigned char *rgb, int W, int H) {
    for (unsigned n = 0; n < 256; n++) { unsigned c = n; for (int k = 0; k < 8; k++) c = c & 1 ? 0xEDB88320u ^ (c >> 1) : c >> 1; crc_tab[n] = c; }
    std::vector<unsigned char> raw; raw.reserve((size_t)H * ((size_t)W * 3 + 1));
    for (int y = 0; y < H; y++) { raw.push_back(0); raw.insert(raw.end(), rgb + (size_t)y * W * 3, rgb + (size_t)(y + 1) * W * 3); }
    std::vector<unsigned char> z; z.push_back(0x78); z.push_back(0x01);          // zlib header, then "stored" blocks
    unsigned a = 1, b = 0; for (unsigned char c : raw) { a = (a + c) % 65521; b = (b + a) % 65521; }
    for (size_t pos = 0; pos < raw.size();) {
        size_t n = std::min<size_t>(65535, raw.size() - pos);
        z.push_back(pos + n == raw.size()); z.push_back((unsigned char)(n & 255)); z.push_back((unsigned char)(n >> 8)); z.push_back((unsigned char)(~n & 255)); z.push_back((unsigned char)((~n >> 8) & 255));
        z.insert(z.end(), raw.begin() + pos, raw.begin() + pos + n); pos += n;
    }
    put32(z, (b << 16) | a);
    FILE *f = fopen(fn, "wb"); if (!f) { perror(fn); return false; }
    const unsigned char sig[8] = {137, 80, 78, 71, 13, 10, 26, 10}; fwrite(sig, 1, 8, f);
    std::vector<unsigned char> ih; put32(ih, (unsigned)W); put32(ih, (unsigned)H); ih.push_back(8); ih.push_back(2); ih.push_back(0); ih.push_back(0); ih.push_back(0);
    chunk(f, "IHDR", ih); chunk(f, "IDAT", z); chunk(f, "IEND", {});
    return fclose(f) == 0;
}

// .png when the name ends in .png, otherwise a binary .ppm
static bool write_image(const char *fn, const unsigned char *rgb, int W, int H) {
    size_t L = strlen(fn);
    if (L > 4 && !strcmp(fn + L - 4, ".png")) return write_png(fn, rgb, W, H);
    FILE *f = fopen(fn, "wb"); if (!f) { perror(fn); return false; }
    fprintf(f, "P6\n%d %d\n255\n", W, H); fwrite(rgb, 1, (size_t)W * (size_t)H * 3, f);
    return fclose(f) == 0;
}

// =====================================================================================
//  SECTION M - THE JOB QUEUE
//  A job is a band of rows y0 .. y1-1. Workers (SECTION N; one per server) take a job,
//  have their server render it, and hand in the pixels. Everything here is guarded by one
//  lock, because each worker runs on its own thread.
// =====================================================================================
struct Job { int y0, y1; };

struct Worker {                      // one per server
    std::string name;                // "host:port"
    int threads = 0;                 // as reported by the server
    long jobs = 0, rows = 0;         // what it delivered
    double busy = 0;                 // seconds it spent on that
    int connections = 0;             // times it was connected (more than 1: it was lost and came back)
    std::string trouble;             // what is wrong with it right now, if anything
};

static std::mutex g_lock;
static std::condition_variable g_wake;
static std::deque<Job> g_pending;                  // jobs nobody has taken yet, top of the image first
static int g_in_flight = 0;                        // jobs taken and not yet delivered
static int g_connected = 0;                        // servers that are connected and working right now
static int g_untried = 0;                          // servers whose first connection attempt has not ended yet
static int g_workers = 0;                          // servers the client has not given up (see remote_worker)
static bool g_said_waiting = false;                // "no server is connected" has been said for this outage
static int g_rows_done = 0;
static std::vector<unsigned char> g_image;         // the finished picture, 3 bytes per pixel
static std::chrono::steady_clock::time_point g_start, g_last_report;
static unsigned long long g_fingerprint;           // render_fingerprint() of this program

static double seconds_since(std::chrono::steady_clock::time_point t0) {
    return std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
}

static bool image_complete() { return g_pending.empty() && g_in_flight == 0; }     // (call with g_lock held)

// Takes the next job. When the queue is empty but other workers still hold jobs, this
// waits: one of them may fail, and then its job comes back. Returns false when the whole
// image has been delivered.
static bool take_job(Job *job) {
    std::unique_lock<std::mutex> lock(g_lock);
    g_wake.wait(lock, [] { return image_complete() || !g_pending.empty(); });
    if (g_pending.empty()) return false;
    *job = g_pending.front(); g_pending.pop_front(); g_in_flight++;
    return true;
}

// A worker could not finish its job: back to the front of the queue with it.
static void return_job(Job job) {
    std::lock_guard<std::mutex> lock(g_lock);
    g_pending.push_front(job); g_in_flight--;
    g_wake.notify_all();
}

// A worker delivers the pixels of its job: (y1 - y0) * IMG_W * 3 bytes.
static void deliver_job(Worker *w, Job job, const unsigned char *pixels, double took) {
    std::lock_guard<std::mutex> lock(g_lock);
    size_t row = (size_t)IMG_W * 3;
    memcpy(g_image.data() + (size_t)job.y0 * row, pixels, (size_t)(job.y1 - job.y0) * row);
    w->jobs++; w->rows += job.y1 - job.y0; w->busy += took;
    g_rows_done += job.y1 - job.y0; g_in_flight--;
    bool finished = image_complete();
    if (finished) g_wake.notify_all();                         // wake everybody who waits for work, or for the end
    if (finished || seconds_since(g_last_report) >= 1.0) {     // progress, at most once a second
        fprintf(stderr, "rows %d/%d  %5.1f%%  %.0f s\n", g_rows_done, IMG_H, 100.0 * g_rows_done / IMG_H, seconds_since(g_start));
        fflush(stderr); g_last_report = std::chrono::steady_clock::now();
    }
}

// A server got connected (trouble empty) or is in trouble (trouble says which).
// was_connected: it was connected until now. first_attempt: cleared here, to keep count
// of the servers that have not had their first try yet.
static void server_state(Worker *w, const std::string &trouble, bool was_connected, bool *first_attempt, int threads = 0) {
    std::lock_guard<std::mutex> lock(g_lock);
    w->trouble = trouble;
    if (trouble.empty()) { w->threads = threads; w->connections++; g_connected++; g_said_waiting = false; }
    else if (was_connected) g_connected--;
    if (*first_attempt) { *first_attempt = false; g_untried--; }
    g_wake.notify_all();
}

// Says, once per outage, that the client is without any server and waiting for one.
static void say_if_waiting() {
    std::lock_guard<std::mutex> lock(g_lock);
    if (g_connected > 0 || g_untried > 0 || g_said_waiting || image_complete()) return;
    fprintf(stderr, "no server is connected: waiting for one to come online (%d of %d rows done; Ctrl-C gives up)\n", g_rows_done, IMG_H);
    g_said_waiting = true;
}

// =====================================================================================
//  SECTION N - WORKERS
// =====================================================================================

// The text of a server's ERR message, made safe to print (it comes from the network).
static std::string words(const std::vector<unsigned char> &msg) {
    std::string text(msg.begin(), msg.end());
    for (char &c : text) if (c < 32 || c > 126) c = '?';
    return text;
}

// Waits for a server's answer, skipping the heartbeats it sends while it is busy.
// False = the connection broke or the server stayed silent for `timeout` seconds.
static bool recv_reply(sock_t s, char tag[5], std::vector<unsigned char> &msg, size_t max_len, int timeout) {
    do { if (!recv_msg(s, tag, msg, max_len, timeout)) return false; } while (!strcmp(tag, "PING"));
    return true;
}

enum class Outcome { finished, try_again, give_up };   // (a scoped enum: system headers define macros with names like TRY_AGAIN)

// One connection to a render server, from connecting to the end of the image or to
// trouble: sends the scene, then keeps the server supplied with jobs. (See the top of
// net.h for the conversation.) Returns finished when the image is complete. Otherwise
// *why says what went wrong, and the result says whether it may pass (try_again: cannot
// be reached, connection lost) or will not (give_up: another version of the program,
// another fingerprint, a refused scene). *detail gets what else there is to tell.
static Outcome serve(Worker *me, const std::string &host, int port, const std::string &scene, bool *first_attempt, std::string *why, std::string *detail) {
    const char *name = me->name.c_str();
    std::string err; char tag[5]; std::vector<unsigned char> msg;
    sock_t s = tcp_connect(host.c_str(), port, CONNECT_SECONDS, &err);
    if (s == BAD_SOCK) { *why = "cannot connect (" + err + ")"; return Outcome::try_again; }

    // ---- greeting, then the scene
    Outcome end = Outcome::try_again; int threads = 0;
    if (!recv_reply(s, tag, msg, 64, CONNECT_SECONDS) || strcmp(tag, "HELO") || msg.size() < 8) *why = "does not answer like a render server";
    else if (get_u32(msg.data()) != PROTOCOL_VERSION || msg.size() != 16) { *why = "is another version of the program (rebuild client and server from the same source)"; end = Outcome::give_up; }
    else if (get_u64(msg.data() + 8) != g_fingerprint && !ALLOW_MIXED) { *why = "calculates differently: fingerprint " + hex64(get_u64(msg.data() + 8)); end = Outcome::give_up; }
    else {
        if (get_u64(msg.data() + 8) != g_fingerprint && me->connections == 0) fprintf(stderr, "%s: calculates differently (fingerprint %s); used anyway because of mixed=1\n", name, hex64(get_u64(msg.data() + 8)).c_str());
        threads = (int)get_u32(msg.data() + 4);
        if (!send_text(s, "SCNE", scene) || !recv_reply(s, tag, msg, 1024, REPLY_TIMEOUT)) *why = "connection lost";
        else if (!strcmp(tag, "ERR ")) { *why = "refused the scene: " + words(msg); end = Outcome::give_up; }
        else if (strcmp(tag, "OK  ")) *why = "does not answer like a render server";
    }
    if (!why->empty()) { net_close(s); return end; }
    fprintf(stderr, "%s: %s, %d thread%s\n", name, me->connections ? "back" : "ready", threads, threads == 1 ? "" : "s");
    server_state(me, "", false, first_attempt, threads);

    // ---- one job after another
    Job job; end = Outcome::finished;
    while (take_job(&job)) {
        std::chrono::steady_clock::time_point t0 = std::chrono::steady_clock::now();
        size_t bytes = (size_t)(job.y1 - job.y0) * (size_t)IMG_W * 3;
        unsigned char rows[8]; put_u32(rows, (unsigned)job.y0); put_u32(rows + 4, (unsigned)job.y1);
        if (!send_msg(s, "JOB ", rows, sizeof rows) || !recv_reply(s, tag, msg, 8 + bytes, REPLY_TIMEOUT)) { *why = "connection lost or no sign of life"; end = Outcome::try_again; }
        else if (!strcmp(tag, "ERR ")) { *why = "refused a job: " + words(msg); end = Outcome::give_up; }
        else if (strcmp(tag, "ROWS") || msg.size() != 8 + bytes || memcmp(msg.data(), rows, 8)) { *why = "sent something that is not the band we asked for"; end = Outcome::give_up; }
        if (end != Outcome::finished) {
            return_job(job);
            *detail = job.y1 - job.y0 == 1 ? "; row " + std::to_string(job.y0) + " goes back in the queue"
                                           : "; rows " + std::to_string(job.y0) + "-" + std::to_string(job.y1 - 1) + " go back in the queue";
            break;
        }
        deliver_job(me, job, msg.data() + 8, seconds_since(t0));
    }
    if (end == Outcome::finished) send_msg(s, "BYE ", NULL, 0);
    net_close(s);
    if (end == Outcome::finished) { std::lock_guard<std::mutex> lock(g_lock); g_connected--; }
    else server_state(me, *why, true, first_attempt);
    return end;
}

// One render server as a worker, for the whole render. If the server cannot be reached,
// or is lost on the way, this keeps trying every RETRY_SECONDS to get it (back), for as
// long as it takes: a machine that was restarted, or cut off for a while, or started
// late, is given work again. An outage is reported once, not at every attempt.
// A server is given up only when waiting cannot help: it is another version of the
// program, calculates differently, or does not keep to the conversation.
static void remote_worker(Worker *me, std::string host, int port, const std::string &scene) {
    struct Leaving { ~Leaving() { std::lock_guard<std::mutex> lock(g_lock); g_workers--; g_wake.notify_all(); } } leaving;   // main must know when nobody is left
    const char *name = me->name.c_str();
    bool first_attempt = true, reported = false;
    for (;;) {
        std::string why, detail; int connections = me->connections;
        Outcome end = serve(me, host, port, scene, &first_attempt, &why, &detail);
        if (end == Outcome::finished) return;
        if (me->connections == connections) server_state(me, why, false, &first_attempt);   // it did not even get connected
        else reported = false;                                                              // it worked for a while: this is a new outage
        { std::lock_guard<std::mutex> lock(g_lock); if (image_complete()) return; }         // the render ended meanwhile: nothing left to say or to retry
        bool again = end == Outcome::try_again;
        if (!reported) {
            if (!why.compare(0, 22, "calculates differently"))
                fprintf(stderr, "%s: not used, it %s. Rebuild it from the same source as this client with the\n"
                                "    command README.md gives for its platform (or use it anyway with mixed=1).\n", name, why.c_str());
            else fprintf(stderr, "%s: %s%s%s\n", name, why.c_str(), detail.c_str(), again ? ("; trying again every " + std::to_string(RETRY_SECONDS) + " s").c_str() : "");
            reported = true;
        }
        if (!again) return;
        say_if_waiting();
        std::unique_lock<std::mutex> lock(g_lock);             // wait, but not past the end of the render
        if (g_wake.wait_for(lock, std::chrono::seconds(RETRY_SECONDS), [] { return image_complete(); })) return;
    }
}

// =====================================================================================
//  SECTION O - MAIN
// =====================================================================================
int main(int argc, char **argv) {
    // ---- read  name=value  arguments: first the options of SECTION K, then the
    //      parameters of renderer.h (SECTION A) by way of its table
    for (int i = 1; i < argc; i++) {
        char *eq = strchr(argv[i], '='); if (!eq) { fprintf(stderr, "ignored '%s' (use name=value)\n", argv[i]); continue; }
        std::string k(argv[i], eq); const char *val = eq + 1;
        if (k == "out") OUT_FILE = val;
        else if (k == "servers") { if (!SERVERS.empty()) SERVERS += ","; SERVERS += val; }
        else if (k == "rows") ROWS_PER_JOB = atoi(val);
        else if (k == "local" || k == "threads") fprintf(stderr, "ignored '%s': the client does not render (a server has its own threads= option)\n", k.c_str());
        else if (k == "timeout") REPLY_TIMEOUT = atoi(val);
        else if (k == "retry") RETRY_SECONDS = atoi(val);
        else if (k == "mixed") ALLOW_MIXED = atoi(val);
        else if (k == "pockets") POCKETS = atoi(val);
        else if (k == "help") HELP = atoi(val);
        else {                                                         // a parameter of the renderer: a number
            double x;
            if (!parse_number(val, &x)) { fprintf(stderr, "'%s' is not a number (parameter %s)\n", val, k.c_str()); return 1; }
            if (k == "headlamp") LAMP_SET = !(x != 0);                 // headlamp=1: put the lamp at the camera
            else if (set_param(k.c_str(), x) < 0) fprintf(stderr, "unknown parameter '%s' (see SECTION A of renderer.h and SECTION K of client.cpp)\n", k.c_str());
        }
    }
    if (HELP) {
        printf("image   w=%d h=%d aa=%d out=%s\n", IMG_W, IMG_H, AA, OUT_FILE);
        printf("camera  cx=%g cy=%g cz=%g  lx=%g ly=%g lz=%g  fov=%g\n", CAM.x, CAM.y, CAM.z, LOOK.x, LOOK.y, LOOK.z, FOV);
        printf("masses  m1=%g m2=%g  a=%g e=%g phase=%g incl=%g\n", M1, M2, ORBIT_A, ORBIT_E, ORBIT_PHASE, ORBIT_INCL);
        printf("mixing  wa=%g wb=%g lapse=%g lens=%g\n", W_MASS_POW, W_DIST_POW, LAPSE, LENS);
        printf("fractal pn=%g sa=%g bs=%g sb=%g minr2=%g maxit=%d bail=%g\n", BULB_POWER, BULB_SIZE, BOX_SCALE, BOX_SIZE, BOX_MINR2, MAX_ITER, BAILOUT);
        printf("quality epsw=%g fud=%g steps=%d refl=%d\n", SURF_EPS, STEP_SAFETY, MAX_STEPS, REFLECT);
        printf("light   sx=%g sy=%g sz=%g suni=%g  px=%g py=%g pz=%g lampi=%g (headlamp=1 puts it at the camera)  ambi=%g expo=%g\n",
               SUN_DIR.x, SUN_DIR.y, SUN_DIR.z, SUN_POWER, LAMP_POS.x, LAMP_POS.y, LAMP_POS.z, LAMP_POWER, AMBIENT, EXPOSURE);
        printf("network servers=%s  rows=%d timeout=%d retry=%d mixed=%d\n", SERVERS.empty() ? "(none given yet: required)" : SERVERS.c_str(),
               ROWS_PER_JOB, REPLY_TIMEOUT, RETRY_SECONDS, ALLOW_MIXED);
        printf("other   pockets=1 lists camera positions; every parameter is explained in SECTION A of renderer.h,\n"
               "        the network options in SECTION K of client.cpp\n");
        return 0;
    }
    const char *bad = check_params();
    if (!bad && REPLY_TIMEOUT < 5) bad = "timeout must be at least 5 (seconds)";
    if (!bad && (RETRY_SECONDS < 1 || RETRY_SECONDS > 86400)) bad = "retry must be between 1 and 86400 (seconds)";
    size_t name_len = strlen(OUT_FILE);
    if (!bad && name_len > 4 && !strcmp(OUT_FILE + name_len - 4, ".png") && (double)IMG_W * IMG_H * 3 > 2.0e9)
        bad = "an image this large does not fit in the simple PNG writer; use a .ppm file name";
    if (bad) { fprintf(stderr, "%s\n", bad); return 1; }

    // ---- the workers: one per server named in servers=
    std::vector<Worker> workers; std::vector<std::string> hosts; std::vector<int> ports;
    for (size_t pos = 0; pos <= SERVERS.size();) {
        size_t end = SERVERS.find(',', pos); if (end == std::string::npos) end = SERVERS.size();
        std::string host = SERVERS.substr(pos, end - pos); pos = end + 1;
        int port = DEFAULT_PORT;
        size_t colon = host.rfind(':');
        if (colon != std::string::npos) { port = atoi(host.c_str() + colon + 1); host.erase(colon); }
        while (!host.empty() && host[0] == ' ') host.erase(0, 1);
        while (!host.empty() && host[host.size() - 1] == ' ') host.erase(host.size() - 1);
        if (host.empty()) continue;
        if (port < 1 || port > 65535) { fprintf(stderr, "bad port in servers= near '%s'\n", host.c_str()); return 1; }
        Worker w; w.name = host + ":" + std::to_string(port);
        workers.push_back(w); hosts.push_back(host); ports.push_back(port);
    }
    const size_t n_servers = workers.size();
    if (n_servers == 0 && !POCKETS) {
        fprintf(stderr, "no servers given. The client does not render: start ./server on the machines that should, and\n"
                        "name them with  servers=host[:port],host[:port],...   (./client help=1 lists all options)\n");
        return 1;
    }

    check_arithmetic();                            // warns if this build does not calculate like the others
    setup_scene();
    fprintf(stderr, "Mandelbulb (mass 1) at %.3f %.3f %.3f   Mandelbox/globe (mass 2) at %.3f %.3f %.3f\n", P1.x, P1.y, P1.z, P2.x, P2.y, P2.z);
    if (POCKETS) { find_pockets(); return 0; }
    fprintf(stderr, "camera clearance de=%.4f   %dx%d, %d rays per pixel\n", map(CAM).de, IMG_W, IMG_H, AA * AA);

    // ---- cut the image into jobs
    const int W = IMG_W, H = IMG_H;
    int most = (int)(MAX_BAND_BYTES / ((size_t)W * 3));               // rows that fit in one message
    int rows = ROWS_PER_JOB < 1 ? 1 : (ROWS_PER_JOB > most ? most : ROWS_PER_JOB);
    for (int y = 0; y < H; y += rows) { Job job = {y, y + rows < H ? y + rows : H}; g_pending.push_back(job); }
    g_image.assign((size_t)W * (size_t)H * 3, 0);

    // ---- the number every server must share with this program (taking it uses the
    //      renderer for two tiny test scenes: put the scene back afterwards)
    const std::string scene = scene_to_text();
    g_fingerprint = render_fingerprint();
    scene_from_text(scene);
    fprintf(stderr, "fingerprint %s\n", hex64(g_fingerprint).c_str());

    // ---- render: a thread per server keeps that server supplied with jobs
    if (!net_start()) { fprintf(stderr, "cannot start networking\n"); return 1; }
    g_untried = g_workers = (int)n_servers;
    g_start = g_last_report = std::chrono::steady_clock::now();
    std::vector<std::thread> threads;
    for (size_t i = 0; i < n_servers; i++) threads.emplace_back(remote_worker, &workers[i], hosts[i], ports[i], std::cref(scene));

    // ---- wait for the last band (or for every server to have been given up), then say
    //      who did what
    bool complete;
    {
        std::unique_lock<std::mutex> lock(g_lock);
        g_wake.wait(lock, [] { return image_complete() || g_workers == 0; });
        complete = image_complete();
        if (complete) fprintf(stderr, "rendered in %.1f s\n", seconds_since(g_start));
        for (const Worker &w : workers) {
            if (w.jobs == 0) fprintf(stderr, "  %-24s nothing (%s)\n", w.name.c_str(), !w.trouble.empty() ? w.trouble.c_str() :
                                     w.connections ? "the image was finished before it was needed" : "it had not answered yet when the image was finished");
            else {
                fprintf(stderr, "  %-24s %6ld rows in %5ld jobs, %7.1f s", w.name.c_str(), w.rows, w.jobs, w.busy);
                if (w.connections > 1) fprintf(stderr, ", connected %d times", w.connections);
                if (!w.trouble.empty()) fprintf(stderr, "   at the end: %s", w.trouble.c_str());
                fprintf(stderr, "\n");
            }
        }
        if (!complete) fprintf(stderr, "no usable server is left: %d of %d rows were rendered, no image was written\n", g_rows_done, H);
    }
    if (!complete) { for (std::thread &t : threads) t.join(); return 1; }

    // ---- write
    bool written = write_image(OUT_FILE, g_image.data(), W, H);
    if (written) fprintf(stderr, "wrote %s\n", OUT_FILE); else fprintf(stderr, "could not write %s\n", OUT_FILE);
    for (std::thread &t : threads) t.join();       // (a worker may still be in the middle of an attempt to reach a server)
    return written ? 0 : 1;
}

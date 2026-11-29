// =====================================================================================
//  net.h
//
//  The networking shared by server.cpp and client.cpp: plain TCP sockets, written once
//  for the BSD socket interface (Linux, macOS) and for Winsock (Windows), plus the few
//  lines that define what the two programs say to each other.
//
//  THE CONVERSATION (one TCP connection per client/server pair)
//
//      server                               client
//        |  <------------- connects -----------  |
//        |  HELO  version, threads, fingerprint ->  |      (render_fingerprint() of renderer.h)
//        |  <-----  SCNE  all parameters as text |      (scene_to_text() of renderer.h)
//        |  OK    (or ERR + reason)  --------->  |
//        |  <-----------------  JOB   y0, y1     |  -+
//        |  PING  every 2 s while rendering -->  |   |  repeated until the image
//        |  ROWS  y0, y1, finished pixels ---->  |  -+  is complete
//        |  <-----------------  BYE              |
//
//  A server never asks for work in so many words: delivering ROWS is how it says "I am
//  free, give me the next band". The client answers with another JOB as long as there
//  are bands left.
//
//  The fingerprint is a number that two builds share only if they calculate alike and
//  were made from the same renderer.h. A client compares it with its own and does not
//  use a server that differs, because that server's pixels could differ too.
//
//  The PING is a heartbeat. A band can take a long time, so silence alone does not tell
//  the client whether a server is busy or has died (power cut, sleeping laptop, pulled
//  cable). With a heartbeat it does: after `timeout` seconds without a single byte the
//  client gives the band to another server.
//
//  EVERY MESSAGE has the same frame:
//      4 bytes   tag, ASCII: "HELO" "SCNE" "OK  " "ERR " "JOB " "PING" "ROWS" "BYE "
//      4 bytes   length of the payload, big-endian
//      n bytes   payload
//  Numbers inside payloads are 32-bit big-endian (the fingerprint: 64-bit). Pixels are 3
//  bytes each, R G B.
//
//  There is no encryption and no password. Run servers on a network you trust.
// =====================================================================================
#ifndef SHPBR_NET_H
#define SHPBR_NET_H

#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#ifdef _WIN32
  #ifndef WIN32_LEAN_AND_MEAN
  #define WIN32_LEAN_AND_MEAN            // keep <windows.h> small
  #endif
  #ifndef NOMINMAX
  #define NOMINMAX                       // ... and stop it from defining min() and max() macros
  #endif
  #include <winsock2.h>
  #include <ws2tcpip.h>
  #ifdef _MSC_VER
  #pragma comment(lib, "ws2_32.lib")     // Visual C++: link Winsock without a linker option
  #endif
  typedef SOCKET sock_t;
  static const sock_t BAD_SOCK = INVALID_SOCKET;
#else
  #include <sys/types.h>
  #include <sys/socket.h>
  #include <sys/select.h>
  #include <sys/time.h>
  #include <netinet/in.h>
  #include <netinet/tcp.h>
  #include <netdb.h>
  #include <unistd.h>
  #include <fcntl.h>
  #include <cerrno>
  #include <csignal>
  typedef int sock_t;
  static const sock_t BAD_SOCK = -1;
#endif

// ---- shared constants ----------------------------------------------------------------
static const unsigned PROTOCOL_VERSION = 2;          // change when the conversation above changes
static const int      DEFAULT_PORT     = 9527;
static const int      HEARTBEAT_SECONDS = 2;         // a busy server sends PING this often
static const int      CONNECT_SECONDS  = 5;          // how long the client waits for a server to pick up
static const size_t   MAX_REQUEST      = 64 * 1024;  // largest message a server accepts from a client
static const size_t   MAX_BAND_BYTES   = (size_t)256 << 20;   // largest band of pixels in one job (256 MB)

// ---- start-up, errors, closing -------------------------------------------------------
// Call once at the start of main(). Returns false if the system has no usable sockets.
static inline bool net_start() {
#ifdef _WIN32
    WSADATA wsa; return WSAStartup(MAKEWORD(2, 2), &wsa) == 0;
#else
    signal(SIGPIPE, SIG_IGN);      // writing to a connection the other side closed must fail, not kill us
    return true;
#endif
}

static inline std::string net_error_text(int code) {
#ifdef _WIN32
    char text[300] = "";               // ask Windows for the words that go with the number
    FormatMessageA(FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, NULL, (DWORD)code, 0, text, (DWORD)sizeof text, NULL);
    size_t n = strlen(text); while (n > 0 && (text[n - 1] == '\n' || text[n - 1] == '\r' || text[n - 1] == ' ' || text[n - 1] == '.')) text[--n] = 0;
    if (n == 0) snprintf(text, sizeof text, "Winsock error %d", code);
    return text;
#else
    return strerror(code);
#endif
}
static inline int net_last_error() {
#ifdef _WIN32
    return WSAGetLastError();
#else
    return errno;
#endif
}
static inline std::string net_error() { return net_error_text(net_last_error()); }

static inline void net_close(sock_t s) {
#ifdef _WIN32
    closesocket(s);
#else
    close(s);
#endif
}

static inline bool net_interrupted() {      // a call was cut short by a signal and should simply be repeated
#ifdef _WIN32
    return false;
#else
    return errno == EINTR;
#endif
}

// ---- sending and receiving exact numbers of bytes ------------------------------------
// Waits until s has something to read. 1 = it has, 0 = nothing arrived within `seconds`,
// -1 = error. seconds <= 0 waits for ever.
static inline int wait_readable(sock_t s, int seconds) {
    for (;;) {
        fd_set rd; FD_ZERO(&rd); FD_SET(s, &rd);
        struct timeval tv; tv.tv_sec = seconds; tv.tv_usec = 0;
        int r = select((int)s + 1, &rd, NULL, NULL, seconds > 0 ? &tv : NULL);   // (Winsock ignores the first argument)
        if (r < 0 && net_interrupted()) continue;
        return r < 0 ? -1 : (r > 0 ? 1 : 0);
    }
}

static inline bool send_all(sock_t s, const unsigned char *data, size_t len) {
    while (len > 0) {
        int piece = len > 65536 ? 65536 : (int)len;
        int n = (int)send(s, (const char *)data, piece, 0);
        if (n < 0 && net_interrupted()) continue;
        if (n <= 0) return false;
        data += n; len -= (size_t)n;
    }
    return true;
}

// timeout: give up after this many seconds without a single new byte (<= 0: never).
static inline bool recv_all(sock_t s, unsigned char *data, size_t len, int timeout) {
    while (len > 0) {
        if (timeout > 0 && wait_readable(s, timeout) != 1) return false;
        int piece = len > 65536 ? 65536 : (int)len;
        int n = (int)recv(s, (char *)data, piece, 0);
        if (n < 0 && net_interrupted()) continue;
        if (n <= 0) return false;                  // 0 = the other side closed the connection
        data += n; len -= (size_t)n;
    }
    return true;
}

// ---- messages --------------------------------------------------------------------------
static inline void put_u32(unsigned char *p, unsigned x) {
    p[0] = (unsigned char)(x >> 24); p[1] = (unsigned char)(x >> 16); p[2] = (unsigned char)(x >> 8); p[3] = (unsigned char)x;
}
static inline unsigned get_u32(const unsigned char *p) {
    return ((unsigned)p[0] << 24) | ((unsigned)p[1] << 16) | ((unsigned)p[2] << 8) | (unsigned)p[3];
}
static inline void put_u64(unsigned char *p, unsigned long long x) { put_u32(p, (unsigned)(x >> 32)); put_u32(p + 4, (unsigned)(x & 0xffffffffu)); }
static inline unsigned long long get_u64(const unsigned char *p) { return ((unsigned long long)get_u32(p) << 32) | get_u32(p + 4); }

// tag is exactly 4 characters. Frame and payload leave in one piece, so that small
// messages are not held back by the system waiting for more to send.
static inline bool send_msg(sock_t s, const char *tag, const unsigned char *payload, size_t len) {
    std::vector<unsigned char> frame(8 + len);
    memcpy(frame.data(), tag, 4); put_u32(frame.data() + 4, (unsigned)len);
    if (len) memcpy(frame.data() + 8, payload, len);
    return send_all(s, frame.data(), frame.size());
}
static inline bool send_text(sock_t s, const char *tag, const std::string &text) {
    return send_msg(s, tag, (const unsigned char *)text.data(), text.size());
}

// Receives one message. tag gets 4 characters and a terminating zero. A payload longer
// than max_len is refused (returns false) before any memory is set aside for it: a
// program on the network must not be able to make us allocate 4 GB with eight bytes.
static inline bool recv_msg(sock_t s, char tag[5], std::vector<unsigned char> &payload, size_t max_len, int timeout) {
    unsigned char head[8];
    if (!recv_all(s, head, 8, timeout)) return false;
    memcpy(tag, head, 4); tag[4] = 0;
    size_t len = get_u32(head + 4);
    if (len > max_len) return false;
    payload.resize(len);
    return len == 0 || recv_all(s, payload.data(), len, timeout);
}

// ---- connections -----------------------------------------------------------------------
static inline void set_blocking(sock_t s, bool blocking) {
#ifdef _WIN32
    u_long off = blocking ? 0 : 1; ioctlsocket(s, FIONBIO, &off);
#else
    int flags = fcntl(s, F_GETFL, 0);
    if (flags >= 0) fcntl(s, F_SETFL, blocking ? (flags & ~O_NONBLOCK) : (flags | O_NONBLOCK));
#endif
}

// For an established connection: send small messages at once (the programs take turns
// talking, so there is nothing to gain from batching), and let the system notice, after
// its own long timeout, a peer that vanished without closing.
static inline void tune_connection(sock_t s) {
    int on = 1;
    setsockopt(s, IPPROTO_TCP, TCP_NODELAY, (const char *)&on, sizeof on);
    setsockopt(s, SOL_SOCKET, SO_KEEPALIVE, (const char *)&on, sizeof on);
}

static inline struct addrinfo *resolve(const char *host, int port, bool for_listening) {
    char service[16]; snprintf(service, sizeof service, "%d", port);
    struct addrinfo hints; memset(&hints, 0, sizeof hints);
    hints.ai_family = AF_INET; hints.ai_socktype = SOCK_STREAM; hints.ai_protocol = IPPROTO_TCP;   // IPv4
    if (for_listening) hints.ai_flags = AI_PASSIVE;
    struct addrinfo *list = NULL;
    if (getaddrinfo(host && *host ? host : NULL, service, &hints, &list) != 0) return NULL;
    return list;
}

// Opens a listening socket on `port`. address: "" = every network interface of this
// machine, "127.0.0.1" = only programs on this machine, or the address of one interface.
static inline sock_t tcp_listen(const char *address, int port, std::string *err) {
    struct addrinfo *list = resolve(address, port, true);
    if (!list) { *err = "cannot understand the address to listen on"; return BAD_SOCK; }
    sock_t s = socket(list->ai_family, list->ai_socktype, list->ai_protocol);
    if (s == BAD_SOCK) { *err = net_error(); freeaddrinfo(list); return BAD_SOCK; }
#ifndef _WIN32
    int on = 1; setsockopt(s, SOL_SOCKET, SO_REUSEADDR, (const char *)&on, sizeof on);   // allow restarting the server at once
#endif
    if (bind(s, list->ai_addr, (socklen_t)list->ai_addrlen) != 0 || listen(s, 16) != 0) {
        *err = net_error(); net_close(s); s = BAD_SOCK;
    }
    freeaddrinfo(list);
    return s;
}

// Connects to host:port, waiting at most `timeout` seconds per address. The wait is done
// with a non-blocking socket because the system's own patience with a machine that is
// switched off can be minutes.
static inline sock_t tcp_connect(const char *host, int port, int timeout, std::string *err) {
    struct addrinfo *list = resolve(host, port, false);
    if (!list) { *err = "unknown host"; return BAD_SOCK; }
    sock_t s = BAD_SOCK;
    for (struct addrinfo *a = list; a; a = a->ai_next) {
        s = socket(a->ai_family, a->ai_socktype, a->ai_protocol);
        if (s == BAD_SOCK) { *err = net_error(); continue; }
        set_blocking(s, false);
        bool ok = connect(s, a->ai_addr, (socklen_t)a->ai_addrlen) == 0;
        if (!ok) {
            int code = net_last_error();
#ifdef _WIN32
            bool pending = code == WSAEWOULDBLOCK;
#else
            bool pending = code == EINPROGRESS || code == EINTR;
#endif
            if (!pending) *err = net_error_text(code);
            else {
                // the outcome shows up as "writable" (connected, or failed on Linux/macOS) or as "exceptional" (failed on Windows)
                fd_set wr, ex; FD_ZERO(&wr); FD_SET(s, &wr); FD_ZERO(&ex); FD_SET(s, &ex);
                struct timeval tv; tv.tv_sec = timeout; tv.tv_usec = 0;
                int r = select((int)s + 1, NULL, &wr, &ex, &tv);
                if (r == 0) *err = "no answer";
                else if (r < 0) *err = net_error();
                else {
                    int soerr = 0; socklen_t sl = (socklen_t)sizeof soerr;
                    if (getsockopt(s, SOL_SOCKET, SO_ERROR, (char *)&soerr, &sl) != 0) soerr = net_last_error();
                    if (soerr == 0) ok = true; else *err = net_error_text(soerr);
                }
            }
        }
        if (ok) { set_blocking(s, true); tune_connection(s); break; }
        net_close(s); s = BAD_SOCK;
    }
    freeaddrinfo(list);
    return s;
}

// "address:port" of the other end of a connection, for log lines.
static inline std::string peer_name(sock_t s) {
    struct sockaddr_storage addr; socklen_t len = (socklen_t)sizeof addr;
    char host[64] = "?", service[16] = "?";
    if (getpeername(s, (struct sockaddr *)&addr, &len) == 0)
        getnameinfo((struct sockaddr *)&addr, len, host, sizeof host, service, sizeof service, NI_NUMERICHOST | NI_NUMERICSERV);
    return std::string(host) + ":" + service;
}

#endif // SHPBR_NET_H

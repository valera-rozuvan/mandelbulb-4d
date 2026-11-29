#ifndef PARAMS_HPP
#define PARAMS_HPP

#include <string>
#include <vector>

// The parameters of the external renderer, and its command line.
//
// The renderer is started through its client, a command line program that
// takes its settings as "name=value" arguments. Everything the user
// interface knows about the settings of the picture (names, defaults, limits,
// help texts) is in the table in params.cpp; the rest of the program is
// generic. To follow a change in the renderer, edit that table.
//
// The client renders nothing itself. Which render servers do the work is not
// a setting of the picture; it is the "servers=" argument, made from a list
// of ServerEntry.

enum ParamType {
  PARAM_INT,     // one whole number
  PARAM_DOUBLE,  // one number
  PARAM_BOOL,    // 0 or 1, shown as a checkbox
  PARAM_VEC3     // three numbers with three separate argument names
};

struct ParamDef {
  const char* group;    // heading the parameter is listed under
  ParamType type;
  const char* label;    // text shown next to the widget
  const char* keys[3];  // argument name(s); only PARAM_VEC3 uses all three
  double def[3];        // default value(s) of the renderer
  double min;           // allowed range; min == max means "no limit"
  double max;
  float speed;          // how fast the value changes while dragging
  const char* help;     // tooltip
};

int paramCount(void);
const ParamDef& paramDef(int index);

// Index of the parameter that owns argument name `key`, or -1. `component`
// (may be NULL) receives which of the parameter's values it is.
int findParam(const char* key, int* component);

struct ParamValue {
  double v[3];
};

class ParamValues {
  private:
    std::vector<ParamValue> values;

  public:
    ParamValues(void);

    double* at(int index);
    const double* at(int index) const;

    // Value of the parameter with argument name `key`.
    double get(const char* key) const;
    void set(const char* key, double value);

    bool isDefault(int index) const;
    void reset(int index);
    void resetAll(void);
};

// Text for one value the way it is written on the command line.
std::string formatParamValue(const ParamDef& def, double value);

// The port a render server listens on unless it is told another one.
static const int DEFAULT_SERVER_PORT = 9527;

// One render server the client can be told to use.
struct ServerEntry {
  bool enabled;      // switched off entries stay in the list but are not used
  std::string host;  // host name or IPv4 address
  int port;
};

// `text` without the characters that cannot be part of a host name or an
// IPv4 address (the client splits its list at commas and colons).
std::string cleanHost(const std::string& text);

// The value of the client's "servers=" argument: "host:port,host:port" of
// the entries that are switched on and have a host. Empty when there is none.
std::string formatServers(const std::vector<ServerEntry>& servers);

// "name=value" arguments for the client. `servers` is the text of
// formatServers(); `outFile` and `servers` are left out when empty. With
// omitDefaults set, parameters that still have the renderer's default value
// are left out.
std::vector<std::string> buildRendererArgs(
  const ParamValues& values, const std::string& outFile,
  const std::string& servers, bool omitDefaults
);

// One line that can be pasted into a shell.
std::string formatCommandLine(
  const std::string& program, const std::vector<std::string>& args
);

struct CommandLineResult {
  int applied;                       // number of name=value pairs understood
  std::vector<std::string> unknown;  // names that are not in the table
};

// Reads a command line such as
//   ./client servers=127.0.0.1 m1=0.03 m2=0.12 fov=65 w=1600 h=900 out=001.png
// Every parameter is first reset to its default, then the pairs found in the
// text are applied. Words without '=' (the program name) are skipped, and so
// are the client's network options ("servers=" and the like): which servers
// render is a matter of this machine, not of the picture.
CommandLineResult applyCommandLine(
  const std::string& text, ParamValues& values, std::string& outFile
);

#endif // PARAMS_HPP

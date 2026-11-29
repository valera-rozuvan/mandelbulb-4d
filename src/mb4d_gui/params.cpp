#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "params.hpp"

// -----------------------------------------------------------------------------
// The parameter table.
//
// It mirrors "SECTION A - RUN-TIME PARAMETERS" of the renderer
// (experiment/n1k12/renderer.h): same argument names, same defaults. The
// output file ("out") is not listed here because it is a path, not a number;
// the user interface handles it separately, like the list of render servers
// ("servers"). The two switches that make the client do something other than
// render ("pockets", "help") are buttons in the user interface.
//
//   group, type, label, {argument names}, {defaults}, min, max, drag speed, help
// -----------------------------------------------------------------------------
static const ParamDef PARAMS[] = {
  // ---- Image ----------------------------------------------------------------
  { "Image", PARAM_INT, "Width", { "w" }, { 1440 }, 1, 16384, 1.0f,
    "Image width in pixels. Render time grows with width x height." },
  { "Image", PARAM_INT, "Height", { "h" }, { 1440 }, 1, 16384, 1.0f,
    "Image height in pixels." },
  { "Image", PARAM_INT, "Supersampling", { "aa" }, { 2 }, 1, 8, 0.05f,
    "Rays per pixel along each axis: 1 = one ray per pixel (fast, jagged),\n"
    "2 = 4 rays per pixel, 3 = 9 rays per pixel. Render time grows with aa x aa." },

  // ---- Camera ---------------------------------------------------------------
  { "Camera", PARAM_VEC3, "Position", { "cx", "cy", "cz" }, { 1.66, -0.36, 0.20 }, 0, 0, 0.005f,
    "Camera position in world coordinates (y is up). It must be in empty space:\n"
    "the renderer reports a \"camera clearance\"; below about 0.001 the camera is\n"
    "inside or touching a surface and the image is one flat colour.\n"
    "\"Find pockets\" lists good positions." },
  { "Camera", PARAM_VEC3, "Look at", { "lx", "ly", "lz" }, { 0.30, 0.30, 0.50 }, 0, 0, 0.005f,
    "The point the camera looks at (centre of the image)." },
  { "Camera", PARAM_DOUBLE, "Field of view", { "fov" }, { 100 }, 1, 179, 0.2f,
    "Vertical field of view in degrees. 100 is a wide, immersive lens, 60 is\n"
    "\"normal\", 20-30 is a telephoto close-up." },

  // ---- The two masses and their orbit ---------------------------------------
  { "Masses and orbit", PARAM_DOUBLE, "Mass 1 (bulb)", { "m1" }, { 0.04 }, 0, 10, 0.0005f,
    "Mass under the Mandelbulb, in units where G = c = 1." },
  { "Masses and orbit", PARAM_DOUBLE, "Mass 2 (box)", { "m2" }, { 0.04 }, 0, 10, 0.0005f,
    "Mass under the Mandelbox (the globe).\n"
    "The ratio m2/m1 controls how much of the box survives the bulb's pull.\n"
    "The total controls relativistic strength: light bending, time dilation and\n"
    "the size of each black-hole shadow. 0.01-0.05 is gentle, 0.15 is extreme." },
  { "Masses and orbit", PARAM_DOUBLE, "Separation", { "a" }, { 2.6 }, 0, 100, 0.01f,
    "Semi-major axis: the distance between the two centres for a circular orbit.\n"
    "Smaller = the fractals interpenetrate, larger = they separate." },
  { "Masses and orbit", PARAM_DOUBLE, "Eccentricity", { "e" }, { 0.0 }, 0, 0.9, 0.002f,
    "Orbit eccentricity, 0 to 0.9. Above 0 the separation depends on the phase." },
  { "Masses and orbit", PARAM_DOUBLE, "Phase", { "phase" }, { 0.0 }, -360, 360, 0.5f,
    "Where on the orbit the pair is, in degrees.\n"
    "0 = closest approach, 180 = farthest." },
  { "Masses and orbit", PARAM_DOUBLE, "Inclination", { "incl" }, { 0.0 }, -180, 180, 0.5f,
    "Tilt of the orbital plane in degrees (0 = the x-z plane)." },

  // ---- The mixing law -------------------------------------------------------
  { "Mixing law", PARAM_DOUBLE, "Mass exponent", { "wa" }, { 2 }, 0, 16, 0.01f,
    "Weight of fractal i at a point ~ mass_i^wa / distance_i^wb.\n"
    "This is the exponent of the mass (wa)." },
  { "Mixing law", PARAM_DOUBLE, "Distance exponent", { "wb" }, { 6 }, 0, 32, 0.01f,
    "Exponent of the distance (wb). Larger = each fractal owns the space around\n"
    "its own mass more sharply.\n"
    "  wa=1 wb=1  share of gravitational potential\n"
    "  wa=1 wb=2  share of field strength\n"
    "  wa=1 wb=3  share of tidal field\n"
    "  wa=2 wb=6  share of curvature (default)\n"
    "  wb=0       constant blend, the classical hybrid" },
  { "Mixing law", PARAM_DOUBLE, "Time dilation", { "lapse" }, { 1 }, 0, 1, 0.005f,
    "Strength of gravitational time dilation on the iteration, 0 to 1.\n"
    "1 = orbits slow down near each mass and freeze at the horizon, 0 = off." },
  { "Mixing law", PARAM_DOUBLE, "Light bending", { "lens" }, { 1 }, 0, 10, 0.005f,
    "Strength of light bending for camera rays. 0 = straight rays,\n"
    "1 = physical, above 1 exaggerates it." },

  // ---- The two fractals -----------------------------------------------------
  { "Fractals", PARAM_DOUBLE, "Bulb power", { "pn" }, { 8 }, 1, 64, 0.01f,
    "Mandelbulb power. 8 = the classic bulb. 2-4 = smoother, blobbier and far\n"
    "gentler on the box." },
  { "Fractals", PARAM_DOUBLE, "Bulb size", { "sa" }, { 1.0 }, 0.001, 100, 0.005f,
    "Mandelbulb scale factor (its radius is about 1.2 x this)." },
  { "Fractals", PARAM_DOUBLE, "Box scale", { "bs" }, { 2.0 }, -10, 10, 0.005f,
    "Mandelbox scale. 2 = standard. Negative values (-1.5) give a very different,\n"
    "more organic box. Between -1 and 1 there is no fractal." },
  { "Fractals", PARAM_DOUBLE, "Box size", { "sb" }, { 0.22 }, 0.0001, 100, 0.001f,
    "Mandelbox scale factor in world units." },
  { "Fractals", PARAM_DOUBLE, "Box fold radius^2", { "minr2" }, { 0.25 }, 0.0001, 1, 0.001f,
    "Mandelbox inner fold radius squared (standard 0.25).\n"
    "Smaller = stronger sphere inversion, spikier detail." },
  { "Fractals", PARAM_INT, "Max iterations", { "maxit" }, { 40 }, 1, 10000, 0.2f,
    "Iteration budget per point. The picture hardly changes between 12 and 80;\n"
    "lower is faster. 24 is fine for previews." },
  { "Fractals", PARAM_DOUBLE, "Bailout", { "bail" }, { 1e9 }, 1, 1e15, 1e6f,
    "A point has escaped when its orbit is farther than this from the origin.\n"
    "Keep it huge: small values give terraced surfaces." },

  // ---- Surface definition and ray-marching quality --------------------------
  { "Quality", PARAM_DOUBLE, "Surface thickness", { "epsw" }, { 4.3e-4 }, 1e-7, 1, 1e-5f,
    "A ray hits where the estimated distance to the fractal drops below this.\n"
    "Larger (2e-3) fattens thin shells into solid blobs, smaller (1e-4) thins\n"
    "them to rims and threads and costs more time." },
  { "Quality", PARAM_DOUBLE, "Step safety", { "fud" }, { 0.45 }, 0.01, 1, 0.002f,
    "Each march step is this fraction of the estimated distance. 1.0 overshoots\n"
    "and punches holes, 0.3 is safer and slower, 0.45-0.5 is a good balance." },
  { "Quality", PARAM_INT, "Max steps", { "steps" }, { 1400 }, 1, 1000000, 5.0f,
    "Maximum steps per camera ray. Rays that run out are drawn as sky; if thin\n"
    "structures look eaten away, raise this." },
  { "Quality", PARAM_BOOL, "Mirror bounce", { "refl" }, { 1 }, 0, 1, 0.0f,
    "Trace one mirror bounce on glossy / metallic surfaces. Off is faster;\n"
    "surfaces look flatter." },

  // ---- Lighting -------------------------------------------------------------
  { "Lighting", PARAM_VEC3, "Sun direction", { "sx", "sy", "sz" }, { 0.70, 0.35, -0.45 }, 0, 0, 0.005f,
    "Direction towards the sun (any length). Roughly behind the camera lights\n"
    "what you see; in front gives silhouettes and rim light." },
  { "Lighting", PARAM_DOUBLE, "Sun power", { "suni" }, { 7.0 }, 0, 1000, 0.02f,
    "Sun irradiance. 0 = no sun." },
  { "Lighting", PARAM_BOOL, "Lamp at camera", { "headlamp" }, { 0 }, 0, 1, 0.0f,
    "Put the lamp at the camera instead of at \"Lamp position\"\n"
    "(flat but always-lit previews)." },
  { "Lighting", PARAM_VEC3, "Lamp position", { "px", "py", "pz" }, { 1.55, -0.10, 0.50 }, 0, 0, 0.005f,
    "A small warm lamp inside the scene. Place it in empty space near what you\n"
    "want lit." },
  { "Lighting", PARAM_DOUBLE, "Lamp power", { "lampi" }, { 0.5 }, 0, 1000, 0.005f,
    "Lamp intensity; its light falls off with distance squared, so 0.5 lights\n"
    "things within about 0.5 units. 0 = no lamp." },
  { "Lighting", PARAM_DOUBLE, "Ambient", { "ambi" }, { 1.0 }, 0, 100, 0.005f,
    "Multiplier on the dim blue sky light that fills shadows." },
  { "Lighting", PARAM_DOUBLE, "Exposure", { "expo" }, { 1.0 }, 0, 100, 0.005f,
    "Overall brightness before tone mapping (like camera exposure)." },
};

static const int PARAM_COUNT = (int)(sizeof(PARAMS) / sizeof(PARAMS[0]));

static int componentCount(const ParamDef& def)
{
  return def.type == PARAM_VEC3 ? 3 : 1;
}

int paramCount(void)
{
  return PARAM_COUNT;
}

const ParamDef& paramDef(int index)
{
  return PARAMS[index];
}

int findParam(const char* key, int* component)
{
  for (int i = 0; i < PARAM_COUNT; i += 1) {
    for (int c = 0; c < componentCount(PARAMS[i]); c += 1) {
      if (strcmp(PARAMS[i].keys[c], key) == 0) {
        if (component != NULL) {
          *component = c;
        }

        return i;
      }
    }
  }

  return -1;
}

ParamValues::ParamValues(void)
{
  this->values.resize(PARAM_COUNT);
  this->resetAll();
}

double* ParamValues::at(int index)
{
  return this->values[index].v;
}

const double* ParamValues::at(int index) const
{
  return this->values[index].v;
}

double ParamValues::get(const char* key) const
{
  int component = 0;
  int index = findParam(key, &component);

  return index < 0 ? 0.0 : this->values[index].v[component];
}

void ParamValues::set(const char* key, double value)
{
  int component = 0;
  int index = findParam(key, &component);

  if (index >= 0) {
    this->values[index].v[component] = value;
  }
}

bool ParamValues::isDefault(int index) const
{
  for (int c = 0; c < componentCount(PARAMS[index]); c += 1) {
    if (this->values[index].v[c] != PARAMS[index].def[c]) {
      return false;
    }
  }

  return true;
}

void ParamValues::reset(int index)
{
  for (int c = 0; c < 3; c += 1) {
    this->values[index].v[c] = PARAMS[index].def[c];
  }
}

void ParamValues::resetAll(void)
{
  for (int i = 0; i < PARAM_COUNT; i += 1) {
    this->reset(i);
  }
}

std::string formatParamValue(const ParamDef& def, double value)
{
  char buffer[64];

  if (def.type == PARAM_BOOL) {
    return value != 0.0 ? "1" : "0";
  }

  if (def.type == PARAM_INT) {
    snprintf(buffer, sizeof(buffer), "%lld", (long long)llround(value));

    return buffer;
  }

  // Shortest text that reads back as exactly the same number.
  snprintf(buffer, sizeof(buffer), "%.15g", value);
  if (strtod(buffer, NULL) != value) {
    snprintf(buffer, sizeof(buffer), "%.17g", value);
  }

  return buffer;
}

std::string cleanHost(const std::string& text)
{
  std::string host;

  for (size_t i = 0; i < text.size(); i += 1) {
    const char ch = text[i];

    if ((ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') || (ch >= '0' && ch <= '9') ||
        ch == '.' || ch == '-' || ch == '_') {
      host += ch;
    }
  }

  return host;
}

std::string formatServers(const std::vector<ServerEntry>& servers)
{
  std::string text;

  for (size_t i = 0; i < servers.size(); i += 1) {
    const std::string host = cleanHost(servers[i].host);

    if (!servers[i].enabled || host.empty() || servers[i].port < 1 || servers[i].port > 65535) {
      continue;
    }

    char port[16];
    snprintf(port, sizeof(port), ":%d", servers[i].port);

    if (!text.empty()) {
      text += ',';
    }
    text += host + port;
  }

  return text;
}

std::vector<std::string> buildRendererArgs(
  const ParamValues& values, const std::string& outFile,
  const std::string& servers, bool omitDefaults
)
{
  std::vector<std::string> args;

  if (!servers.empty()) {
    args.push_back("servers=" + servers);
  }

  const bool headlamp = values.get("headlamp") != 0.0;

  for (int i = 0; i < PARAM_COUNT; i += 1) {
    const ParamDef& def = PARAMS[i];

    // The client switches the head lamp off again when it sees a lamp
    // position, so the two must not be passed together.
    if (headlamp && strcmp(def.keys[0], "px") == 0) {
      continue;
    }

    if (omitDefaults && values.isDefault(i)) {
      continue;
    }

    for (int c = 0; c < componentCount(def); c += 1) {
      args.push_back(std::string(def.keys[c]) + "=" + formatParamValue(def, values.at(i)[c]));
    }
  }

  if (!outFile.empty()) {
    args.push_back("out=" + outFile);
  }

  return args;
}

static std::string quoteIfNeeded(const std::string& text)
{
  if (!text.empty() && text.find_first_of(" \t\"'") == std::string::npos) {
    return text;
  }

  std::string quoted = "\"";
  for (size_t i = 0; i < text.size(); i += 1) {
    if (text[i] == '"') {
      quoted += '\\';
    }
    quoted += text[i];
  }
  quoted += '"';

  return quoted;
}

std::string formatCommandLine(
  const std::string& program, const std::vector<std::string>& args
)
{
  std::string line = quoteIfNeeded(program);

  for (size_t i = 0; i < args.size(); i += 1) {
    line += ' ';
    line += quoteIfNeeded(args[i]);
  }

  return line;
}

// Splits a command line into words. Understands "double" and 'single'
// quotes, which is enough for lines produced by formatCommandLine() and for
// lines typed by hand.
static std::vector<std::string> splitWords(const std::string& text)
{
  std::vector<std::string> words;
  std::string word;
  bool inWord = false;
  char quote = 0;

  for (size_t i = 0; i < text.size(); i += 1) {
    const char ch = text[i];

    if (quote != 0) {
      if (ch == quote) {
        quote = 0;
      } else if (ch == '\\' && quote == '"' && i + 1 < text.size() && text[i + 1] == '"') {
        word += '"';
        i += 1;
      } else {
        word += ch;
      }
    } else if (ch == '"' || ch == '\'') {
      quote = ch;
      inWord = true;
    } else if (ch == ' ' || ch == '\t' || ch == '\r' || ch == '\n') {
      if (inWord) {
        words.push_back(word);
        word.clear();
        inWord = false;
      }
    } else {
      word += ch;
      inWord = true;
    }
  }

  if (inWord) {
    words.push_back(word);
  }

  return words;
}

CommandLineResult applyCommandLine(
  const std::string& text, ParamValues& values, std::string& outFile
)
{
  CommandLineResult result;
  result.applied = 0;

  const std::vector<std::string> words = splitWords(text);

  // Only touch anything when the text looks like a renderer command line.
  bool anyPair = false;
  for (size_t i = 0; i < words.size(); i += 1) {
    const size_t eq = words[i].find('=');
    if (eq != std::string::npos && eq > 0) {
      anyPair = true;
    }
  }
  if (!anyPair) {
    return result;
  }

  values.resetAll();

  bool lampPositionGiven = false;
  bool headlampGiven = false;

  for (size_t i = 0; i < words.size(); i += 1) {
    const size_t eq = words[i].find('=');
    if (eq == std::string::npos || eq == 0) {
      continue;
    }

    const std::string key = words[i].substr(0, eq);
    const std::string value = words[i].substr(eq + 1);

    if (key == "out") {
      outFile = value;
      result.applied += 1;
      continue;
    }

    int component = 0;
    const int index = findParam(key.c_str(), &component);
    if (index < 0) {
      // "pockets" and "help" select a mode, they are not settings. The others
      // are the client's network options: they say which servers render and
      // how patiently, which is not part of the picture.
      static const char* const NOT_SETTINGS[] = {
        "pockets", "help", "servers", "rows", "timeout", "retry", "mixed"
      };
      bool known = false;

      for (size_t n = 0; n < sizeof(NOT_SETTINGS) / sizeof(NOT_SETTINGS[0]); n += 1) {
        known = known || key == NOT_SETTINGS[n];
      }
      if (!known) {
        result.unknown.push_back(key);
      }
      continue;
    }

    const ParamDef& def = PARAMS[index];
    // The client reads numbers with a routine of its own; for the numbers of
    // a command line (up to 15 digits) atof() gives the same value.
    double number = atof(value.c_str());

    if (def.type == PARAM_INT) {
      number = (double)(long long)number;
    } else if (def.type == PARAM_BOOL) {
      number = number != 0.0 ? 1.0 : 0.0;
    }

    values.at(index)[component] = number;
    result.applied += 1;

    if (key == "px") {
      lampPositionGiven = true;
      headlampGiven = false;
    } else if (key == "headlamp") {
      headlampGiven = number != 0.0;
    }
  }

  // Same rule as in the client: "px" after "headlamp=1" cancels the head lamp.
  if (lampPositionGiven && !headlampGiven) {
    values.set("headlamp", 0.0);
  }

  return result;
}

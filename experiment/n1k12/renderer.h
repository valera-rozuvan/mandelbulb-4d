// =====================================================================================
//  renderer.h
//
//  The renderer of spacetime_hybrid_pbr.cpp, cut loose from its main() so that two
//  programs can share it:
//
//      server.cpp   a render node: waits for a client, renders the rows it is asked for
//      client.cpp   splits an image into bands of rows, hands them to every server it
//                   was given, puts the bands back together and writes the file.
//                   It renders nothing itself.
//
//  It renders a Mandelbulb and a Mandelbox, each sitting on a point mass, blended by the
//  space-time geometry of the two masses, shaded with a physically based surface model
//  and supersampled.
//
//  This is a header on purpose: each program is ONE .cpp file that includes it, so every
//  build is a single compiler command and there is nothing to link. See README.md.
//
//  HOW THE FILE IS ORGANISED
//    SECTION A  run-time parameters  (command line of the client, no recompilation)
//    SECTION B  look constants       (edit and recompile BOTH programs, on every machine)
//    SECTION C  vector maths
//    SECTION D  the space-time field: mixing weight and time dilation
//    SECTION E  one iteration ("tick") of the hybrid fractal
//    SECTION F  distance estimate (how far a point is from the fractal surface)
//    SECTION G  sky
//    SECTION H  ray marching with gravitational light bending
//    SECTION I  physically based shading
//    SECTION J  the parameter table, sending a scene as text, rendering a band of rows,
//               the fingerprint that proves two machines render alike
//
//  SECTIONS A to I are the original code. The changes:
//    - OpenMP is gone (SECTION J uses std::thread, which every compiler has), and M_PI
//      is defined below for compilers that lack it.
//    - The three options that only the client understands (out, pockets, help) moved to
//      client.cpp together with the pocket finder and the PNG writer.
//    - The maths functions are the m_ ones of samemath.h (m_sin, m_pow, m_min ...)
//      instead of the C library's (sin, pow, fmin ...).
//
//  THE SAME PIXELS ON EVERY MACHINE
//    A band rendered on Windows must fit seamlessly, to the last bit, between bands
//    rendered on Linux and macOS. That holds because nothing here is left to the system:
//      1. all arithmetic is + - * / sqrt in double precision, which IEEE 754 defines
//         exactly, and the builds forbid the two compiler liberties that would change it
//         ("fast math", and fusing a*b+c into one operation);
//      2. sin, cos, pow ... come from samemath.h, not from the system's C library;
//      3. numbers are read from text by parse_number(), not atof(), and travel to the
//         servers as their 64 bits;
//      4. conversions that C++ leaves open (to_int(), the final 8-bit pixel) are spelled out.
//    And it is checked, not assumed: see J5 at the end of this file.
//    IF YOU ADD CODE: use m_sin(), m_pow() ... never sin(), pow() ...; sqrt(), fabs() and
//    floor() are fine. A new look constant or parameter needs nothing special.
//
//  GEOMETRY (world coordinates, y is up)
//    The barycentre of the two masses is the origin. With the default circular orbit of
//    separation 2.6 and equal masses, mass 1 (Mandelbulb) is at (-1.3, 0, 0) and mass 2
//    (Mandelbox, the "globe") is at (+1.3, 0, 0). The Mandelbulb is about 1.2 in radius.
//    The globe has a core of radius about 0.3 and broken shells out to about 0.8.
//    The client prints both centres when it starts.
//
// =====================================================================================
#ifndef SHPBR_RENDERER_H
#define SHPBR_RENDERER_H

#include <cstdio>
#include <cstdlib>
#include <cmath>
#include <cstring>
#include <string>
#include <vector>
#include <algorithm>
#include <atomic>
#include <thread>
#include "samemath.h"                  // m_sin, m_pow, ...: maths that is the same on every machine

#ifndef M_PI                           // Visual C++ only defines it on request
#define M_PI 3.14159265358979323846
#endif

struct V { double x, y, z; };          // a point, a direction or an RGB colour

// =====================================================================================
//  SECTION A - RUN-TIME PARAMETERS
//  Every variable here can be set on the command line of the client as  name=value  (the
//  name is given in [brackets]). Defaults reproduce the reference image. The client sends
//  them all to the servers, so a server needs no parameters of its own.
// =====================================================================================

// ---- A1. Image -----------------------------------------------------------------------
static int    IMG_W = 1440;    // [w]   image width in pixels
static int    IMG_H = 1440;    // [h]   image height in pixels. Cost grows with w*h.
static int    AA    = 2;       // [aa]  supersampling per axis: 1 = one ray per pixel (fast, jagged),
                               //       2 = 2x2 = 4 rays per pixel (reference), 3 = 9 rays per pixel
                               //       (2.25x the cost of aa=2). Cost grows with aa*aa.
                               // [out] the name of the image file is an option of the client (client.cpp)

// ---- A2. Camera ----------------------------------------------------------------------
static V      CAM  = { 1.66, -0.36, 0.20 };  // [cx cy cz]  camera position. Must be in empty space:
                               //       the program prints "camera clearance"; below ~0.001 the camera
                               //       is inside or touching a surface and the image is one flat colour.
                               //       Use pockets=1 to list good positions.
static V      LOOK = { 0.30,  0.30, 0.50 };  // [lx ly lz]  the point the camera looks at (centre of image)
static double FOV  = 100;      // [fov] vertical field of view in degrees. 100 is a wide, immersive lens;
                               //       60 is "normal"; 20-30 is a telephoto close-up. Wide angles stretch
                               //       objects near the image corners.

// ---- A3. The two masses and their orbit (this decides where the two fractals sit) ----
static double M1 = 0.04;       // [m1]  mass under the Mandelbulb, in units where G = c = 1.
static double M2 = 0.04;       // [m2]  mass under the Mandelbox (the globe).
                               //       The RATIO m2/m1 controls how much of the box survives the bulb's
                               //       pull (with the default law: ratio 1 = thin shells around a core,
                               //       ratio 4 = a merged body with a neck, ratio >= 8 = solid box).
                               //       The TOTAL controls relativistic strength: light bending, time
                               //       dilation, and the size of each black-hole shadow (radius about
                               //       5 x mass). 0.01-0.05 is gentle, 0.15 is extreme.
static double ORBIT_A     = 2.6;  // [a]     semi-major axis = separation of the centres for e = 0.
                                  //         Smaller = the fractals interpenetrate; larger = they separate.
static double ORBIT_E     = 0.0;  // [e]     eccentricity 0..0.9. With e > 0 the separation depends on phase.
static double ORBIT_PHASE = 0.0;  // [phase] mean anomaly in degrees: where on the orbit the pair is.
                                  //         0 = closest approach (separation a(1-e)), 180 = farthest.
static double ORBIT_INCL  = 0.0;  // [incl]  tilt of the orbital plane in degrees (0 = the x-z plane).

// ---- A4. The mixing law (this replaces the usual constant blend "tau") ---------------
//   weight of fractal i at a point  ~  m_i^wa / (distance to mass i)^wb
static double W_MASS_POW = 2;  // [wa]  exponent of the mass
static double W_DIST_POW = 6;  // [wb]  exponent of the distance. Larger = each fractal owns the space
                               //       around its own mass more sharply.
                               //         wa=1 wb=1  share of gravitational potential (box is destroyed)
                               //         wa=1 wb=2  share of field strength          (box is destroyed)
                               //         wa=1 wb=3  share of tidal field             (box survives if pn is low)
                               //         wa=2 wb=6  share of curvature (default; shells and core)
                               //         wb=0       constant blend, the classical "tau" hybrid
static double LAPSE = 1;       // [lapse] strength of gravitational time dilation on the iteration, 0..1.
                               //       1 = orbits slow down near each mass and freeze at the horizon;
                               //       0 = off. Changes the shapes close to both centres.
static double LENS  = 1;       // [lens]  strength of light bending for camera rays, 0..1 (values above 1
                               //       exaggerate it). 0 = straight rays, no black-hole shadow distortion.

// ---- A5. The two fractals ------------------------------------------------------------
static double BULB_POWER = 8;    // [pn]  Mandelbulb power. 8 = the classic bulb. 2-4 = smoother, blobbier,
                                 //       and far gentler on the box (the box survives much better).
static double BULB_SIZE  = 1.0;  // [sa]  Mandelbulb scale factor (radius is about 1.2 x this).
static double BOX_SCALE  = 2.0;  // [bs]  Mandelbox scale. 2 = standard. Negative values (-1.5) give a
                                 //       very different, more organic box. Between -1 and 1 there is
                                 //       no fractal (nothing escapes).
static double BOX_SIZE   = 0.22; // [sb]  Mandelbox scale factor in world units. Its bounding half-width
                                 //       is 6 x this for bs = 2; most of its volume is within 2.9 x this.
static double BOX_MINR2  = 0.25; // [minr2] Mandelbox inner fold radius squared (standard 0.25).
                                 //       Smaller = stronger sphere inversion, spikier detail.
static int    MAX_ITER   = 40;   // [maxit] iteration budget per point. The picture hardly changes
                                 //       between 12 and 80; lower is faster. 24 is fine for previews.
static double BAILOUT    = 1e9;  // [bail] a point has "escaped" when its orbit is farther than this
                                 //       from the origin. Keep it huge: the distance formula in SECTION F
                                 //       is only valid far away, and small values (tens) gave terraced
                                 //       surfaces in tests.

// ---- A6. Surface definition and ray-marching quality ---------------------------------
static double SURF_EPS = 4.3e-4; // [epsw] thickness of the rendered surface in world units: a ray "hits"
                                 //       where the estimated distance to the fractal drops below this.
                                 //       This is an artistic control as much as a quality one, because the
                                 //       globe's shells are thin sets: LARGER (2e-3) fattens them into
                                 //       solid blobs, SMALLER (1e-4) thins them to rims and threads and
                                 //       costs more time. Far from the camera the threshold is widened to
                                 //       half a sub-pixel automatically (PIXEL_EPS in SECTION B).
static double STEP_SAFETY = 0.45; // [fud] each march step is this fraction of the estimated distance.
                                 //       The estimate is not a guaranteed bound, so 1.0 overshoots and
                                 //       punches holes; 0.3 is safer and slower; 0.45-0.5 is a good balance.
static int    MAX_STEPS  = 1400; // [steps] maximum steps per camera ray. Rays that run out are drawn as
                                 //       sky; if thin structures look eaten away, raise this.

// ---- A7. Lighting (radiometric: values multiply, then tone mapping compresses) -------
static V      SUN_DIR  = { 0.70, 0.35, -0.45 }; // [sx sy sz] direction TOWARDS the sun (any length).
                                 //       Put it roughly behind the camera to light what you see; put it
                                 //       in front for silhouettes and rim light.
static double SUN_POWER  = 7.0;  // [suni]  sun irradiance. 0 = no sun.
static V      LAMP_POS = { 1.55, -0.10, 0.50 }; // [px py pz] a small warm lamp inside the scene. Place it in
                                 //       empty space near what you want lit. [headlamp=1] ignores this and
                                 //       puts the lamp at the camera (flat but always-lit previews).
static bool   LAMP_SET = true;
static double LAMP_POWER = 0.5;  // [lampi] lamp intensity; its light falls off with distance squared, so
                                 //       0.5 lights things within about 0.5 units. 0 = no lamp.
static double AMBIENT    = 1.0;  // [ambi]  multiplier on the dim blue sky light that fills shadows.
static double EXPOSURE   = 1.0;  // [expo]  overall brightness before tone mapping (like camera exposure).
static int    REFLECT    = 1;    // [refl]  1 = trace one mirror bounce on glossy/metallic surfaces,
                                 //       0 = skip it (faster; surfaces look flatter).
                                 // [pockets] and [help] are options of the client (client.cpp)

// =====================================================================================
//  SECTION B - LOOK CONSTANTS  (edit here and recompile)
//  These were fixed numbers in the reference render. They are constants on purpose, so
//  the compiler treats them exactly as before; change them freely for new looks.
//  They are compiled in, not sent over the network: after a change, rebuild the server on
//  every machine as well as the client, or bands from different machines will not match.
// =====================================================================================

// ---- B1. Light colours (linear RGB, not gamma-corrected) ----
static constexpr V SUN_COLOR  = { 1.0, 0.96, 0.90 };   // slightly warm white
static constexpr V LAMP_COLOR = { 1.0, 0.70, 0.42 };   // tungsten orange; try {0.5,0.7,1.0} for a cold lamp
static constexpr V SKY_AMBIENT = { 0.055, 0.075, 0.12 }; // colour AND strength of the fill light in shadows

// ---- B2. Shadows ----
static constexpr double SUN_SHADOW_RANGE = 5.0;   // how far a sun shadow ray travels before giving up
static constexpr double SUN_SHADOW_SHARP = 28.0;  // penumbra: larger = harder shadow edges (sun = small source)
static constexpr double LAMP_SHADOW_SHARP = 12.0; // lamp is a bigger source: softer edges
static constexpr int    SHADOW_STEPS = 64;        // more = shadows resolved through finer gaps, slower

// ---- B3. Ambient occlusion (darkening of creases; 5 probes along the surface normal) ----
static constexpr double AO_START = 0.008, AO_STEP = 0.035; // probe distances: START + STEP*i, i = 1..5.
                                                           // Scale both with the size of the detail you view.
static constexpr double AO_FALLOFF = 0.72;        // weight of each further probe
static constexpr double AO_STRENGTH = 4.0;        // larger = darker creases
static constexpr double AO_FLOOR = 0.03;          // never darker than this fraction

// ---- B4. Material: how the fractal's own data becomes a surface ----
// Each surface point remembers three numbers from its orbit (SECTION F):
//   wavg  = average weight of the Mandelbulb along the orbit: 1 = bulb-governed, 0 = box-governed
//   t1,t2 = closest approach of the orbit to mass 1 / mass 2 (in each fractal's own units)
// Base colour comes from two cosine palettes  colour(t) = A + B*cos(2*pi*(C*t + D))  driven by t1, t2.
static constexpr double BULB_PAL_FREQ = 0.55, BULB_PAL_PHASE = 0.10;      // how fast bulb colour cycles with t1
static constexpr V BULB_PAL_A = { 0.62, 0.42, 0.28 }, BULB_PAL_B = { 0.38, 0.32, 0.25 }, BULB_PAL_D = { 0.00, 0.10, 0.22 };
static constexpr double BOX_PAL_FREQ = 0.22, BOX_PAL_PHASE = 0.05;        // same for the box with t2
static constexpr V BOX_PAL_A = { 0.28, 0.48, 0.60 }, BOX_PAL_B = { 0.25, 0.32, 0.36 }, BOX_PAL_D = { 0.55, 0.30, 0.18 };
//   A = average colour, B = swing around it, D = per-channel phase (shifts the hue order).
//   Warm A/B for the bulb and cool for the box is what makes ownership readable.
static constexpr V WEAVE_COLOR = { 0.86, 0.50, 0.95 };  // tint where both fractals share the orbit equally
static constexpr double WEAVE_TINT = 0.55;              // strength of that tint
static constexpr double ALBEDO_MIN = 0.03, ALBEDO_MAX = 0.9;  // physical reflectance range
static constexpr double METAL_MAX = 0.85;     // shared ("woven") regions become metallic up to this amount;
                                              // 0 = everything is glazed ceramic, no metal
static constexpr double ROUGH_BASE = 0.42;    // roughness of bulb-governed surface (0.1 mirror-like .. 0.7 chalky)
static constexpr double ROUGH_BOX_DROP = 0.20;// box-governed surface is this much glossier
static constexpr double ROUGH_VAR = 0.12, ROUGH_VAR_FREQ = 9; // banded variation of gloss along t2
static constexpr double ROUGH_MIN = 0.14, ROUGH_MAX = 0.6;

// ---- B5. Mirror bounce ----
static constexpr double REFL_MIN_WEIGHT = 0.02; // skip the bounce when it would contribute less than this
static constexpr double REFL_RANGE = 3.5;       // how far a reflected ray looks
static constexpr int    REFL_STEPS = 180;
static constexpr double REFL_EPS_MUL = 3.0;     // reflected rays use a 3x coarser surface (cheaper, less noise)

// ---- B6. Sky ----
static constexpr double STAR_BRIGHTNESS = 1.0;  // 0 = black sky; 2 = dense bright star field
static constexpr V SUN_DISC_COLOR = { 1.0, 0.95, 0.85 };
static constexpr double SUN_DISC_PEAK = 40, SUN_DISC_SHARP = 3000; // brightness and tightness of the sun's disc
static constexpr double SUN_HALO = 0.25, SUN_HALO_SHARP = 80;      // soft glow around it

// ---- B7. Marching details ----
static constexpr double STEP_CAP = 0.22;   // longest single step. Light bending is integrated step by step,
                                           // so shorter steps bend rays more accurately (in a one-mass test
                                           // the total deflection changed by under 0.1% between 0.01 and 0.22).
static constexpr double PIXEL_EPS = 0.5;   // far away, the surface threshold grows to this many sub-pixels
static constexpr double PRIMARY_RANGE = 12.0; // camera rays stop after this path length
static constexpr double FAR_RADIUS = 4.2;  // ...or when they leave this sphere around the origin heading out.
                                           // Must enclose both fractals (raise it if you raise the separation).
static constexpr double U_CAP = 0.9;       // numerical guard for bending very close to a horizon

// ---- B8. Final image ----
static constexpr double GAMMA = 2.2;       // display gamma
static constexpr double VIGNETTE = 0.35;   // darkening toward the corners (0 = none)
// Gravitational redshift cue: surface colour is multiplied by (alpha^R, alpha^G, alpha^B) where alpha < 1
// is the local slowing of time. Larger blue exponent = deeper red near the masses. {0,0,0} switches it off.
static constexpr double REDSHIFT_R = 0.6, REDSHIFT_G = 1.5, REDSHIFT_B = 2.4;

// ---- B9. Mandelbox outer fold radius squared (standard 1). Kept constant; change with care. ----
static constexpr double BOX_FIXR2 = 1.0;
// ---- B10. Step used to differentiate the orbit numerically (SECTION F). 1e-7 is near optimal in doubles.
static constexpr double DIFF_STEP = 1e-7;

// =====================================================================================
//  SECTION C - VECTOR MATHS
// =====================================================================================
static inline V v(double x, double y, double z) { V r = {x, y, z}; return r; }
static inline V add(V a, V b) { return v(a.x + b.x, a.y + b.y, a.z + b.z); }
static inline V sub(V a, V b) { return v(a.x - b.x, a.y - b.y, a.z - b.z); }
static inline V mul(V a, double s) { return v(a.x * s, a.y * s, a.z * s); }
static inline V vmul(V a, V b) { return v(a.x * b.x, a.y * b.y, a.z * b.z); }          // per-channel product
static inline double dot(V a, V b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
static inline double len(V a) { return sqrt(dot(a, a)); }
static inline V nrm(V a) { double l = len(a); return l > 0 ? mul(a, 1 / l) : a; }
static inline V cross(V a, V b) { return v(a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x); }
static inline V mix(V a, V b, double t) { return add(mul(a, 1 - t), mul(b, t)); }       // blend a -> b
static inline double clampd(double x, double a, double b) { return x < a ? a : (x > b ? b : x); }
static inline double sstep(double a, double b, double x) { double t = clampd((x - a) / (b - a), 0, 1); return t * t * (3 - 2 * t); }
// double -> int. A plain cast is left undefined by C++ for values that do not fit and for
// "not a number", and Intel and ARM processors then give different answers; this does not.
static inline int to_int(double x) { return x >= -2e9 && x <= 2e9 ? (int)x : 0; }

// Quantities derived from the parameters once, in main().
static V P1, P2, BARY;          // centre of the Mandelbulb, centre of the Mandelbox, barycentre (origin)
static double S1M, S2M;         // m1^wa and m2^wa
static double SUBPIX = 1e-3;    // angle covered by one sub-pixel (radians per unit image-plane distance)
static V SUN;                   // unit vector towards the sun

// =====================================================================================
//  SECTION D - THE SPACE-TIME FIELD
//  For a point z this returns the two things the fractal reads from the geometry of the
//  two masses (the Brill-Lindquist two-mass metric):
//    w1  in [0,1]: the Mandelbulb's share of the local field (the box gets 1 - w1).
//                  This is the position-dependent replacement for a constant blend factor.
//    al  in [0,1]: the lapse = rate at which time passes there. 1 far away, 0 on a horizon.
//  U = m1/(2 r1) + m2/(2 r2) is the gravitational potential term; the horizon is U = 1.
// =====================================================================================
static inline void field(V z, double *w1, double *al) {
    double r1 = len(sub(z, P1)) + 1e-9, r2 = len(sub(z, P2)) + 1e-9;   // distances to the masses (+tiny guard)
    double s1 = S1M / m_pow(r1, W_DIST_POW), s2 = S2M / m_pow(r2, W_DIST_POW);
    *w1 = s1 / (s1 + s2);
    double U = M1 / (2 * r1) + M2 / (2 * r2);
    double a = (1 - U) / (1 + U);          // exact for one mass (Schwarzschild), an approximation for two
    if (a < 0) a = 0;                      // inside a horizon: time stands still
    *al = 1 - LAPSE * (1 - a);             // LAPSE = 0 switches time dilation off
}

// =====================================================================================
//  SECTION E - ONE TICK OF THE HYBRID FRACTAL
//  z is the moving orbit point, x the sample point the orbit started from.
//    Mandelbulb step about mass 1:  a = (z - P1)^n + (x - P1)      (triplex power, pole = y axis)
//    Mandelbox  step about mass 2:  b = scale * ballfold(boxfold(z - P2)) + (x - P2)
//    blend with the local weight:   zn = w1 * a + (1 - w1) * b
//    advance by local proper time:  z <- z + al * (zn - z)
//  Outputs w1o, alo (the field at z) and ra, rb_ (distance of z from each centre in that
//  fractal's own units) are used for colouring.
// =====================================================================================
static inline V tick(V z, V x, double *w1o, double *alo, double *ra, double *rb_) {
    double w1, al; field(z, &w1, &al);
    // --- Mandelbulb: go to spherical coordinates, multiply both angles by n, raise the radius to n
    V q = mul(sub(z, P1), 1 / BULB_SIZE), cA = mul(sub(x, P1), 1 / BULB_SIZE); double r = len(q); V a;
    if (r < 1e-12) a = cA;
    else {
        double th = m_acos(clampd(q.y / r, -1, 1)) * BULB_POWER, ph = m_atan2(q.z, q.x) * BULB_POWER, rn = m_pow(r, BULB_POWER), st, ct, sp, cp;
        m_sincos(th, &st, &ct); m_sincos(ph, &sp, &cp);
        a = v(rn * st * cp + cA.x, rn * ct + cA.y, rn * st * sp + cA.z);
    }
    a = add(P1, mul(a, BULB_SIZE));
    // --- Mandelbox: fold space back into the cube [-1,1]^3, then invert through a sphere, then scale
    V b = mul(sub(z, P2), 1 / BOX_SIZE), cB = mul(sub(x, P2), 1 / BOX_SIZE); double rb = len(b);
    b.x = clampd(b.x, -1, 1) * 2 - b.x; b.y = clampd(b.y, -1, 1) * 2 - b.y; b.z = clampd(b.z, -1, 1) * 2 - b.z;
    double r2 = dot(b, b), f = 1;
    if (r2 < BOX_MINR2) f = BOX_FIXR2 / BOX_MINR2; else if (r2 < BOX_FIXR2) f = BOX_FIXR2 / r2;
    b = add(P2, mul(add(mul(b, BOX_SCALE * f), cB), BOX_SIZE));
    // --- space-time mix, advanced by local proper time
    V zn = add(mul(a, w1), mul(b, 1 - w1));
    *w1o = w1; *alo = al; *ra = r; *rb_ = rb;
    return add(z, mul(sub(zn, z), al));
}

// =====================================================================================
//  SECTION F - DISTANCE ESTIMATE
//  Iterates the orbit of x until it escapes (|z| > BAILOUT) and estimates how far x is
//  from the fractal:   de = 0.5 * R * log(R) / |grad R| ,   R = final |z|.
//  The gradient is taken numerically: three neighbours x + DIFF_STEP along each axis are
//  iterated side by side and their final radii compared. Points that never escape
//  within MAX_ITER ticks are "inside": de = 0.
//  Also returns the colouring data described in B4.
// =====================================================================================
struct R { double de, wavg, t1, t2, w0, a0; int it, esc; };
//   de   distance estimate (0 = inside)          wavg  orbit average of the bulb weight
//   t1   closest approach to mass 1 (bulb units)  t2    closest approach to mass 2 (box units)
//   w0   bulb weight at x itself                  a0    lapse (time rate) at x itself
//   it   ticks used                               esc   1 if the orbit escaped

static R map(V x) {
    R o; V xs[4] = {x, v(x.x + DIFF_STEP, x.y, x.z), v(x.x, x.y + DIFF_STEP, x.z), v(x.x, x.y, x.z + DIFF_STEP)};
    V z[4] = {xs[0], xs[1], xs[2], xs[3]};
    double ws = 0, t1 = 1e9, t2 = 1e9, w1 = 0.5, al = 1, Rr = 0, ra, rb, d0, d1, d2, d3; int i, esc = 0;
    o.w0 = 0.5; o.a0 = 1;
    for (i = 0; i < MAX_ITER; i++) {
        z[0] = tick(z[0], xs[0], &w1, &al, &ra, &rb);
        if (i == 0) { o.w0 = w1; o.a0 = al; }
        ws += w1; if (ra < t1) t1 = ra; if (rb < t2) t2 = rb;
        z[1] = tick(z[1], xs[1], &d0, &d1, &d2, &d3);
        z[2] = tick(z[2], xs[2], &d0, &d1, &d2, &d3);
        z[3] = tick(z[3], xs[3], &d0, &d1, &d2, &d3);
        Rr = len(sub(z[0], BARY));
        if (Rr > BAILOUT) { esc = 1; i++; break; }
    }
    o.it = i; o.esc = esc; o.wavg = ws / (i > 0 ? i : 1); o.t1 = t1; o.t2 = t2;
    if (!esc) { o.de = 0; return o; }
    // gradient of the escape radius (numerical, so it includes how the weight and lapse vary in space)
    double g1 = len(sub(z[1], BARY)) - Rr, g2 = len(sub(z[2], BARY)) - Rr, g3 = len(sub(z[3], BARY)) - Rr;
    double dr = sqrt(g1 * g1 + g2 * g2 + g3 * g3) / DIFF_STEP;
    if (!(dr > 1e-12)) dr = 1e-12;
    o.de = 0.5 * Rr * m_log(Rr) / dr;
    return o;
}

// =====================================================================================
//  SECTION G - SKY
//  A procedural star field looked up by ray direction (two layers of stars placed by a
//  hash on the faces of a cube, plus a faint band), and the sun's disc and halo.
//  Because camera rays are bent by the masses, stars near the globe smear into arcs.
// =====================================================================================
static V pal(double t, V a, V b, V c, V d) {      // cosine palette  A + B*cos(2*pi*(C*t + D))
    return v(a.x + b.x * m_cos(6.2831853 * (c.x * t + d.x)), a.y + b.y * m_cos(6.2831853 * (c.y * t + d.y)), a.z + b.z * m_cos(6.2831853 * (c.z * t + d.z)));
}
static inline unsigned hsh(unsigned a, unsigned b, unsigned c) {
    unsigned h = a * 374761393u + b * 668265263u + c * 2147483647u; h = (h ^ (h >> 13)) * 1274126177u; return h ^ (h >> 16);
}
static V stars(V d) {
    V col = v(0, 0, 0);
    double ax = fabs(d.x), ay = fabs(d.y), az = fabs(d.z); int face; double u, w;
    if (ax >= ay && ax >= az) { face = d.x > 0 ? 0 : 1; u = d.y / ax; w = d.z / ax; }
    else if (ay >= az) { face = d.y > 0 ? 2 : 3; u = d.x / ay; w = d.z / ay; }
    else { face = d.z > 0 ? 4 : 5; u = d.x / az; w = d.y / az; }
    for (int layer = 0; layer < 2; layer++) {
        double N = layer ? 90 : 34;                       // cells per cube face: more = more, smaller stars
        double gu = (u * 0.5 + 0.5) * N, gw = (w * 0.5 + 0.5) * N;
        int iu = to_int(floor(gu)), iw = to_int(floor(gw));
        for (int du = -1; du <= 1; du++) for (int dw = -1; dw <= 1; dw++) {
            unsigned h = hsh(iu + du + 1000, iw + dw + 1000, face * 7 + layer * 31);
            if ((h & 255) > (unsigned)(layer ? 70 : 46)) continue;   // fraction of cells that hold a star
            double sx = iu + du + ((h >> 8) & 1023) / 1023.0, sy = iw + dw + ((h >> 18) & 1023) / 1023.0;
            double dd = (gu - sx) * (gu - sx) + (gw - sy) * (gw - sy);
            double sz = layer ? 0.012 : 0.02, br = (layer ? 0.5 : 1.3) * (0.3 + ((h >> 28) & 15) / 15.0);  // size, brightness
            double I = br * m_exp(-dd / sz);
            double tint = ((h >> 4) & 15) / 15.0;                     // warm .. cool star colour
            col = add(col, mul(mix(v(1.0, 0.82, 0.62), v(0.65, 0.8, 1.0), tint), I));
        }
    }
    double band = m_exp(-m_pow((d.y * 0.8 + d.x * 0.35 - d.z * 0.2) * 2.6, 2));   // faint "milky way" band
    col = add(col, mul(v(0.022, 0.026, 0.05), 0.5 + band));                   // background sky colour
    return col;
}
static V sky(V d) {
    V c = mul(stars(d), STAR_BRIGHTNESS);
    double s = dot(d, SUN); if (s < 0) s = 0;
    c = add(c, mul(SUN_DISC_COLOR, SUN_DISC_PEAK * m_pow(s, SUN_DISC_SHARP) + SUN_HALO * m_pow(s, SUN_HALO_SHARP)));
    return c;
}
// Filmic tone curve (ACES fit): maps unbounded scene brightness into 0..1 with soft highlights.
static double aces(double x) { x *= 0.9; return clampd((x * (2.51 * x + 0.03)) / (x * (2.43 * x + 0.59) + 0.14), 0, 1); }

// =====================================================================================
//  SECTION H - RAY MARCHING WITH LIGHT BENDING
//  Walk along the ray; at each position ask SECTION F how far the surface is and step a
//  safe fraction of that. In the metric of the two masses, light behaves as in glass of
//  refractive index n = (1+U)^3/(1-U), so at every step the direction is turned toward
//  increasing n (toward the masses). A ray that reaches a horizon (r < m/2) is absorbed:
//  that is the black shadow at the heart of each mass.
//    bend    1 = bend the ray (camera rays), 0 = straight (cheap secondary rays)
//    epsmul  multiplier on the surface threshold
// =====================================================================================
struct Hit { int hit, absorbed, steps; V p, rd; double t; R r; };
//   hit = reached a surface; absorbed = fell into a horizon; p = end point; rd = final direction
//   (differs from the starting direction when bent); t = path length; r = surface data from SECTION F

static Hit march(V ro, V rd, double tmax, int maxsteps, int bend, double epsmul) {
    Hit h; memset(&h, 0, sizeof h); double t = 0; V p = ro; int s;
    for (s = 0; s < maxsteps; s++) {
        double d1 = len(sub(p, P1)), d2 = len(sub(p, P2));
        if (d1 < M1 * 0.5 || d2 < M2 * 0.5) { h.absorbed = 1; break; }        // crossed a horizon
        R r = map(p);
        double eps = m_max(SURF_EPS, PIXEL_EPS * SUBPIX * t) * epsmul;         // surface thickness here
        if (r.de < eps) { h.hit = 1; h.r = r; break; }
        double st = r.de * STEP_SAFETY; if (st > STEP_CAP) st = STEP_CAP;
        if (bend && LENS > 0) {
            V e1 = sub(p, P1), e2 = sub(p, P2);
            double r1 = d1 + 1e-9, r2 = d2 + 1e-9;
            double U = m_min(M1 / (2 * r1) + M2 / (2 * r2), U_CAP);
            V gU = add(mul(e1, -M1 / (2 * r1 * r1 * r1)), mul(e2, -M2 / (2 * r2 * r2 * r2)));   // gradient of U
            V gn = mul(gU, 3 / (1 + U) + 1 / (1 - U));                                          // gradient of n, over n
            V perp = sub(gn, mul(rd, dot(rd, gn)));                                             // part across the ray
            rd = nrm(add(rd, mul(perp, st * LENS)));
        }
        p = add(p, mul(rd, st)); t += st;
        if (t > tmax) break;
        V pb = sub(p, BARY); if (dot(pb, pb) > FAR_RADIUS * FAR_RADIUS && dot(pb, rd) > 0) break;  // left the scene
    }
    h.p = p; h.rd = rd; h.t = t; h.steps = s; return h;
}

// Soft shadow: march from the surface toward the light; the closest near-miss along the
// way, relative to the distance travelled, sets how deep in the penumbra the point is.
// Returns 0 (fully shadowed) .. 1 (fully lit). k = sharpness.
static double shadow(V ro, V ld, double maxt, double k) {
    double res = 1, t = 0.003;
    for (int i = 0; i < SHADOW_STEPS && t < maxt; i++) {
        double d = map(add(ro, mul(ld, t))).de;
        if (d < SURF_EPS * 0.4) return 0;
        res = m_min(res, k * d / t); t += clampd(d * 0.6, 0.003, 0.25);
    }
    return clampd(res, 0, 1);
}

// =====================================================================================
//  SECTION I - PHYSICALLY BASED SHADING
//  Standard metallic/roughness microfacet model (Cook-Torrance with GGX):
//    reflected light = (diffuse + specular) * incoming light * cos(angle to light)
//    diffuse  = albedo/pi, removed for metals and where light is reflected specularly
//    specular = D*G*F / (4 cos_v cos_l):  D = GGX distribution of microfacets (roughness),
//               G = Smith shadowing between microfacets, F = Schlick Fresnel (more mirror-
//               like at grazing angles; F0 = 4% for non-metals, = albedo for metals)
//  Light sources: the sun (parallel rays, soft shadow), the lamp (inverse-square falloff,
//  soft shadow), a dim sky from all directions scaled by ambient occlusion, and one
//  mirror-bounce ray for glossy reflections. It is not a path tracer: light that bounces
//  diffusely between surfaces is not simulated.
//    vdir  = unit vector from the surface back toward the viewer
//    depth = 0 for what the camera sees, 1 inside a reflection (no further bounce)
// =====================================================================================
static V shade_pbr(Hit h, V vdir, int depth) {
    V p = h.p; double eps = m_max(SURF_EPS, PIXEL_EPS * SUBPIX * h.t), hh = eps * 0.9;
    // ---- surface normal: gradient of the distance estimate from 4 probes on a tetrahedron
    V k1 = v(1, -1, -1), k2 = v(-1, -1, 1), k3 = v(-1, 1, -1), k4 = v(1, 1, 1);
    V n = add(add(mul(k1, map(add(p, mul(k1, hh))).de), mul(k2, map(add(p, mul(k2, hh))).de)),
              add(mul(k3, map(add(p, mul(k3, hh))).de), mul(k4, map(add(p, mul(k4, hh))).de)));
    n = nrm(n);
    if (dot(n, vdir) < 0) n = nrm(add(n, mul(vdir, -1.1 * dot(n, vdir))));   // never face away from the viewer
    V pp = add(p, mul(n, eps * 2.5));                                        // lift off the surface for secondary rays
    // ---- material from the orbit data (see B4)
    R r = h.r;
    V colA = pal(BULB_PAL_FREQ * r.t1 + BULB_PAL_PHASE, BULB_PAL_A, BULB_PAL_B, v(1, 1, 1), BULB_PAL_D);
    V colB = pal(BOX_PAL_FREQ * r.t2 + BOX_PAL_PHASE, BOX_PAL_A, BOX_PAL_B, v(1, 1, 1), BOX_PAL_D);
    double w = sstep(0.12, 0.88, r.wavg), weave = 4 * r.wavg * (1 - r.wavg);   // w: 0 box .. 1 bulb; weave: 1 where shared
    V alb = mix(colB, colA, w); alb = mix(alb, WEAVE_COLOR, WEAVE_TINT * weave * weave);
    alb = v(clampd(alb.x, ALBEDO_MIN, ALBEDO_MAX), clampd(alb.y, ALBEDO_MIN, ALBEDO_MAX), clampd(alb.z, ALBEDO_MIN, ALBEDO_MAX));
    alb = v(alb.x * alb.x * 0.6 + alb.x * 0.4, alb.y * alb.y * 0.6 + alb.y * 0.4, alb.z * alb.z * 0.6 + alb.z * 0.4); // deepen: display colour -> reflectance
    double metal = clampd(METAL_MAX * weave * weave, 0, METAL_MAX);
    double rough = clampd(ROUGH_BASE - ROUGH_BOX_DROP * (1 - w) + ROUGH_VAR * m_sin(ROUGH_VAR_FREQ * r.t2), ROUGH_MIN, ROUGH_MAX);
    V F0 = mix(v(0.04, 0.04, 0.04), alb, metal);                               // mirror reflectance at normal incidence
    double NV = clampd(dot(n, vdir), 1e-3, 1), a = rough * rough, a2 = a * a, kg = (rough + 1) * (rough + 1) / 8;
    // ---- ambient occlusion: is there geometry close above the surface?
    double ao = 0, sc = 1;
    for (int i = 1; i <= 5; i++) { double hr = AO_START + AO_STEP * i; double d = map(add(pp, mul(n, hr))).de; ao += (hr - m_min(d, hr)) * sc; sc *= AO_FALLOFF; }
    ao = clampd(1 - AO_STRENGTH * ao, AO_FLOOR, 1);
    V out = v(0, 0, 0);
    // ---- direct light: li = 0 sun, li = 1 lamp
    for (int li = 0; li < 2; li++) {
        V L; double dist = 1e9; V Li;                                          // direction to light, distance, incoming light
        if (li == 0) { L = SUN; Li = mul(SUN_COLOR, SUN_POWER); }
        else { V dl = sub(LAMP_POS, pp); dist = len(dl); L = mul(dl, 1 / dist); Li = mul(LAMP_COLOR, LAMP_POWER / (dist * dist + 1e-4)); }
        double NL = dot(n, L); if (NL <= 0) continue;                          // light is behind the surface
        double sh = shadow(pp, L, li == 0 ? SUN_SHADOW_RANGE : dist, li == 0 ? SUN_SHADOW_SHARP : LAMP_SHADOW_SHARP); if (sh <= 0) continue;
        V H = nrm(add(L, vdir)); double NH = clampd(dot(n, H), 0, 1), VH = clampd(dot(vdir, H), 0, 1);
        double dn = NH * NH * (a2 - 1) + 1, D = a2 / (M_PI * dn * dn);                       // GGX
        double G = (NV / (NV * (1 - kg) + kg)) * (NL / (NL * (1 - kg) + kg));                // Smith
        double f5 = m_pow(1 - VH, 5); V F = add(F0, mul(sub(v(1, 1, 1), F0), f5));             // Schlick
        V spec = mul(F, D * G / (4 * NV * NL + 1e-4));
        V kd = mul(sub(v(1, 1, 1), F), 1 - metal);
        V brdf = add(vmul(kd, mul(alb, 1 / M_PI)), spec);
        out = add(out, mul(vmul(brdf, Li), NL * sh));
    }
    // ---- sky light on the diffuse part, and one mirror bounce for the specular part
    double f5v = m_pow(1 - NV, 5); V Fv = add(F0, mul(sub(v(m_max(1 - rough, F0.x), m_max(1 - rough, F0.y), m_max(1 - rough, F0.z)), F0), f5v));
    V amb = mul(SKY_AMBIENT, AMBIENT);
    out = add(out, mul(vmul(vmul(sub(v(1, 1, 1), Fv), mul(alb, 1 - metal)), amb), ao));
    V rdir = sub(mul(n, 2 * dot(n, vdir)), vdir);                              // mirror direction
    double gloss = (1 - rough) * (1 - rough), wr = m_max(Fv.x, m_max(Fv.y, Fv.z)) * gloss;
    V env;
    if (REFLECT && depth == 0 && wr > REFL_MIN_WEIGHT) {
        Hit h2 = march(pp, rdir, REFL_RANGE, REFL_STEPS, 0, REFL_EPS_MUL);
        env = h2.hit ? shade_pbr(h2, mul(rdir, -1), 1) : (h2.absorbed ? v(0, 0, 0) : sky(h2.rd));
        out = add(out, mul(vmul(Fv, env), gloss));
        out = add(out, mul(vmul(Fv, amb), ao * (1 - gloss)));
    } else out = add(out, mul(vmul(Fv, amb), ao));
    // ---- gravitational redshift cue (B8): light from deep in a gravity well arrives redder and dimmer
    double al = clampd(r.a0, 0, 1);
    return vmul(out, v(m_pow(al, REDSHIFT_R), m_pow(al, REDSHIFT_G), m_pow(al, REDSHIFT_B)));
}

// =====================================================================================
//  SECTION J - PARAMETER TABLE, SCENE TRANSFER, ROW RENDERER, FINGERPRINT
//  Everything above works on the variables of SECTION A. This section is the doorway to
//  them for the two programs:
//    parse_number()        read a decimal number, the same way on every machine
//    set_param()           set one parameter by its command-line name
//    setup_scene()         derive the positions of the masses, the camera frame, etc.
//    scene_to_text()       all parameters as text, the form in which the client sends them
//    scene_from_text()     ... and in which a server loads them
//    render_rows()         render a band of image rows into finished 8-bit pixels
//    check_arithmetic()    does this build calculate like every other build?
//    render_fingerprint()  a number that is equal on two machines only if they would
//                          render the same pixels
// =====================================================================================

// ---- J1. Every parameter of SECTION A that changes the picture, by name --------------
struct Param { const char *name; char type; void *ptr; };      // type: 'i' = int, 'd' = double
static const Param PARAMS[] = {
    {"w", 'i', &IMG_W}, {"h", 'i', &IMG_H}, {"aa", 'i', &AA},
    {"cx", 'd', &CAM.x}, {"cy", 'd', &CAM.y}, {"cz", 'd', &CAM.z},
    {"lx", 'd', &LOOK.x}, {"ly", 'd', &LOOK.y}, {"lz", 'd', &LOOK.z}, {"fov", 'd', &FOV},
    {"m1", 'd', &M1}, {"m2", 'd', &M2}, {"a", 'd', &ORBIT_A}, {"e", 'd', &ORBIT_E},
    {"phase", 'd', &ORBIT_PHASE}, {"incl", 'd', &ORBIT_INCL},
    {"wa", 'd', &W_MASS_POW}, {"wb", 'd', &W_DIST_POW}, {"lapse", 'd', &LAPSE}, {"lens", 'd', &LENS},
    {"pn", 'd', &BULB_POWER}, {"sa", 'd', &BULB_SIZE}, {"bs", 'd', &BOX_SCALE}, {"sb", 'd', &BOX_SIZE},
    {"minr2", 'd', &BOX_MINR2}, {"maxit", 'i', &MAX_ITER}, {"bail", 'd', &BAILOUT},
    {"epsw", 'd', &SURF_EPS}, {"fud", 'd', &STEP_SAFETY}, {"steps", 'i', &MAX_STEPS},
    {"sx", 'd', &SUN_DIR.x}, {"sy", 'd', &SUN_DIR.y}, {"sz", 'd', &SUN_DIR.z}, {"suni", 'd', &SUN_POWER},
    {"px", 'd', &LAMP_POS.x}, {"py", 'd', &LAMP_POS.y}, {"pz", 'd', &LAMP_POS.z}, {"lampi", 'd', &LAMP_POWER},
    {"ambi", 'd', &AMBIENT}, {"expo", 'd', &EXPOSURE}, {"refl", 'i', &REFLECT},
};
static const int N_PARAMS = (int)(sizeof PARAMS / sizeof PARAMS[0]);

// Reads a decimal number such as 12, -0.5, .25 or 3e-4; false if the text is not one.
// The C library's atof() is not used because its last digit is not guaranteed on every
// system. This reads the digits as a whole number and scales it by a power of ten, which
// is exact arithmetic for the numbers people type (up to 15 digits) and, for any input,
// the same arithmetic everywhere: the same text gives the same double on every machine.
static inline bool parse_number(const char *s, double *value) {
    static const double TEN[23] = {1e0, 1e1, 1e2, 1e3, 1e4, 1e5, 1e6, 1e7, 1e8, 1e9, 1e10, 1e11, 1e12, 1e13, 1e14, 1e15,
                                   1e16, 1e17, 1e18, 1e19, 1e20, 1e21, 1e22};           // the powers of ten a double holds exactly
    while (*s == ' ') s++;
    bool neg = false; if (*s == '+' || *s == '-') neg = *s++ == '-';
    unsigned long long m = 0; int e10 = 0, kept = 0; bool any = false;
    for (; *s >= '0' && *s <= '9'; s++) { any = true; if (kept < 19) { m = m * 10 + (unsigned)(*s - '0'); if (m) kept++; } else e10++; }
    if (*s == '.') for (s++; *s >= '0' && *s <= '9'; s++) { any = true; if (kept < 19) { m = m * 10 + (unsigned)(*s - '0'); if (m) kept++; e10--; } }
    if (!any) return false;
    if (*s == 'e' || *s == 'E') {
        s++; bool eneg = false; if (*s == '+' || *s == '-') eneg = *s++ == '-';
        int e = 0; any = false;
        for (; *s >= '0' && *s <= '9'; s++) { any = true; if (e < 10000) e = e * 10 + (*s - '0'); }
        if (!any) return false;
        e10 += eneg ? -e : e;
    }
    while (*s == ' ') s++;
    if (*s) return false;                                      // something after the number
    double x = (double)m;
    while (e10 > 0) { int k = e10 > 22 ? 22 : e10; x *= TEN[k]; e10 -= k; }
    while (e10 < 0) { int k = e10 < -22 ? 22 : -e10; x /= TEN[k]; e10 += k; }
    *value = neg ? -x : x;
    return true;
}

// Sets one parameter. Returns its index in PARAMS, or -1 if the name is unknown.
static inline int set_param(const char *name, double x) {
    for (int i = 0; i < N_PARAMS; i++) {
        if (strcmp(name, PARAMS[i].name)) continue;
        if (PARAMS[i].type == 'd') *(double *)PARAMS[i].ptr = x;
        else *(int *)PARAMS[i].ptr = x > 2e9 ? 2000000000 : (x > -2e9 ? (int)x : -2000000000);  // (also maps "not a number" to a value that is refused)
        if (!strcmp(name, "px")) LAMP_SET = true;      // as in the original: giving px cancels headlamp=1
        return i;
    }
    return -1;
}

// The 64 bits of a double, and back. This is how numbers travel between machines.
static inline unsigned long long bits_of(double x) { unsigned long long u; memcpy(&u, &x, sizeof u); return u; }
static inline double from_bits(unsigned long long u) { double x; memcpy(&x, &u, sizeof x); return x; }
static inline std::string hex64(unsigned long long u) {
    std::string text; for (int shift = 60; shift >= 0; shift -= 4) text += "0123456789abcdef"[(u >> shift) & 15];
    return text;
}

// Refuses values that would crash the renderer, exhaust memory or keep it busy forever.
// Returns NULL when all is well, otherwise the complaint. A server runs this on whatever
// a client sends, so it must not trust anything.
static inline const char *check_params() {
    if (IMG_W < 1 || IMG_W > 32768 || IMG_H < 1 || IMG_H > 32768) return "w and h must be between 1 and 32768";
    if (AA < 1 || AA > 16) return "aa must be between 1 and 16";
    if (MAX_ITER < 1 || MAX_ITER > 100000) return "maxit must be between 1 and 100000";
    if (MAX_STEPS < 1 || MAX_STEPS > 10000000) return "steps must be between 1 and 10000000";
    for (int i = 0; i < N_PARAMS; i++)
        if (PARAMS[i].type == 'd' && ((bits_of(*(const double *)PARAMS[i].ptr) >> 52) & 0x7ff) == 0x7ff) return "every value must be a finite number";
    return NULL;
}

// ---- J2. Quantities derived from the parameters --------------------------------------
static V CAM_FW, CAM_RT, CAM_UP;     // camera frame: forward, right, up
static double TAN_HALF_FOV;

// Call after the parameters are final and before find_pockets() or render_rows().
static inline void setup_scene() {
    // ---- place the two masses on a Kepler orbit about their barycentre (the origin)
    //      solve Kepler's equation  E - e sin E = M  for the eccentric anomaly E
    double Mt = M1 + M2, Ma = ORBIT_PHASE * M_PI / 180, E = Ma;
    for (int i = 0; i < 30; i++) E -= (E - ORBIT_E * m_sin(E) - Ma) / (1 - ORBIT_E * m_cos(E));
    double ox = ORBIT_A * (m_cos(E) - ORBIT_E), oz = ORBIT_A * sqrt(1 - ORBIT_E * ORBIT_E) * m_sin(E), ci = m_cos(ORBIT_INCL * M_PI / 180), si = m_sin(ORBIT_INCL * M_PI / 180);
    V rel = v(ox, oz * si, oz * ci);                      // vector from mass 1 to mass 2
    P1 = mul(rel, -M2 / Mt); P2 = mul(rel, M1 / Mt); BARY = v(0, 0, 0);
    S1M = m_pow(M1, W_MASS_POW); S2M = m_pow(M2, W_MASS_POW);
    SUN = nrm(SUN_DIR); if (!LAMP_SET) LAMP_POS = CAM;
    // ---- camera frame: forward, right, up
    CAM_FW = nrm(sub(LOOK, CAM)); CAM_RT = nrm(cross(CAM_FW, v(0, 1, 0))); CAM_UP = cross(CAM_RT, CAM_FW);
    TAN_HALF_FOV = m_tan(FOV * M_PI / 360); SUBPIX = 2 * TAN_HALF_FOV / (IMG_H * AA);
}

// ---- J3. A scene as text -------------------------------------------------------------
// One "name=value" per line, every parameter of the table. Whole numbers are written in
// decimal; the others as the 16 hex digits of their 64 bits (cx=0x3ffa8f5c28f5c28f), so
// that a server starts from exactly the bits the client has and no system's routine for
// printing or reading decimals is involved. Call after setup_scene(), so that a headlamp
// travels as an ordinary lamp position.
static inline std::string scene_to_text() {
    std::string text;
    for (int i = 0; i < N_PARAMS; i++) {
        text += PARAMS[i].name; text += '=';
        if (PARAMS[i].type == 'd') text += "0x" + hex64(bits_of(*(const double *)PARAMS[i].ptr));
        else { char number[16]; snprintf(number, sizeof number, "%d", *(const int *)PARAMS[i].ptr); text += number; }
        text += '\n';
    }
    return text;
}

// Loads a scene written by scene_to_text() and prepares the renderer for it. The text
// must name every parameter of the table and nothing else: that is what catches a client
// and a server built from different versions of this file. Returns NULL on success,
// otherwise what is wrong (the parameters are then in an undefined state).
static inline const char *scene_from_text(const std::string &text) {
    std::vector<char> seen((size_t)N_PARAMS, 0);
    for (size_t pos = 0; pos < text.size();) {
        size_t end = text.find('\n', pos); if (end == std::string::npos) end = text.size();
        std::string line = text.substr(pos, end - pos); pos = end + 1;
        if (line.empty()) continue;
        size_t eq = line.find('='); if (eq == std::string::npos) return "scene: a line is not name=value";
        const char *val = line.c_str() + eq + 1; double x;
        if (val[0] == '0' && val[1] == 'x') {                  // the 64 bits of a double
            unsigned long long u = 0; int n = 0;
            for (const char *c = val + 2; *c; c++, n++) {
                int digit = *c >= '0' && *c <= '9' ? *c - '0' : (*c >= 'a' && *c <= 'f' ? *c - 'a' + 10 : -1);
                if (digit < 0 || n >= 16) return "scene: a value is not 16 hex digits";
                u = u << 4 | (unsigned)digit;
            }
            if (n != 16) return "scene: a value is not 16 hex digits";
            x = from_bits(u);
        }
        else if (!parse_number(val, &x)) return "scene: a value is not a number";
        int i = set_param(line.substr(0, eq).c_str(), x);
        if (i < 0) return "scene: unknown parameter (were client and server built from the same renderer.h?)";
        seen[(size_t)i] = 1;
    }
    for (int i = 0; i < N_PARAMS; i++) if (!seen[(size_t)i]) return "scene: a parameter is missing (were client and server built from the same renderer.h?)";
    const char *err = check_params(); if (err) return err;
    setup_scene(); return NULL;
}

// ---- J4. Rendering ---------------------------------------------------------------------
// The colour of pixel (x, y) of the IMG_W x IMG_H image before it is cut down to 8 bits:
// tone-mapped, each channel in 0..1.
static inline V pixel_colour(int x, int y) {
    const int W = IMG_W, H = IMG_H; const double tf = TAN_HALF_FOV;
    V acc = v(0, 0, 0);
    for (int sy = 0; sy < AA; sy++) for (int sx = 0; sx < AA; sx++) {        // AA x AA regular sub-pixel grid
        double u = ((x + (sx + 0.5) / AA) / W * 2 - 1) * tf * W / H, w_ = (1 - (y + (sy + 0.5) / AA) / H * 2) * tf;
        V rd = nrm(add(CAM_FW, add(mul(CAM_RT, u), mul(CAM_UP, w_))));
        Hit h = march(CAM, rd, PRIMARY_RANGE, MAX_STEPS, 1, 1.0);
        V c = h.hit ? shade_pbr(h, mul(h.rd, -1), 0) : (h.absorbed ? v(0, 0, 0) : sky(h.rd));
        // tone-map each sample before averaging, so very bright edges still antialias cleanly
        acc = add(acc, v(m_pow(aces(c.x * EXPOSURE), 1 / GAMMA), m_pow(aces(c.y * EXPOSURE), 1 / GAMMA), m_pow(aces(c.z * EXPOSURE), 1 / GAMMA)));
    }
    return mul(acc, 1.0 / (AA * AA));
}

// One finished pixel, as 3 bytes R G B: vignette, then 8 bits.
static inline void render_pixel(int x, int y, unsigned char *out) {
    const int W = IMG_W, H = IMG_H;
    V acc = pixel_colour(x, y);
    // (The original kept the image in single precision before this step; so does this.)
    float lin[3] = {(float)acc.x, (float)acc.y, (float)acc.z};
    double dx = (x + 0.5) / W - 0.5, dy = (y + 0.5) / H - 0.5, vg = 1 - VIGNETTE * (dx * dx + dy * dy);
    for (int k = 0; k < 3; k++) {
        double q = lin[k] * vg;
        out[k] = (unsigned char)(q > 0 ? (q < 1 ? 255 * q + 0.5 : 255.0) : 0.0);     // clamp to 0..1; "not a number" becomes 0 on every processor
    }
}

// Renders image rows y0 .. y1-1 (row 0 is the top of the image) into rgb, which must hold
// (y1 - y0) * IMG_W * 3 bytes: R G B per pixel, left to right, top row first. The pixels
// are finished (tone-mapped, vignetted, 8 bit) and every pixel depends only on its own
// position, so bands rendered by different machines simply stack into the image.
//
// The band is shared between nthreads threads. Pixels differ enormously in cost (sky is
// nearly free, a glossy crevice is not), so the threads do not get fixed shares: each
// keeps taking the next few unrendered pixels until none are left. That keeps all cores
// busy even when the band is a single row.
static const size_t PIXELS_PER_GRAB = 8;

static inline void render_rows(int y0, int y1, unsigned char *rgb, int nthreads) {
    const size_t W = (size_t)IMG_W, total = W * (size_t)(y1 - y0);
    std::atomic<size_t> next(0);
    auto work = [&]() {
        for (;;) {
            size_t i = next.fetch_add(PIXELS_PER_GRAB), end = std::min(total, i + PIXELS_PER_GRAB);
            if (i >= total) break;
            for (; i < end; i++) render_pixel((int)(i % W), y0 + (int)(i / W), rgb + 3 * i);
        }
    };
    std::vector<std::thread> pool;
    try { for (int t = 1; t < nthreads; t++) pool.emplace_back(work); }
    catch (...) { }                    // the system refused another thread: carry on with those we have
    work();                            // the calling thread is one of the workers
    for (std::thread &t : pool) t.join();
}

// Number of threads to use when the user did not say: one per logical processor.
static inline int default_threads() { unsigned n = std::thread::hardware_concurrency(); return n ? (int)n : 1; }

// ---- J5. Proof that this build calculates like every other ----------------------------
// The picture is the same on every machine because every machine does the same exact
// arithmetic (see samemath.h). That rests on how the program was compiled, so it is not
// taken on trust: each program tests itself when it starts, and a client only accepts
// servers whose fingerprint equals its own.

// Folds a number into a running hash (FNV-1a over its 8 bytes).
static inline unsigned long long hash_number(unsigned long long h, double x) {
    unsigned long long u = x != x ? 0x7ff8000000000000ull : bits_of(x);   // all "not a number" values alike: their sign differs between processors
    for (int i = 0; i < 8; i++) { h ^= (u >> (8 * i)) & 255; h *= 1099511628211ull; }
    return h;
}

// True if the compiler fuses a*b+c into one operation, which rounds once instead of
// twice and so changes last digits. (1 + 2^-27) squared is 1 + 2^-26 + 2^-54; the last
// term is lost when the product is rounded, and kept when it is fused with the addition.
static inline bool fuses_multiply_add() {
    volatile double one_and_a_bit = 1 + 1.0 / 134217728, minus_square = -(1 + 1.0 / 67108864);
    double a = one_and_a_bit, b = one_and_a_bit, c = minus_square;
    return a * b + c != 0;
}

// A hash of the results of all the maths functions over a few thousand arguments.
static inline unsigned long long math_fingerprint() {
    unsigned long long h = 14695981039346656037ull, r = 0x9e3779b97f4a7c15ull;
    for (int i = 0; i < 4000; i++) {
        double u[3];                                           // three numbers in 0..1 from whole-number arithmetic
        for (int k = 0; k < 3; k++) { r = r * 6364136223846793005ull + 1442695040888963407ull; u[k] = (double)(r >> 11) / 9007199254740992.0; }
        double ang = (u[0] - 0.5) * 50, far_ang = (u[1] + 0.1) * 1e7 * (i % 5 == 0 ? 1e40 : 1), pos = u[2] * 8 + 1e-3, s, c;
        h = hash_number(h, m_sin(ang)); h = hash_number(h, m_cos(ang)); h = hash_number(h, m_tan(ang));
        m_sincos(far_ang, &s, &c); h = hash_number(h, s); h = hash_number(h, c); h = hash_number(h, m_tan(far_ang));
        h = hash_number(h, m_acos(2 * u[1] - 1)); h = hash_number(h, m_atan2(u[0] - 0.5, u[2] - 0.5));
        h = hash_number(h, m_exp(ang)); h = hash_number(h, m_exp((u[1] - 0.5) * 1480));
        h = hash_number(h, m_log(pos)); h = hash_number(h, m_log(u[1] * 1e-300));
        h = hash_number(h, m_pow(pos, (u[0] - 0.5) * 19)); h = hash_number(h, m_pow(u[1], 1 / 2.2)); h = hash_number(h, m_pow(u[0] * 1e-30, u[1] * 12));
        h = hash_number(h, m_pow(pos, 6)); h = hash_number(h, m_pow(u[1], 3000)); h = hash_number(h, m_pow(pos, -7));
        h = hash_number(h, m_pow(pos, 2.5)); h = hash_number(h, m_pow(ang, 3)); h = hash_number(h, m_pow(pos * 1e9, -3.5));
        h = hash_number(h, sqrt(pos)); h = hash_number(h, floor(ang)); h = hash_number(h, fabs(ang));
        h = hash_number(h, u[0] * u[1] + u[2]); h = hash_number(h, (u[0] - u[1]) / (u[2] + 0.1)); h = hash_number(h, u[0] * pos - u[1] * ang);
        h = hash_number(h, (double)(float)pos); h = hash_number(h, (double)to_int(ang * 1e8)); h = hash_number(h, u[2] * 1e-310);
    }
    return h;
}
static const unsigned long long MATH_FINGERPRINT = 0x568b2148228fb9a0ull;     // what math_fingerprint() gives in a correct build

// Call when a program starts. Returns false, and says why on stderr, if this build does
// not calculate like the reference: its pixels could then differ from other machines'.
static inline bool check_arithmetic() {
    unsigned long long got = math_fingerprint();
    if (got == MATH_FINGERPRINT) return true;
    fprintf(stderr, "WARNING: this build does not calculate like the others (maths fingerprint %s, should be %s).\n"
                    "         Pixels it renders can differ from those of other machines.\n%s"
                    "         Rebuild with the command README.md gives for this platform.\n",
            hex64(got).c_str(), hex64(MATH_FINGERPRINT).c_str(),
            fuses_multiply_add() ? "         Cause: the compiler fuses multiply-add; g++ and clang++ need the option -ffp-contract=off.\n" : "");
    return false;
}

// Two small test scenes that between them use every part of the renderer: the first is
// an inside view like the reference image, the second an outside view with everything
// unusual (fractional exponents, an eccentric tilted orbit, a negative box scale, weaker
// lensing and time dilation). Every parameter must be named.
static const char *const PROBE_SCENES[2] = {
    "w=16 h=10 aa=1 cx=1.66 cy=-0.36 cz=0.2 lx=0.3 ly=0.3 lz=0.5 fov=100 m1=0.04 m2=0.04 a=2.6 e=0 phase=0 incl=0 "
    "wa=2 wb=6 lapse=1 lens=1 pn=8 sa=1 bs=2 sb=0.22 minr2=0.25 maxit=14 bail=1e9 epsw=4.3e-4 fud=0.45 steps=300 "
    "sx=0.7 sy=0.35 sz=-0.45 suni=7 px=1.55 py=-0.1 pz=0.5 lampi=0.5 ambi=1 expo=1 refl=1",
    "w=16 h=10 aa=1 cx=-2.2 cy=2.2 cz=-1.8 lx=0.87 ly=0 lz=0 fov=55 m1=0.03 m2=0.06 a=2.4 e=0.3 phase=40 incl=20 "
    "wa=1.5 wb=2.5 lapse=0.6 lens=0.7 pn=3.5 sa=1.1 bs=-1.5 sb=0.25 minr2=0.2 maxit=12 bail=1e8 epsw=6e-4 fud=0.5 steps=250 "
    "sx=-0.43 sy=1.03 sz=-0.23 suni=6 px=-2.2 py=2.2 pz=-1.8 lampi=0.4 ambi=1.2 expo=1.1 refl=1",
};

// Renders the test scenes and hashes every colour at full precision, on top of the maths
// fingerprint. Two builds give the same number only if they calculate alike AND were made
// from the same renderer (same SECTION B, same code); then they render the same pixels.
// NOTE: this replaces the current scene. A caller that has one must load it again.
static inline unsigned long long render_fingerprint() {
    unsigned long long h = math_fingerprint();
    for (int p = 0; p < 2; p++) {
        std::string text = PROBE_SCENES[p]; int named = 0;
        for (size_t pos = 0; pos < text.size();) {
            size_t end = text.find(' ', pos); if (end == std::string::npos) end = text.size();
            std::string item = text.substr(pos, end - pos); pos = end + 1;
            size_t eq = item.find('='); double x = 0;
            if (eq != std::string::npos && parse_number(item.c_str() + eq + 1, &x) && set_param(item.substr(0, eq).c_str(), x) >= 0) named++;
        }
        if (named != N_PARAMS) fprintf(stderr, "renderer.h: PROBE_SCENES[%d] must name every parameter of the table once\n", p);
        setup_scene();
        for (int y = 0; y < IMG_H; y++) for (int x = 0; x < IMG_W; x++) {
            V c = pixel_colour(x, y); unsigned char rgb[3]; render_pixel(x, y, rgb);
            h = hash_number(h, c.x); h = hash_number(h, c.y); h = hash_number(h, c.z);
            h = hash_number(h, rgb[0] * 65536.0 + rgb[1] * 256.0 + rgb[2]);
        }
    }
    return h;
}

#endif // SHPBR_RENDERER_H

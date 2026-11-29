// =====================================================================================
//  samemath.h - maths functions that give the same answer on every machine
//
//  WHY
//    The C library's sin, cos, tan, acos, atan2, exp, log and pow are allowed to be a
//    little inexact, and Linux, macOS and Windows each ship their own, which disagree in
//    the last digit for some arguments. In a fractal, a last-digit disagreement can put an
//    edge on the other side of a pixel. The functions in this file are compiled into the
//    program instead of taken from the system, so every machine executes the very same
//    sequence of + - * / and sqrt. Those five operations are defined exactly by the IEEE
//    754 standard that all current processors follow, so the results are the same down to
//    the last bit: Windows, macOS, Linux; Intel, AMD, Apple Silicon, ARM; any compiler.
//
//  WHAT YOU GET
//      m_sin  m_cos  m_sincos  m_tan  m_acos  m_atan2  m_exp  m_log  m_pow  m_min  m_max
//    sqrt(), fabs() and floor() of the C library may be used directly: the standard
//    pins their results down completely.
//
//  WHAT IT ASKS OF THE COMPILER (the build commands in README.md do this)
//    - no "fast math"            (g++/clang++: no -ffast-math or -Ofast;  cl: no /fp:fast)
//    - no fused multiply-add     (g++/clang++: -ffp-contract=off;  for cl and clang this
//                                 file switches it off itself)
//    - a 64-bit build
//    Fast math is refused at compile time just below. The rest is checked when a program
//    starts, by math_fingerprint() in renderer.h.
//
//  WHERE THE CODE COMES FROM
//    Everything between the two "FDLIBM" lines is fdlibm, the "freely distributable
//    libm" written at Sun Microsystems, in the version maintained by FreeBSD and packaged
//    as openlibm (https://github.com/JuliaMath/openlibm). It was written for exactly this
//    purpose (Java's StrictMath is defined by it). The copyright notice of every original
//    file is kept in front of its code. Changes made here, all by program so that no
//    constant was retyped: each file sits in its own namespace; functions are static
//    inline; __kernel_x and __ieee754_x are named kernel_x and ieee754_x; the two hex
//    floating-point literals are written in decimal; four left shifts of negative
//    integers are done on the unsigned type (same bits, defined in every C++ version);
//    log(0) divides by a volatile zero, not by the constant one, as FreeBSD's own file
//    does today (same -inf; Visual C++ refuses to compile a constant division by zero);
//    table entries that only long double needs are left out; the long descriptions of the
//    methods are left out (see the originals).
// =====================================================================================
#ifndef SHPBR_SAMEMATH_H
#define SHPBR_SAMEMATH_H

#if defined(__FAST_MATH__) || defined(_M_FP_FAST)
#error "Build without fast math (-ffast-math, -Ofast, /fp:fast): identical pixels on every machine need exact IEEE arithmetic. See README.md."
#endif
#if defined(__FLT_EVAL_METHOD__) && __FLT_EVAL_METHOD__ != 0
#error "This is a build with extended-precision arithmetic (32-bit x86?). Make a 64-bit build, or add -msse2 -mfpmath=sse. See README.md."
#endif

// No fused multiply-add: a*b+c must be rounded twice, as written, on every machine.
#if defined(_MSC_VER) && !defined(__clang__)
#pragma fp_contract(off)
#elif defined(__clang__)
#pragma STDC FP_CONTRACT OFF
#endif                                 // g++ has no such switch in the source: use -ffp-contract=off

#include <math.h>                      // sqrt fabs floor copysign: exact by definition
#include <stdint.h>
#include <string.h>

// Old numerical code trips many style warnings that mean nothing here.
#if defined(_MSC_VER) && !defined(__clang__)
#pragma warning(push)
#pragma warning(disable: 4018 4100 4127 4146 4244 4245 4305 4389 4456 4457 4458 4459 4701 4703 4723 4756)
#elif defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wsign-compare"
#pragma GCC diagnostic ignored "-Wparentheses"
#pragma GCC diagnostic ignored "-Wunused-variable"
#pragma GCC diagnostic ignored "-Wunused-function"
#if !defined(__clang__)
#pragma GCC diagnostic ignored "-Wmaybe-uninitialized"
#endif
#endif

// ===================================== FDLIBM ========================================
namespace samemath_impl {

typedef uint32_t u_int32_t;

// Reading and writing the two 32-bit halves of a double (the originals use a union).
#define EXTRACT_WORDS(hi, lo, d) do { double sm_d = (d); uint64_t sm_u; memcpy(&sm_u, &sm_d, 8); (hi) = (u_int32_t)(sm_u >> 32); (lo) = (u_int32_t)sm_u; } while (0)
#define GET_HIGH_WORD(hi, d)     do { double sm_d = (d); uint64_t sm_u; memcpy(&sm_u, &sm_d, 8); (hi) = (u_int32_t)(sm_u >> 32); } while (0)
#define GET_LOW_WORD(lo, d)      do { double sm_d = (d); uint64_t sm_u; memcpy(&sm_u, &sm_d, 8); (lo) = (u_int32_t)sm_u; } while (0)
#define INSERT_WORDS(d, hi, lo)  do { uint64_t sm_u = ((uint64_t)(u_int32_t)(hi) << 32) | (u_int32_t)(lo); memcpy(&(d), &sm_u, 8); } while (0)
#define SET_HIGH_WORD(d, hi)     do { uint64_t sm_u; memcpy(&sm_u, &(d), 8); sm_u = (sm_u & 0xffffffffu) | ((uint64_t)(u_int32_t)(hi) << 32); memcpy(&(d), &sm_u, 8); } while (0)
#define SET_LOW_WORD(d, lo)      do { uint64_t sm_u; memcpy(&sm_u, &(d), 8); sm_u = (sm_u & ~(uint64_t)0xffffffffu) | (u_int32_t)(lo); memcpy(&(d), &sm_u, 8); } while (0)
#define STRICT_ASSIGN(type, lval, rval) ((lval) = (rval))

// ---- s_scalbn.c ----------------------------------------------------------------
/* @(#)s_scalbn.c 5.1 93/09/24 */
/*
 * ====================================================
 * Copyright (C) 1993 by Sun Microsystems, Inc. All rights reserved.
 *
 * Developed at SunPro, a Sun Microsystems, Inc. business.
 * Permission to use, copy, modify, and distribute this
 * software is freely granted, provided that this notice
 * is preserved.
 * ====================================================
 */

/*
 * scalbn (double x, int n)
 * scalbn(x,n) returns x* 2**n  computed by  exponent
 * manipulation rather than by actually performing an
 * exponentiation or a multiplication.
 */
namespace s_scalbn {
static const double
two54   =  1.80143985094819840000e+16, /* 0x43500000, 0x00000000 */
twom54  =  5.55111512312578270212e-17, /* 0x3C900000, 0x00000000 */
huge   = 1.0e+300,
tiny   = 1.0e-300;

static inline double
scalbn (double x, int n)
{
        int32_t k,hx,lx;
        EXTRACT_WORDS(hx,lx,x);
        k = (hx&0x7ff00000)>>20;                /* extract exponent */
        if (k==0) {                             /* 0 or subnormal x */
            if ((lx|(hx&0x7fffffff))==0) return x; /* +-0 */
            x *= two54;
            GET_HIGH_WORD(hx,x);
            k = ((hx&0x7ff00000)>>20) - 54;
            if (n< -50000) return tiny*x;       /*underflow*/
            }
        if (k==0x7ff) return x+x;               /* NaN or Inf */
        k = k+n;
        if (k >  0x7fe) return huge*copysign(huge,x); /* overflow  */
        if (k > 0)                              /* normal result */
            {SET_HIGH_WORD(x,(hx&0x800fffff)|(k<<20)); return x;}
        if (k <= -54) {
            if (n > 50000)      /* in case integer overflow in n+k */
                return huge*copysign(huge,x);   /*overflow*/
            else return tiny*copysign(tiny,x);  /*underflow*/
        }
        k += 54;                                /* subnormal result */
        SET_HIGH_WORD(x,(hx&0x800fffff)|(k<<20));
        return x*twom54;
}
}
using s_scalbn::scalbn;

// ---- k_rem_pio2.c --------------------------------------------------------------
/* @(#)k_rem_pio2.c 1.3 95/01/18 */
/*
 * ====================================================
 * Copyright (C) 1993 by Sun Microsystems, Inc. All rights reserved.
 *
 * Developed at SunSoft, a Sun Microsystems, Inc. business.
 * Permission to use, copy, modify, and distribute this
 * software is freely granted, provided that this notice
 * is preserved.
 * ====================================================
 */
namespace k_rem_pio2 {
static const int init_jk[] = {3,4,4,6}; /* initial value for jk */

static const int32_t ipio2[] = {
0xA2F983, 0x6E4E44, 0x1529FC, 0x2757D1, 0xF534DD, 0xC0DB62,
0x95993C, 0x439041, 0xFE5163, 0xABDEBB, 0xC561B7, 0x246E3A,
0x424DD2, 0xE00649, 0x2EEA09, 0xD1921C, 0xFE1DEB, 0x1CB129,
0xA73EE8, 0x8235F5, 0x2EBB44, 0x84E99C, 0x7026B4, 0x5F7E41,
0x3991D6, 0x398353, 0x39F49C, 0x845F8B, 0xBDF928, 0x3B1FF8,
0x97FFDE, 0x05980F, 0xEF2F11, 0x8B5A0A, 0x6D1F6D, 0x367ECF,
0x27CB09, 0xB74F46, 0x3F669E, 0x5FEA2D, 0x7527BA, 0xC7EBE5,
0xF17B3D, 0x0739F7, 0x8A5292, 0xEA6BFB, 0x5FB11F, 0x8D5D08,
0x560330, 0x46FC7B, 0x6BABF0, 0xCFBC20, 0x9AF436, 0x1DA9E3,
0x91615E, 0xE61B08, 0x659985, 0x5F14A0, 0x68408D, 0xFFD880,
0x4D7327, 0x310606, 0x1556CA, 0x73A8C9, 0x60E27B, 0xC08C6B,

};

static const double PIo2[] = {
  1.57079625129699707031e+00, /* 0x3FF921FB, 0x40000000 */
  7.54978941586159635335e-08, /* 0x3E74442D, 0x00000000 */
  5.39030252995776476554e-15, /* 0x3CF84698, 0x80000000 */
  3.28200341580791294123e-22, /* 0x3B78CC51, 0x60000000 */
  1.27065575308067607349e-29, /* 0x39F01B83, 0x80000000 */
  1.22933308981111328932e-36, /* 0x387A2520, 0x40000000 */
  2.73370053816464559624e-44, /* 0x36E38222, 0x80000000 */
  2.16741683877804819444e-51, /* 0x3569F31D, 0x00000000 */
};

static const double
zero   = 0.0,
one    = 1.0,
two24   =  1.67772160000000000000e+07, /* 0x41700000, 0x00000000 */
twon24  =  5.96046447753906250000e-08; /* 0x3E700000, 0x00000000 */

static inline int
kernel_rem_pio2(double *x, double *y, int e0, int nx, int prec)
{
        int32_t jz,jx,jv,jp,jk,carry,n,iq[20],i,j,k,m,q0,ih;
        double z,fw,f[20],fq[20],q[20];

    /* initialize jk*/
        jk = init_jk[prec];
        jp = jk;

    /* determine jx,jv,q0, note that 3>q0 */
        jx =  nx-1;
        jv = (e0-3)/24; if(jv<0) jv=0;
        q0 =  e0-24*(jv+1);

    /* set up f[0] to f[jx+jk] where f[jx+jk] = ipio2[jv+jk] */
        j = jv-jx; m = jx+jk;
        for(i=0;i<=m;i++,j++) f[i] = (j<0)? zero : (double) ipio2[j];

    /* compute q[0],q[1],...q[jk] */
        for (i=0;i<=jk;i++) {
            for(j=0,fw=0.0;j<=jx;j++) fw += x[j]*f[jx+i-j];
            q[i] = fw;
        }

        jz = jk;
recompute:
    /* distill q[] into iq[] reversingly */
        for(i=0,j=jz,z=q[jz];j>0;i++,j--) {
            fw    =  (double)((int32_t)(twon24* z));
            iq[i] =  (int32_t)(z-two24*fw);
            z     =  q[j-1]+fw;
        }

    /* compute n */
        z  = scalbn(z,q0);              /* actual value of z */
        z -= 8.0*floor(z*0.125);                /* trim off integer >= 8 */
        n  = (int32_t) z;
        z -= (double)n;
        ih = 0;
        if(q0>0) {      /* need iq[jz-1] to determine n */
            i  = (iq[jz-1]>>(24-q0)); n += i;
            iq[jz-1] -= i<<(24-q0);
            ih = iq[jz-1]>>(23-q0);
        }
        else if(q0==0) ih = iq[jz-1]>>23;
        else if(z>=0.5) ih=2;

        if(ih>0) {      /* q > 0.5 */
            n += 1; carry = 0;
            for(i=0;i<jz ;i++) {        /* compute 1-q */
                j = iq[i];
                if(carry==0) {
                    if(j!=0) {
                        carry = 1; iq[i] = 0x1000000- j;
                    }
                } else  iq[i] = 0xffffff - j;
            }
            if(q0>0) {          /* rare case: chance is 1 in 12 */
                switch(q0) {
                case 1:
                   iq[jz-1] &= 0x7fffff; break;
                case 2:
                   iq[jz-1] &= 0x3fffff; break;
                }
            }
            if(ih==2) {
                z = one - z;
                if(carry!=0) z -= scalbn(one,q0);
            }
        }

    /* check if recomputation is needed */
        if(z==zero) {
            j = 0;
            for (i=jz-1;i>=jk;i--) j |= iq[i];
            if(j==0) { /* need recomputation */
                for(k=1;iq[jk-k]==0;k++);   /* k = no. of terms needed */

                for(i=jz+1;i<=jz+k;i++) {   /* add q[jz+1] to q[jz+k] */
                    f[jx+i] = (double) ipio2[jv+i];
                    for(j=0,fw=0.0;j<=jx;j++) fw += x[j]*f[jx+i-j];
                    q[i] = fw;
                }
                jz += k;
                goto recompute;
            }
        }

    /* chop off zero terms */
        if(z==0.0) {
            jz -= 1; q0 -= 24;
            while(iq[jz]==0) { jz--; q0-=24;}
        } else { /* break z into 24-bit if necessary */
            z = scalbn(z,-q0);
            if(z>=two24) {
                fw = (double)((int32_t)(twon24*z));
                iq[jz] = (int32_t)(z-two24*fw);
                jz += 1; q0 += 24;
                iq[jz] = (int32_t) fw;
            } else iq[jz] = (int32_t) z ;
        }

    /* convert integer "bit" chunk to floating-point value */
        fw = scalbn(one,q0);
        for(i=jz;i>=0;i--) {
            q[i] = fw*(double)iq[i]; fw*=twon24;
        }

    /* compute PIo2[0,...,jp]*q[jz,...,0] */
        for(i=jz;i>=0;i--) {
            for(fw=0.0,k=0;k<=jp&&k<=jz-i;k++) fw += PIo2[k]*q[i+k];
            fq[jz-i] = fw;
        }

    /* compress fq[] into y[] */
        switch(prec) {
            case 0:
                fw = 0.0;
                for (i=jz;i>=0;i--) fw += fq[i];
                y[0] = (ih==0)? fw: -fw;
                break;
            case 1:
            case 2:
                fw = 0.0;
                for (i=jz;i>=0;i--) fw += fq[i];
                STRICT_ASSIGN(double,fw,fw);
                y[0] = (ih==0)? fw: -fw;
                fw = fq[0]-fw;
                for (i=1;i<=jz;i++) fw += fq[i];
                y[1] = (ih==0)? fw: -fw;
                break;
            case 3:     /* painful */
                for (i=jz;i>0;i--) {
                    fw      = fq[i-1]+fq[i];
                    fq[i]  += fq[i-1]-fw;
                    fq[i-1] = fw;
                }
                for (i=jz;i>1;i--) {
                    fw      = fq[i-1]+fq[i];
                    fq[i]  += fq[i-1]-fw;
                    fq[i-1] = fw;
                }
                for (fw=0.0,i=jz;i>=2;i--) fw += fq[i];
                if(ih==0) {
                    y[0] =  fq[0]; y[1] =  fq[1]; y[2] =  fw;
                } else {
                    y[0] = -fq[0]; y[1] = -fq[1]; y[2] = -fw;
                }
        }
        return n&7;
}
}
using k_rem_pio2::kernel_rem_pio2;

// ---- e_rem_pio2.c --------------------------------------------------------------
/* @(#)e_rem_pio2.c 1.4 95/01/18 */
/*
 * ====================================================
 * Copyright (C) 1993 by Sun Microsystems, Inc. All rights reserved.
 *
 * Developed at SunSoft, a Sun Microsystems, Inc. business.
 * Permission to use, copy, modify, and distribute this
 * software is freely granted, provided that this notice
 * is preserved.
 * ====================================================
 *
 * Optimized by Bruce D. Evans.
 */
namespace e_rem_pio2 {
static const double
zero =  0.00000000000000000000e+00, /* 0x00000000, 0x00000000 */
two24 =  1.67772160000000000000e+07, /* 0x41700000, 0x00000000 */
invpio2 =  6.36619772367581382433e-01, /* 0x3FE45F30, 0x6DC9C883 */
pio2_1  =  1.57079632673412561417e+00, /* 0x3FF921FB, 0x54400000 */
pio2_1t =  6.07710050650619224932e-11, /* 0x3DD0B461, 0x1A626331 */
pio2_2  =  6.07710050630396597660e-11, /* 0x3DD0B461, 0x1A600000 */
pio2_2t =  2.02226624879595063154e-21, /* 0x3BA3198A, 0x2E037073 */
pio2_3  =  2.02226624871116645580e-21, /* 0x3BA3198A, 0x2E000000 */
pio2_3t =  8.47842766036889956997e-32; /* 0x397B839A, 0x252049C1 */

static inline int
ieee754_rem_pio2(double x, double *y)
{
        double z,w,t,r,fn;
        double tx[3],ty[2];
        int32_t e0,i,j,nx,n,ix,hx;
        u_int32_t low;

        GET_HIGH_WORD(hx,x);            /* high word of x */
        ix = hx&0x7fffffff;
        if (ix <= 0x400f6a7a) {         /* |x| ~<= 5pi/4 */
            if ((ix & 0xfffff) == 0x921fb)  /* |x| ~= pi/2 or 2pi/2 */
                goto medium;            /* cancellation -- use medium case */
            if (ix <= 0x4002d97c) {     /* |x| ~<= 3pi/4 */
                if (hx > 0) {
                    z = x - pio2_1;     /* one round good to 85 bits */
                    y[0] = z - pio2_1t;
                    y[1] = (z-y[0])-pio2_1t;
                    return 1;
                } else {
                    z = x + pio2_1;
                    y[0] = z + pio2_1t;
                    y[1] = (z-y[0])+pio2_1t;
                    return -1;
                }
            } else {
                if (hx > 0) {
                    z = x - 2*pio2_1;
                    y[0] = z - 2*pio2_1t;
                    y[1] = (z-y[0])-2*pio2_1t;
                    return 2;
                } else {
                    z = x + 2*pio2_1;
                    y[0] = z + 2*pio2_1t;
                    y[1] = (z-y[0])+2*pio2_1t;
                    return -2;
                }
            }
        }
        if (ix <= 0x401c463b) {         /* |x| ~<= 9pi/4 */
            if (ix <= 0x4015fdbc) {     /* |x| ~<= 7pi/4 */
                if (ix == 0x4012d97c)   /* |x| ~= 3pi/2 */
                    goto medium;
                if (hx > 0) {
                    z = x - 3*pio2_1;
                    y[0] = z - 3*pio2_1t;
                    y[1] = (z-y[0])-3*pio2_1t;
                    return 3;
                } else {
                    z = x + 3*pio2_1;
                    y[0] = z + 3*pio2_1t;
                    y[1] = (z-y[0])+3*pio2_1t;
                    return -3;
                }
            } else {
                if (ix == 0x401921fb)   /* |x| ~= 4pi/2 */
                    goto medium;
                if (hx > 0) {
                    z = x - 4*pio2_1;
                    y[0] = z - 4*pio2_1t;
                    y[1] = (z-y[0])-4*pio2_1t;
                    return 4;
                } else {
                    z = x + 4*pio2_1;
                    y[0] = z + 4*pio2_1t;
                    y[1] = (z-y[0])+4*pio2_1t;
                    return -4;
                }
            }
        }
        if(ix<0x413921fb) {     /* |x| ~< 2^20*(pi/2), medium size */
medium:
            /* Use a specialized rint() to get fn.  Assume round-to-nearest. */
            STRICT_ASSIGN(double,fn,x*invpio2+6755399441055744.0);
            fn = fn-6755399441055744.0;
            n  = (int32_t)fn;
            r  = x-fn*pio2_1;
            w  = fn*pio2_1t;    /* 1st round good to 85 bit */
            {
                u_int32_t high;
                j  = ix>>20;
                y[0] = r-w;
                GET_HIGH_WORD(high,y[0]);
                i = j-((high>>20)&0x7ff);
                if(i>16) {  /* 2nd iteration needed, good to 118 */
                    t  = r;
                    w  = fn*pio2_2;
                    r  = t-w;
                    w  = fn*pio2_2t-((t-r)-w);
                    y[0] = r-w;
                    GET_HIGH_WORD(high,y[0]);
                    i = j-((high>>20)&0x7ff);
                    if(i>49)  { /* 3rd iteration need, 151 bits acc */
                        t  = r; /* will cover all possible cases */
                        w  = fn*pio2_3;
                        r  = t-w;
                        w  = fn*pio2_3t-((t-r)-w);
                        y[0] = r-w;
                    }
                }
            }
            y[1] = (r-y[0])-w;
            return n;
        }
    /*
     * all other (large) arguments
     */
        if(ix>=0x7ff00000) {            /* x is inf or NaN */
            y[0]=y[1]=x-x; return 0;
        }
    /* set z = scalbn(|x|,ilogb(x)-23) */
        GET_LOW_WORD(low,x);
        e0      = (ix>>20)-1046;        /* e0 = ilogb(z)-23; */
        INSERT_WORDS(z, ix - ((int32_t)((u_int32_t)e0<<20)), low);
        for(i=0;i<2;i++) {
                tx[i] = (double)((int32_t)(z));
                z     = (z-tx[i])*two24;
        }
        tx[2] = z;
        nx = 3;
        while(tx[nx-1]==zero) nx--;     /* skip zero term */
        n  =  kernel_rem_pio2(tx,ty,e0,nx,1);
        if(hx<0) {y[0] = -ty[0]; y[1] = -ty[1]; return -n;}
        y[0] = ty[0]; y[1] = ty[1]; return n;
}
}
using e_rem_pio2::ieee754_rem_pio2;

// ---- k_sin.c -------------------------------------------------------------------
/* @(#)k_sin.c 1.3 95/01/18 */
/*
 * ====================================================
 * Copyright (C) 1993 by Sun Microsystems, Inc. All rights reserved.
 *
 * Developed at SunSoft, a Sun Microsystems, Inc. business.
 * Permission to use, copy, modify, and distribute this
 * software is freely granted, provided that this notice
 * is preserved.
 * ====================================================
 */
namespace k_sin {
static const double
half =  5.00000000000000000000e-01, /* 0x3FE00000, 0x00000000 */
S1  = -1.66666666666666324348e-01, /* 0xBFC55555, 0x55555549 */
S2  =  8.33333333332248946124e-03, /* 0x3F811111, 0x1110F8A6 */
S3  = -1.98412698298579493134e-04, /* 0xBF2A01A0, 0x19C161D5 */
S4  =  2.75573137070700676789e-06, /* 0x3EC71DE3, 0x57B1FE7D */
S5  = -2.50507602534068634195e-08, /* 0xBE5AE5E6, 0x8A2B9CEB */
S6  =  1.58969099521155010221e-10; /* 0x3DE5D93A, 0x5ACFD57C */

static inline double
kernel_sin(double x, double y, int iy)
{
        double z,r,v,w;

        z       =  x*x;
        w       =  z*z;
        r       =  S2+z*(S3+z*S4) + z*w*(S5+z*S6);
        v       =  z*x;
        if(iy==0) return x+v*(S1+z*r);
        else      return x-((z*(half*y-v*r)-y)-v*S1);
}
}
using k_sin::kernel_sin;

// ---- k_cos.c -------------------------------------------------------------------
/* @(#)k_cos.c 1.3 95/01/18 */
/*
 * ====================================================
 * Copyright (C) 1993 by Sun Microsystems, Inc. All rights reserved.
 *
 * Developed at SunSoft, a Sun Microsystems, Inc. business.
 * Permission to use, copy, modify, and distribute this
 * software is freely granted, provided that this notice
 * is preserved.
 * ====================================================
 */
namespace k_cos {
static const double
one =  1.00000000000000000000e+00, /* 0x3FF00000, 0x00000000 */
C1  =  4.16666666666666019037e-02, /* 0x3FA55555, 0x5555554C */
C2  = -1.38888888888741095749e-03, /* 0xBF56C16C, 0x16C15177 */
C3  =  2.48015872894767294178e-05, /* 0x3EFA01A0, 0x19CB1590 */
C4  = -2.75573143513906633035e-07, /* 0xBE927E4F, 0x809C52AD */
C5  =  2.08757232129817482790e-09, /* 0x3E21EE9E, 0xBDB4B1C4 */
C6  = -1.13596475577881948265e-11; /* 0xBDA8FAE9, 0xBE8838D4 */

static inline double
kernel_cos(double x, double y)
{
        double hz,z,r,w;

        z  = x*x;
        w  = z*z;
        r  = z*(C1+z*(C2+z*C3)) + w*w*(C4+z*(C5+z*C6));
        hz = 0.5*z;
        w  = one-hz;
        return w + (((one-w)-hz) + (z*r-x*y));
}
}
using k_cos::kernel_cos;

// ---- k_tan.c -------------------------------------------------------------------
/* @(#)k_tan.c 1.5 04/04/22 SMI */

/*
 * ====================================================
 * Copyright 2004 Sun Microsystems, Inc.  All Rights Reserved.
 *
 * Permission to use, copy, modify, and distribute this
 * software is freely granted, provided that this notice
 * is preserved.
 * ====================================================
 */

/* INDENT OFF */
namespace k_tan {
static const double xxx[] = {
                 3.33333333333334091986e-01,    /* 3FD55555, 55555563 */
                 1.33333333333201242699e-01,    /* 3FC11111, 1110FE7A */
                 5.39682539762260521377e-02,    /* 3FABA1BA, 1BB341FE */
                 2.18694882948595424599e-02,    /* 3F9664F4, 8406D637 */
                 8.86323982359930005737e-03,    /* 3F8226E3, E96E8493 */
                 3.59207910759131235356e-03,    /* 3F6D6D22, C9560328 */
                 1.45620945432529025516e-03,    /* 3F57DBC8, FEE08315 */
                 5.88041240820264096874e-04,    /* 3F4344D8, F2F26501 */
                 2.46463134818469906812e-04,    /* 3F3026F7, 1A8D1068 */
                 7.81794442939557092300e-05,    /* 3F147E88, A03792A6 */
                 7.14072491382608190305e-05,    /* 3F12B80F, 32F0A7E9 */
                -1.85586374855275456654e-05,    /* BEF375CB, DB605373 */
                 2.59073051863633712884e-05,    /* 3EFB2A70, 74BF7AD4 */
/* one */        1.00000000000000000000e+00,    /* 3FF00000, 00000000 */
/* pio4 */       7.85398163397448278999e-01,    /* 3FE921FB, 54442D18 */
/* pio4lo */     3.06161699786838301793e-17     /* 3C81A626, 33145C07 */
};
#define one     xxx[13]
#define pio4    xxx[14]
#define pio4lo  xxx[15]
#define T       xxx
/* INDENT ON */

static inline double
kernel_tan(double x, double y, int iy) {
        double z, r, v, w, s;
        int32_t ix, hx;

        GET_HIGH_WORD(hx,x);
        ix = hx & 0x7fffffff;                   /* high word of |x| */
        if (ix >= 0x3FE59428) { /* |x| >= 0.6744 */
                if (hx < 0) {
                        x = -x;
                        y = -y;
                }
                z = pio4 - x;
                w = pio4lo - y;
                x = z + w;
                y = 0.0;
        }
        z = x * x;
        w = z * z;

        r = T[1] + w * (T[3] + w * (T[5] + w * (T[7] + w * (T[9] +
                w * T[11]))));
        v = z * (T[2] + w * (T[4] + w * (T[6] + w * (T[8] + w * (T[10] +
                w * T[12])))));
        s = z * x;
        r = y + z * (s * (r + v) + y);
        r += T[0] * s;
        w = x + r;
        if (ix >= 0x3FE59428) {
                v = (double) iy;
                return (double) (1 - ((hx >> 30) & 2)) *
                        (v - 2.0 * (x - (w * w / (w + v) - r)));
        }
        if (iy == 1)
                return w;
        else {
                /*
                 * if allow error up to 2 ulp, simply return
                 * -1.0 / (x+r) here
                 */
                /* compute -1.0 / (x+r) accurately */
                double a, t;
                z = w;
                SET_LOW_WORD(z,0);
                v = r - (z - x);        /* z+v = r+x */
                t = a = -1.0 / w;       /* a = -1.0/w */
                SET_LOW_WORD(t,0);
                s = 1.0 + t * z;
                return t + a * (s + t * v);
        }
}
#undef one
#undef pio4
#undef pio4lo
#undef T
}
using k_tan::kernel_tan;

// ---- s_sin.c -------------------------------------------------------------------
/* @(#)s_sin.c 5.1 93/09/24 */
/*
 * ====================================================
 * Copyright (C) 1993 by Sun Microsystems, Inc. All rights reserved.
 *
 * Developed at SunPro, a Sun Microsystems, Inc. business.
 * Permission to use, copy, modify, and distribute this
 * software is freely granted, provided that this notice
 * is preserved.
 * ====================================================
 */
namespace s_sin {
//#define INLINE_REM_PIO2
//#include "e_rem_pio2.c"

static inline double
sin(double x)
{
        double y[2],z=0.0;
        int32_t n, ix;

    /* High word of x. */
        GET_HIGH_WORD(ix,x);

    /* |x| ~< pi/4 */
        ix &= 0x7fffffff;
        if(ix <= 0x3fe921fb) {
            if(ix<0x3e500000)                   /* |x| < 2**-26 */
               {if((int)x==0) return x;}        /* generate inexact */
            return kernel_sin(x,z,0);
        }

    /* sin(Inf or NaN) is NaN */
        else if (ix>=0x7ff00000) return x-x;

    /* argument reduction needed */
        else {
            n = ieee754_rem_pio2(x,y);
            switch(n&3) {
                case 0: return  kernel_sin(y[0],y[1],1);
                case 1: return  kernel_cos(y[0],y[1]);
                case 2: return -kernel_sin(y[0],y[1],1);
                default:
                        return -kernel_cos(y[0],y[1]);
            }
        }
}
}
using s_sin::sin;

// ---- s_cos.c -------------------------------------------------------------------
/* @(#)s_cos.c 5.1 93/09/24 */
/*
 * ====================================================
 * Copyright (C) 1993 by Sun Microsystems, Inc. All rights reserved.
 *
 * Developed at SunPro, a Sun Microsystems, Inc. business.
 * Permission to use, copy, modify, and distribute this
 * software is freely granted, provided that this notice
 * is preserved.
 * ====================================================
 */
namespace s_cos {
//#define INLINE_REM_PIO2
//#include "e_rem_pio2.c"

static inline double
cos(double x)
{
        double y[2],z=0.0;
        int32_t n, ix;

    /* High word of x. */
        GET_HIGH_WORD(ix,x);

    /* |x| ~< pi/4 */
        ix &= 0x7fffffff;
        if(ix <= 0x3fe921fb) {
            if(ix<0x3e46a09e)                   /* if x < 2**-27 * sqrt(2) */
                if(((int)x)==0) return 1.0;     /* generate inexact */
            return kernel_cos(x,z);
        }

    /* cos(Inf or NaN) is NaN */
        else if (ix>=0x7ff00000) return x-x;

    /* argument reduction needed */
        else {
            n = ieee754_rem_pio2(x,y);
            switch(n&3) {
                case 0: return  kernel_cos(y[0],y[1]);
                case 1: return -kernel_sin(y[0],y[1],1);
                case 2: return -kernel_cos(y[0],y[1]);
                default:
                        return  kernel_sin(y[0],y[1],1);
            }
        }
}
}
using s_cos::cos;

// ---- s_tan.c -------------------------------------------------------------------
/* @(#)s_tan.c 5.1 93/09/24 */
/*
 * ====================================================
 * Copyright (C) 1993 by Sun Microsystems, Inc. All rights reserved.
 *
 * Developed at SunPro, a Sun Microsystems, Inc. business.
 * Permission to use, copy, modify, and distribute this
 * software is freely granted, provided that this notice
 * is preserved.
 * ====================================================
 */
namespace s_tan {
//#define INLINE_REM_PIO2
//#include "e_rem_pio2.c"

static inline double
tan(double x)
{
        double y[2],z=0.0;
        int32_t n, ix;

    /* High word of x. */
        GET_HIGH_WORD(ix,x);

    /* |x| ~< pi/4 */
        ix &= 0x7fffffff;
        if(ix <= 0x3fe921fb) {
            if(ix<0x3e400000)                   /* x < 2**-27 */
                if((int)x==0) return x;         /* generate inexact */
            return kernel_tan(x,z,1);
        }

    /* tan(Inf or NaN) is NaN */
        else if (ix>=0x7ff00000) return x-x;            /* NaN */

    /* argument reduction needed */
        else {
            n = ieee754_rem_pio2(x,y);
            return kernel_tan(y[0],y[1],1-((n&1)<<1)); /*   1 -- n even
                                                        -1 -- n odd */
        }
}
}
using s_tan::tan;

// ---- s_atan.c ------------------------------------------------------------------
/* @(#)s_atan.c 5.1 93/09/24 */
/*
 * ====================================================
 * Copyright (C) 1993 by Sun Microsystems, Inc. All rights reserved.
 *
 * Developed at SunPro, a Sun Microsystems, Inc. business.
 * Permission to use, copy, modify, and distribute this
 * software is freely granted, provided that this notice
 * is preserved.
 * ====================================================
 */
namespace s_atan {
static const double atanhi[] = {
  4.63647609000806093515e-01, /* atan(0.5)hi 0x3FDDAC67, 0x0561BB4F */
  7.85398163397448278999e-01, /* atan(1.0)hi 0x3FE921FB, 0x54442D18 */
  9.82793723247329054082e-01, /* atan(1.5)hi 0x3FEF730B, 0xD281F69B */
  1.57079632679489655800e+00, /* atan(inf)hi 0x3FF921FB, 0x54442D18 */
};

static const double atanlo[] = {
  2.26987774529616870924e-17, /* atan(0.5)lo 0x3C7A2B7F, 0x222F65E2 */
  3.06161699786838301793e-17, /* atan(1.0)lo 0x3C81A626, 0x33145C07 */
  1.39033110312309984516e-17, /* atan(1.5)lo 0x3C700788, 0x7AF0CBBD */
  6.12323399573676603587e-17, /* atan(inf)lo 0x3C91A626, 0x33145C07 */
};

static const double aT[] = {
  3.33333333333329318027e-01, /* 0x3FD55555, 0x5555550D */
 -1.99999999998764832476e-01, /* 0xBFC99999, 0x9998EBC4 */
  1.42857142725034663711e-01, /* 0x3FC24924, 0x920083FF */
 -1.11111104054623557880e-01, /* 0xBFBC71C6, 0xFE231671 */
  9.09088713343650656196e-02, /* 0x3FB745CD, 0xC54C206E */
 -7.69187620504482999495e-02, /* 0xBFB3B0F2, 0xAF749A6D */
  6.66107313738753120669e-02, /* 0x3FB10D66, 0xA0D03D51 */
 -5.83357013379057348645e-02, /* 0xBFADDE2D, 0x52DEFD9A */
  4.97687799461593236017e-02, /* 0x3FA97B4B, 0x24760DEB */
 -3.65315727442169155270e-02, /* 0xBFA2B444, 0x2C6A6C2F */
  1.62858201153657823623e-02, /* 0x3F90AD3A, 0xE322DA11 */
};

        static const double
one   = 1.0,
huge   = 1.0e300;

static inline double
atan(double x)
{
        double w,s1,s2,z;
        int32_t ix,hx,id;

        GET_HIGH_WORD(hx,x);
        ix = hx&0x7fffffff;
        if(ix>=0x44100000) {    /* if |x| >= 2^66 */
            u_int32_t low;
            GET_LOW_WORD(low,x);
            if(ix>0x7ff00000||
                (ix==0x7ff00000&&(low!=0)))
                return x+x;             /* NaN */
            if(hx>0) return  atanhi[3]+*(volatile double *)&atanlo[3];
            else     return -atanhi[3]-*(volatile double *)&atanlo[3];
        } if (ix < 0x3fdc0000) {        /* |x| < 0.4375 */
            if (ix < 0x3e400000) {      /* |x| < 2^-27 */
                if(huge+x>one) return x;        /* raise inexact */
            }
            id = -1;
        } else {
        x = fabs(x);
        if (ix < 0x3ff30000) {          /* |x| < 1.1875 */
            if (ix < 0x3fe60000) {      /* 7/16 <=|x|<11/16 */
                id = 0; x = (2.0*x-one)/(2.0+x);
            } else {                    /* 11/16<=|x|< 19/16 */
                id = 1; x  = (x-one)/(x+one);
            }
        } else {
            if (ix < 0x40038000) {      /* |x| < 2.4375 */
                id = 2; x  = (x-1.5)/(one+1.5*x);
            } else {                    /* 2.4375 <= |x| < 2^66 */
                id = 3; x  = -1.0/x;
            }
        }}
    /* end of argument reduction */
        z = x*x;
        w = z*z;
    /* break sum from i=0 to 10 aT[i]z**(i+1) into odd and even poly */
        s1 = z*(aT[0]+w*(aT[2]+w*(aT[4]+w*(aT[6]+w*(aT[8]+w*aT[10])))));
        s2 = w*(aT[1]+w*(aT[3]+w*(aT[5]+w*(aT[7]+w*aT[9]))));
        if (id<0) return x - x*(s1+s2);
        else {
            z = atanhi[id] - ((x*(s1+s2) - atanlo[id]) - x);
            return (hx<0)? -z:z;
        }
}
}
using s_atan::atan;

// ---- e_atan2.c -----------------------------------------------------------------
/* @(#)e_atan2.c 1.3 95/01/18 */
/*
 * ====================================================
 * Copyright (C) 1993 by Sun Microsystems, Inc. All rights reserved.
 *
 * Developed at SunSoft, a Sun Microsystems, Inc. business.
 * Permission to use, copy, modify, and distribute this
 * software is freely granted, provided that this notice
 * is preserved.
 * ====================================================
 *
 */
namespace e_atan2 {
static volatile double
tiny  = 1.0e-300;
static const double
zero  = 0.0,
pi_o_4  = 7.8539816339744827900E-01, /* 0x3FE921FB, 0x54442D18 */
pi_o_2  = 1.5707963267948965580E+00, /* 0x3FF921FB, 0x54442D18 */
pi      = 3.1415926535897931160E+00; /* 0x400921FB, 0x54442D18 */
static volatile double
pi_lo   = 1.2246467991473531772E-16; /* 0x3CA1A626, 0x33145C07 */

static inline double
ieee754_atan2(double y, double x)
{
        double z;
        int32_t k,m,hx,hy,ix,iy;
        u_int32_t lx,ly;

        EXTRACT_WORDS(hx,lx,x);
        ix = hx&0x7fffffff;
        EXTRACT_WORDS(hy,ly,y);
        iy = hy&0x7fffffff;
        if(((ix|((lx|-lx)>>31))>0x7ff00000)||
           ((iy|((ly|-ly)>>31))>0x7ff00000))    /* x or y is NaN */
           return x+y;
        if(hx==0x3ff00000&&lx==0) return atan(y);   /* x=1.0 */
        m = ((hy>>31)&1)|((hx>>30)&2);  /* 2*sign(x)+sign(y) */

    /* when y = 0 */
        if((iy|ly)==0) {
            switch(m) {
                case 0:
                case 1: return y;       /* atan(+-0,+anything)=+-0 */
                case 2: return  pi+tiny;/* atan(+0,-anything) = pi */
                case 3: return -pi-tiny;/* atan(-0,-anything) =-pi */
            }
        }
    /* when x = 0 */
        if((ix|lx)==0) return (hy<0)?  -pi_o_2-tiny: pi_o_2+tiny;

    /* when x is INF */
        if(ix==0x7ff00000) {
            if(iy==0x7ff00000) {
                switch(m) {
                    case 0: return  pi_o_4+tiny;/* atan(+INF,+INF) */
                    case 1: return -pi_o_4-tiny;/* atan(-INF,+INF) */
                    case 2: return  3.0*pi_o_4+tiny;/*atan(+INF,-INF)*/
                    case 3: return -3.0*pi_o_4-tiny;/*atan(-INF,-INF)*/
                }
            } else {
                switch(m) {
                    case 0: return  zero  ;     /* atan(+...,+INF) */
                    case 1: return -zero  ;     /* atan(-...,+INF) */
                    case 2: return  pi+tiny  ;  /* atan(+...,-INF) */
                    case 3: return -pi-tiny  ;  /* atan(-...,-INF) */
                }
            }
        }
    /* when y is INF */
        if(iy==0x7ff00000) return (hy<0)? -pi_o_2-tiny: pi_o_2+tiny;

    /* compute y/x */
        k = (iy-ix)>>20;
        if(k > 60) {                    /* |y/x| >  2**60 */
            z=pi_o_2+0.5*pi_lo;
            m&=1;
        }
        else if(hx<0&&k<-60) z=0.0;     /* 0 > |y|/x > -2**-60 */
        else z=atan(fabs(y/x));         /* safe to do y/x */
        switch (m) {
            case 0: return       z  ;   /* atan(+,+) */
            case 1: return      -z  ;   /* atan(-,+) */
            case 2: return  pi-(z-pi_lo);/* atan(+,-) */
            default: /* case 3 */
                    return  (z-pi_lo)-pi;/* atan(-,-) */
        }
}
}
using e_atan2::ieee754_atan2;

// ---- e_acos.c ------------------------------------------------------------------
/* @(#)e_acos.c 1.3 95/01/18 */
/*
 * ====================================================
 * Copyright (C) 1993 by Sun Microsystems, Inc. All rights reserved.
 *
 * Developed at SunSoft, a Sun Microsystems, Inc. business.
 * Permission to use, copy, modify, and distribute this
 * software is freely granted, provided that this notice
 * is preserved.
 * ====================================================
 */
namespace e_acos {
static const double
one=  1.00000000000000000000e+00, /* 0x3FF00000, 0x00000000 */
pi =  3.14159265358979311600e+00, /* 0x400921FB, 0x54442D18 */
pio2_hi =  1.57079632679489655800e+00; /* 0x3FF921FB, 0x54442D18 */
static volatile double
pio2_lo =  6.12323399573676603587e-17; /* 0x3C91A626, 0x33145C07 */
static const double
pS0 =  1.66666666666666657415e-01, /* 0x3FC55555, 0x55555555 */
pS1 = -3.25565818622400915405e-01, /* 0xBFD4D612, 0x03EB6F7D */
pS2 =  2.01212532134862925881e-01, /* 0x3FC9C155, 0x0E884455 */
pS3 = -4.00555345006794114027e-02, /* 0xBFA48228, 0xB5688F3B */
pS4 =  7.91534994289814532176e-04, /* 0x3F49EFE0, 0x7501B288 */
pS5 =  3.47933107596021167570e-05, /* 0x3F023DE1, 0x0DFDF709 */
qS1 = -2.40339491173441421878e+00, /* 0xC0033A27, 0x1C8A2D4B */
qS2 =  2.02094576023350569471e+00, /* 0x40002AE5, 0x9C598AC8 */
qS3 = -6.88283971605453293030e-01, /* 0xBFE6066C, 0x1B8D0159 */
qS4 =  7.70381505559019352791e-02; /* 0x3FB3B8C5, 0xB12E9282 */

static inline double
ieee754_acos(double x)
{
        double z,p,q,r,w,s,c,df;
        int32_t hx,ix;
        GET_HIGH_WORD(hx,x);
        ix = hx&0x7fffffff;
        if(ix>=0x3ff00000) {    /* |x| >= 1 */
            u_int32_t lx;
            GET_LOW_WORD(lx,x);
            if(((ix-0x3ff00000)|lx)==0) {       /* |x|==1 */
                if(hx>0) return 0.0;            /* acos(1) = 0  */
                else return pi+2.0*pio2_lo;     /* acos(-1)= pi */
            }
            return (x-x)/(x-x);         /* acos(|x|>1) is NaN */
        }
        if(ix<0x3fe00000) {     /* |x| < 0.5 */
            if(ix<=0x3c600000) return pio2_hi+pio2_lo;/*if|x|<2**-57*/
            z = x*x;
            p = z*(pS0+z*(pS1+z*(pS2+z*(pS3+z*(pS4+z*pS5)))));
            q = one+z*(qS1+z*(qS2+z*(qS3+z*qS4)));
            r = p/q;
            return pio2_hi - (x - (pio2_lo-x*r));
        } else  if (hx<0) {             /* x < -0.5 */
            z = (one+x)*0.5;
            p = z*(pS0+z*(pS1+z*(pS2+z*(pS3+z*(pS4+z*pS5)))));
            q = one+z*(qS1+z*(qS2+z*(qS3+z*qS4)));
            s = sqrt(z);
            r = p/q;
            w = r*s-pio2_lo;
            return pi - 2.0*(s+w);
        } else {                        /* x > 0.5 */
            z = (one-x)*0.5;
            s = sqrt(z);
            df = s;
            SET_LOW_WORD(df,0);
            c  = (z-df*df)/(s+df);
            p = z*(pS0+z*(pS1+z*(pS2+z*(pS3+z*(pS4+z*pS5)))));
            q = one+z*(qS1+z*(qS2+z*(qS3+z*qS4)));
            r = p/q;
            w = r*s+c;
            return 2.0*(df+w);
        }
}
}
using e_acos::ieee754_acos;

// ---- e_exp.c -------------------------------------------------------------------
/* @(#)e_exp.c 1.6 04/04/22 */
/*
 * ====================================================
 * Copyright (C) 2004 by Sun Microsystems, Inc. All rights reserved.
 *
 * Permission to use, copy, modify, and distribute this
 * software is freely granted, provided that this notice
 * is preserved.
 * ====================================================
 */
namespace e_exp {
static const double
one     = 1.0,
halF[2] = {0.5,-0.5,},
huge    = 1.0e+300,
o_threshold=  7.09782712893383973096e+02,  /* 0x40862E42, 0xFEFA39EF */
u_threshold= -7.45133219101941108420e+02,  /* 0xc0874910, 0xD52D3051 */
ln2HI[2]   ={ 6.93147180369123816490e-01,  /* 0x3fe62e42, 0xfee00000 */
             -6.93147180369123816490e-01,},/* 0xbfe62e42, 0xfee00000 */
ln2LO[2]   ={ 1.90821492927058770002e-10,  /* 0x3dea39ef, 0x35793c76 */
             -1.90821492927058770002e-10,},/* 0xbdea39ef, 0x35793c76 */
invln2 =  1.44269504088896338700e+00, /* 0x3ff71547, 0x652b82fe */
P1   =  1.66666666666666019037e-01, /* 0x3FC55555, 0x5555553E */
P2   = -2.77777777770155933842e-03, /* 0xBF66C16C, 0x16BEBD93 */
P3   =  6.61375632143793436117e-05, /* 0x3F11566A, 0xAF25DE2C */
P4   = -1.65339022054652515390e-06, /* 0xBEBBBD41, 0xC5D26BF1 */
P5   =  4.13813679705723846039e-08; /* 0x3E663769, 0x72BEA4D0 */

static volatile double
twom1000= 9.33263618503218878990e-302;     /* 2**-1000=0x01700000,0*/

static inline double
ieee754_exp(double x)   /* default IEEE double exp */
{
        double y,hi=0.0,lo=0.0,c,t,twopk;
        int32_t k=0,xsb;
        u_int32_t hx;

        GET_HIGH_WORD(hx,x);
        xsb = (hx>>31)&1;               /* sign bit of x */
        hx &= 0x7fffffff;               /* high word of |x| */

    /* filter out non-finite argument */
        if(hx >= 0x40862E42) {                  /* if |x|>=709.78... */
            if(hx>=0x7ff00000) {
                u_int32_t lx;
                GET_LOW_WORD(lx,x);
                if(((hx&0xfffff)|lx)!=0)
                     return x+x;                /* NaN */
                else return (xsb==0)? x:0.0;    /* exp(+-inf)={inf,0} */
            }
            if(x > o_threshold) return huge*huge; /* overflow */
            if(x < u_threshold) return twom1000*twom1000; /* underflow */
        }

        /* this implementation gives 2.7182818284590455 for exp(1.0),
           which is well within the allowable error. however,
           2.718281828459045 is closer to the true value so we prefer that
           answer, given that 1.0 is such an important argument value. */
        if (x == 1.0)
            return 2.718281828459045235360;

    /* argument reduction */
        if(hx > 0x3fd62e42) {           /* if  |x| > 0.5 ln2 */
            if(hx < 0x3FF0A2B2) {       /* and |x| < 1.5 ln2 */
                hi = x-ln2HI[xsb]; lo=ln2LO[xsb]; k = 1-xsb-xsb;
            } else {
                k  = (int)(invln2*x+halF[xsb]);
                t  = k;
                hi = x - t*ln2HI[0];    /* t*ln2HI is exact here */
                lo = t*ln2LO[0];
            }
            STRICT_ASSIGN(double, x, hi - lo);
        }
        else if(hx < 0x3e300000)  {     /* when |x|<2**-28 */
            if(huge+x>one) return one+x;/* trigger inexact */
        }
        else k = 0;

    /* x is now in primary range */
        t  = x*x;
        if(k >= -1021)
            INSERT_WORDS(twopk,0x3ff00000+((u_int32_t)k<<20), 0);
        else
            INSERT_WORDS(twopk,0x3ff00000+((u_int32_t)(k+1000)<<20), 0);
        c  = x - t*(P1+t*(P2+t*(P3+t*(P4+t*P5))));
        if(k==0)        return one-((x*c)/(c-2.0)-x);
        else            y = one-((lo-(x*c)/(2.0-c))-hi);
        if(k >= -1021) {
            if (k==1024) return y*2.0*8.9884656743115795e+307;
            return y*twopk;
        } else {
            return y*twopk*twom1000;
        }
}
}
using e_exp::ieee754_exp;

// ---- e_log.c -------------------------------------------------------------------
/* @(#)e_log.c 1.3 95/01/18 */
/*
 * ====================================================
 * Copyright (C) 1993 by Sun Microsystems, Inc. All rights reserved.
 *
 * Developed at SunSoft, a Sun Microsystems, Inc. business.
 * Permission to use, copy, modify, and distribute this
 * software is freely granted, provided that this notice
 * is preserved.
 * ====================================================
 */
namespace e_log {
static const double
ln2_hi  =  6.93147180369123816490e-01,  /* 3fe62e42 fee00000 */
ln2_lo  =  1.90821492927058770002e-10,  /* 3dea39ef 35793c76 */
two54   =  1.80143985094819840000e+16,  /* 43500000 00000000 */
Lg1 = 6.666666666666735130e-01,  /* 3FE55555 55555593 */
Lg2 = 3.999999999940941908e-01,  /* 3FD99999 9997FA04 */
Lg3 = 2.857142874366239149e-01,  /* 3FD24924 94229359 */
Lg4 = 2.222219843214978396e-01,  /* 3FCC71C5 1D8E78AF */
Lg5 = 1.818357216161805012e-01,  /* 3FC74664 96CB03DE */
Lg6 = 1.531383769920937332e-01,  /* 3FC39A09 D078C69F */
Lg7 = 1.479819860511658591e-01;  /* 3FC2F112 DF3E5244 */

static const double zero   =  0.0;
static volatile double vzero = 0.0;

static inline double
ieee754_log(double x)
{
        double hfsq,f,s,z,R,w,t1,t2,dk;
        int32_t k,hx,i,j;
        u_int32_t lx;

        EXTRACT_WORDS(hx,lx,x);

        k=0;
        if (hx < 0x00100000) {                  /* x < 2**-1022  */
            if (((hx&0x7fffffff)|lx)==0)
                return -two54/vzero;            /* log(+-0)=-inf */
            if (hx<0) return (x-x)/zero;        /* log(-#) = NaN */
            k -= 54; x *= two54; /* subnormal number, scale up x */
            GET_HIGH_WORD(hx,x);
        }
        if (hx >= 0x7ff00000) return x+x;
        k += (hx>>20)-1023;
        hx &= 0x000fffff;
        i = (hx+0x95f64)&0x100000;
        SET_HIGH_WORD(x,hx|(i^0x3ff00000));     /* normalize x or x/2 */
        k += (i>>20);
        f = x-1.0;
        if((0x000fffff&(2+hx))<3) {     /* -2**-20 <= f < 2**-20 */
            if(f==zero) {
                if(k==0) {
                    return zero;
                } else {
                    dk=(double)k;
                    return dk*ln2_hi+dk*ln2_lo;
                }
            }
            R = f*f*(0.5-0.33333333333333333*f);
            if(k==0) return f-R; else {dk=(double)k;
                     return dk*ln2_hi-((R-dk*ln2_lo)-f);}
        }
        s = f/(2.0+f);
        dk = (double)k;
        z = s*s;
        i = hx-0x6147a;
        w = z*z;
        j = 0x6b851-hx;
        t1= w*(Lg2+w*(Lg4+w*Lg6));
        t2= z*(Lg1+w*(Lg3+w*(Lg5+w*Lg7)));
        i |= j;
        R = t2+t1;
        if(i>0) {
            hfsq=0.5*f*f;
            if(k==0) return f-(hfsq-s*(hfsq+R)); else
                     return dk*ln2_hi-((hfsq-(s*(hfsq+R)+dk*ln2_lo))-f);
        } else {
            if(k==0) return f-s*(f-R); else
                     return dk*ln2_hi-((s*(f-R)-dk*ln2_lo)-f);
        }
}
}
using e_log::ieee754_log;

// ---- e_pow.c -------------------------------------------------------------------
/* @(#)e_pow.c 1.5 04/04/22 SMI */
/*
 * ====================================================
 * Copyright (C) 2004 by Sun Microsystems, Inc. All rights reserved.
 *
 * Permission to use, copy, modify, and distribute this
 * software is freely granted, provided that this notice
 * is preserved.
 * ====================================================
 */
namespace e_pow {
static const double
bp[] = {1.0, 1.5,},
dp_h[] = { 0.0, 5.84962487220764160156e-01,}, /* 0x3FE2B803, 0x40000000 */
dp_l[] = { 0.0, 1.35003920212974897128e-08,}, /* 0x3E4CFDEB, 0x43CFD006 */
zero    =  0.0,
one     =  1.0,
two     =  2.0,
two53   =  9007199254740992.0,  /* 0x43400000, 0x00000000 */
huge    =  1.0e300,
tiny    =  1.0e-300,
        /* poly coefs for (3/2)*(log(x)-2s-2/3*s**3 */
L1  =  5.99999999999994648725e-01, /* 0x3FE33333, 0x33333303 */
L2  =  4.28571428578550184252e-01, /* 0x3FDB6DB6, 0xDB6FABFF */
L3  =  3.33333329818377432918e-01, /* 0x3FD55555, 0x518F264D */
L4  =  2.72728123808534006489e-01, /* 0x3FD17460, 0xA91D4101 */
L5  =  2.30660745775561754067e-01, /* 0x3FCD864A, 0x93C9DB65 */
L6  =  2.06975017800338417784e-01, /* 0x3FCA7E28, 0x4A454EEF */
P1   =  1.66666666666666019037e-01, /* 0x3FC55555, 0x5555553E */
P2   = -2.77777777770155933842e-03, /* 0xBF66C16C, 0x16BEBD93 */
P3   =  6.61375632143793436117e-05, /* 0x3F11566A, 0xAF25DE2C */
P4   = -1.65339022054652515390e-06, /* 0xBEBBBD41, 0xC5D26BF1 */
P5   =  4.13813679705723846039e-08, /* 0x3E663769, 0x72BEA4D0 */
lg2  =  6.93147180559945286227e-01, /* 0x3FE62E42, 0xFEFA39EF */
lg2_h  =  6.93147182464599609375e-01, /* 0x3FE62E43, 0x00000000 */
lg2_l  = -1.90465429995776804525e-09, /* 0xBE205C61, 0x0CA86C39 */
ovt =  8.0085662595372944372e-0017, /* -(1024-log2(ovfl+.5ulp)) */
cp    =  9.61796693925975554329e-01, /* 0x3FEEC709, 0xDC3A03FD =2/(3ln2) */
cp_h  =  9.61796700954437255859e-01, /* 0x3FEEC709, 0xE0000000 =(float)cp */
cp_l  = -7.02846165095275826516e-09, /* 0xBE3E2FE0, 0x145B01F5 =tail of cp_h*/
ivln2    =  1.44269504088896338700e+00, /* 0x3FF71547, 0x652B82FE =1/ln2 */
ivln2_h  =  1.44269502162933349609e+00, /* 0x3FF71547, 0x60000000 =24b 1/ln2*/
ivln2_l  =  1.92596299112661746887e-08; /* 0x3E54AE0B, 0xF85DDF44 =1/ln2 tail*/

static inline double
ieee754_pow(double x, double y)
{
        double z,ax,z_h,z_l,p_h,p_l;
        double y1,t1,t2,r,s,t,u,v,w;
        int32_t i,j,k,yisint,n;
        int32_t hx,hy,ix,iy;
        u_int32_t lx,ly;

        EXTRACT_WORDS(hx,lx,x);
        EXTRACT_WORDS(hy,ly,y);
        ix = hx&0x7fffffff;  iy = hy&0x7fffffff;

    /* y==zero: x**0 = 1 */
        if((iy|ly)==0) return one;

    /* x==1: 1**y = 1, even if y is NaN */
        if (hx==0x3ff00000 && lx == 0) return one;

    /* y!=zero: result is NaN if either arg is NaN */
        if(ix > 0x7ff00000 || ((ix==0x7ff00000)&&(lx!=0)) ||
           iy > 0x7ff00000 || ((iy==0x7ff00000)&&(ly!=0)))
                return (x+0.0)+(y+0.0);

        yisint  = 0;
        if(hx<0) {
            if(iy>=0x43400000) yisint = 2; /* even integer y */
            else if(iy>=0x3ff00000) {
                k = (iy>>20)-0x3ff;        /* exponent */
                if(k>20) {
                    j = ly>>(52-k);
                    if((j<<(52-k))==ly) yisint = 2-(j&1);
                } else if(ly==0) {
                    j = iy>>(20-k);
                    if((j<<(20-k))==iy) yisint = 2-(j&1);
                }
            }
        }

    /* special value of y */
        if(ly==0) {
            if (iy==0x7ff00000) {       /* y is +-inf */
                if(((ix-0x3ff00000)|lx)==0)
                    return  one;        /* (-1)**+-inf is NaN */
                else if (ix >= 0x3ff00000)/* (|x|>1)**+-inf = inf,0 */
                    return (hy>=0)? y: zero;
                else                    /* (|x|<1)**-,+inf = inf,0 */
                    return (hy<0)?-y: zero;
            }
            if(iy==0x3ff00000) {        /* y is  +-1 */
                if(hy<0) return one/x; else return x;
            }
            if(hy==0x40000000) return x*x;   /* y is  2 */
            if(hy==0x40080000) return x*x*x; /* y is  3 */
            if(hy==0x40100000) {             /* y is  4 */
                u = x*x;
                return u*u;
            }
            if(hy==0x3fe00000) {             /* y is  0.5 */
                if(hx>=0)       /* x >= +0 */
                    return sqrt(x);
            }
        }

        ax   = fabs(x);
    /* special value of x */
        if(lx==0) {
            if(ix==0x7ff00000||ix==0||ix==0x3ff00000){
                z = ax;                 /*x is +-0,+-inf,+-1*/
                if(hy<0) z = one/z;     /* z = (1/|x|) */
                if(hx<0) {
                    if(((ix-0x3ff00000)|yisint)==0) {
                        z = (z-z)/(z-z); /* (-1)**non-int is NaN */
                    } else if(yisint==1)
                        z = -z;         /* (x<0)**odd = -(|x|**odd) */
                }
                return z;
            }
        }

    /* CYGNUS LOCAL + fdlibm-5.3 fix: This used to be
        n = (hx>>31)+1;
       but ANSI C says a right shift of a signed negative quantity is
       implementation defined.  */
        n = ((u_int32_t)hx>>31)-1;

    /* (x<0)**(non-int) is NaN */
        if((n|yisint)==0) return (x-x)/(x-x);

        s = one; /* s (sign of result -ve**odd) = -1 else = 1 */
        if((n|(yisint-1))==0) s = -one;/* (-ve)**(odd int) */

    /* |y| is huge */
        if(iy>0x41e00000) { /* if |y| > 2**31 */
            if(iy>0x43f00000){  /* if |y| > 2**64, must o/uflow */
                if(ix<=0x3fefffff) return (hy<0)? huge*huge:tiny*tiny;
                if(ix>=0x3ff00000) return (hy>0)? huge*huge:tiny*tiny;
            }
        /* over/underflow if x is not close to one */
            if(ix<0x3fefffff) return (hy<0)? s*huge*huge:s*tiny*tiny;
            if(ix>0x3ff00000) return (hy>0)? s*huge*huge:s*tiny*tiny;
        /* now |1-x| is tiny <= 2**-20, suffice to compute
           log(x) by x-x^2/2+x^3/3-x^4/4 */
            t = ax-one;         /* t has 20 trailing zeros */
            w = (t*t)*(0.5-t*(0.3333333333333333333333-t*0.25));
            u = ivln2_h*t;      /* ivln2_h has 21 sig. bits */
            v = t*ivln2_l-w*ivln2;
            t1 = u+v;
            SET_LOW_WORD(t1,0);
            t2 = v-(t1-u);
        } else {
            double ss,s2,s_h,s_l,t_h,t_l;
            n = 0;
        /* take care subnormal number */
            if(ix<0x00100000)
                {ax *= two53; n -= 53; GET_HIGH_WORD(ix,ax); }
            n  += ((ix)>>20)-0x3ff;
            j  = ix&0x000fffff;
        /* determine interval */
            ix = j|0x3ff00000;          /* normalize ix */
            if(j<=0x3988E) k=0;         /* |x|<sqrt(3/2) */
            else if(j<0xBB67A) k=1;     /* |x|<sqrt(3)   */
            else {k=0;n+=1;ix -= 0x00100000;}
            SET_HIGH_WORD(ax,ix);

        /* compute ss = s_h+s_l = (x-1)/(x+1) or (x-1.5)/(x+1.5) */
            u = ax-bp[k];               /* bp[0]=1.0, bp[1]=1.5 */
            v = one/(ax+bp[k]);
            ss = u*v;
            s_h = ss;
            SET_LOW_WORD(s_h,0);
        /* t_h=ax+bp[k] High */
            t_h = zero;
            SET_HIGH_WORD(t_h,((ix>>1)|0x20000000)+0x00080000+(k<<18));
            t_l = ax - (t_h-bp[k]);
            s_l = v*((u-s_h*t_h)-s_h*t_l);
        /* compute log(ax) */
            s2 = ss*ss;
            r = s2*s2*(L1+s2*(L2+s2*(L3+s2*(L4+s2*(L5+s2*L6)))));
            r += s_l*(s_h+ss);
            s2  = s_h*s_h;
            t_h = 3.0+s2+r;
            SET_LOW_WORD(t_h,0);
            t_l = r-((t_h-3.0)-s2);
        /* u+v = ss*(1+...) */
            u = s_h*t_h;
            v = s_l*t_h+t_l*ss;
        /* 2/(3log2)*(ss+...) */
            p_h = u+v;
            SET_LOW_WORD(p_h,0);
            p_l = v-(p_h-u);
            z_h = cp_h*p_h;             /* cp_h+cp_l = 2/(3*log2) */
            z_l = cp_l*p_h+p_l*cp+dp_l[k];
        /* log2(ax) = (ss+..)*2/(3*log2) = n + dp_h + z_h + z_l */
            t = (double)n;
            t1 = (((z_h+z_l)+dp_h[k])+t);
            SET_LOW_WORD(t1,0);
            t2 = z_l-(((t1-t)-dp_h[k])-z_h);
        }

    /* split up y into y1+y2 and compute (y1+y2)*(t1+t2) */
        y1  = y;
        SET_LOW_WORD(y1,0);
        p_l = (y-y1)*t1+y*t2;
        p_h = y1*t1;
        z = p_l+p_h;
        EXTRACT_WORDS(j,i,z);
        if (j>=0x40900000) {                            /* z >= 1024 */
            if(((j-0x40900000)|i)!=0)                   /* if z > 1024 */
                return s*huge*huge;                     /* overflow */
            else {
                if(p_l+ovt>z-p_h) return s*huge*huge;   /* overflow */
            }
        } else if((j&0x7fffffff)>=0x4090cc00 ) {        /* z <= -1075 */
            if(((j-0xc090cc00)|i)!=0)           /* z < -1075 */
                return s*tiny*tiny;             /* underflow */
            else {
                if(p_l<=z-p_h) return s*tiny*tiny;      /* underflow */
            }
        }
    /*
     * compute 2**(p_h+p_l)
     */
        i = j&0x7fffffff;
        k = (i>>20)-0x3ff;
        n = 0;
        if(i>0x3fe00000) {              /* if |z| > 0.5, set n = [z+0.5] */
            n = j+(0x00100000>>(k+1));
            k = ((n&0x7fffffff)>>20)-0x3ff;     /* new k for n */
            t = zero;
            SET_HIGH_WORD(t,n&~(0x000fffff>>k));
            n = ((n&0x000fffff)|0x00100000)>>(20-k);
            if(j<0) n = -n;
            p_h -= t;
        }
        t = p_l+p_h;
        SET_LOW_WORD(t,0);
        u = t*lg2_h;
        v = (p_l-(t-p_h))*lg2+t*lg2_l;
        z = u+v;
        w = v-(z-u);
        t  = z*z;
        t1  = z - t*(P1+t*(P2+t*(P3+t*(P4+t*P5))));
        r  = (z*t1)/(t1-two)-(w+z*w);
        z  = one-(r-z);
        GET_HIGH_WORD(j,z);
        j += (int32_t)((u_int32_t)n<<20);
        if((j>>20)<=0) z = scalbn(z,n); /* subnormal output */
        else SET_HIGH_WORD(z,j);
        return s*z;
}
}
using e_pow::ieee754_pow;

#undef EXTRACT_WORDS
#undef GET_HIGH_WORD
#undef GET_LOW_WORD
#undef INSERT_WORDS
#undef SET_HIGH_WORD
#undef SET_LOW_WORD
#undef STRICT_ASSIGN

} // namespace samemath_impl
// =================================== END OF FDLIBM ===================================

#if defined(_MSC_VER) && !defined(__clang__)
#pragma warning(pop)
#pragma warning(disable: 4723 4756)    // "divide by 0" and "overflow in constant arithmetic": deliberate in the code above, and
                                       // Visual C++ reports them wherever that code is inlined, so they stay off
#elif defined(__GNUC__)
#pragma GCC diagnostic pop
#endif

// ---- the functions to use ------------------------------------------------------------
static inline double m_sin(double x)             { return samemath_impl::sin(x); }
static inline double m_cos(double x)             { return samemath_impl::cos(x); }
static inline double m_tan(double x)             { return samemath_impl::tan(x); }
static inline double m_acos(double x)            { return samemath_impl::ieee754_acos(x); }
static inline double m_atan2(double y, double x) { return samemath_impl::ieee754_atan2(y, x); }
static inline double m_exp(double x)             { return samemath_impl::ieee754_exp(x); }
static inline double m_log(double x)             { return samemath_impl::ieee754_log(x); }

// Sine and cosine of the same angle for the price of little more than one: the costly
// part, bringing the angle into -pi/4..pi/4, is done once. Gives exactly m_sin(x) and
// m_cos(x).
static inline void m_sincos(double x, double *s, double *c) {
    uint64_t bits; memcpy(&bits, &x, 8);
    uint32_t ix = (uint32_t)(bits >> 32) & 0x7fffffff;
    if (ix <= 0x3fe921fb || ix >= 0x7ff00000) { *s = m_sin(x); *c = m_cos(x); return; }   // small angle, or infinity / not a number
    double y[2]; int n = samemath_impl::ieee754_rem_pio2(x, y);
    double ks = samemath_impl::kernel_sin(y[0], y[1], 1), kc = samemath_impl::kernel_cos(y[0], y[1]);
    switch (n & 3) {
        case 0:  *s =  ks; *c =  kc; break;
        case 1:  *s =  kc; *c = -ks; break;
        case 2:  *s = -ks; *c = -kc; break;
        default: *s = -kc; *c =  ks; break;
    }
}

// x to the power y. For the exponents the renderer mostly uses, whole numbers and halves
// (2, 3, 6, 8, 2.5 ...), this multiplies and takes a square root instead of calling the
// general routine: many times faster and, being plain IEEE operations, just as repeatable.
// The short cut is taken for exponents from -24 to 24 and x of moderate size, where no
// intermediate product can overflow or underflow; everything else goes the general way.
static inline double m_pow(double x, double y) {
    double ax = fabs(x), twice = y + y;
    if (ax >= 1e-12 && ax <= 1e12 && twice >= -48 && twice <= 48) {
        int n2 = (int)twice;                                   // twice the exponent, if that is a whole number
        if ((double)n2 == twice && (!(n2 & 1) || x > 0)) {     // (a half exponent needs a positive x)
            int whole = (n2 & 1) ? (n2 - 1) / 2 : n2 / 2;      // the exponent rounded down
            unsigned k = whole < 0 ? 0u - (unsigned)whole : (unsigned)whole;
            double r = 1, b = x;
            while (k) { if (k & 1) r *= b; k >>= 1; if (k) b *= b; }
            if (whole < 0) r = 1 / r;
            return (n2 & 1) ? r * sqrt(x) : r;
        }
    }
    return samemath_impl::ieee754_pow(x, y);
}

// Smaller and larger of two numbers. (fmin and fmax leave some corner cases to the system.)
static inline double m_min(double a, double b) { return a < b ? a : b; }
static inline double m_max(double a, double b) { return a > b ? a : b; }

#endif // SHPBR_SAMEMATH_H

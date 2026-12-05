#include "amy.h"
#include "assert.h"

#ifndef M_PI
    #define M_PI 3.14159265358979323846f
#endif

//#define sin2pi(x) sinf(2 * M_PI * x)
//#define cos2pi(x) cosf(2 * M_PI * x)

#define sin2pi(x) (S2F(sin_lut(F2S(x))))
#define cos2pi(x) (S2F(cos_lut(F2S(x))))


// Filters tend to get weird under this ratio -- this corresponds to 4.4Hz 
#define LOWEST_RATIO 0.0001f

#define FILT_NUM_DELAYS  4    // Need 4 memories for DFI filters, if used (only 2 for DFII).

#ifdef __GNUC__
#pragma GCC diagnostic push                             // save the actual diag context
#pragma GCC diagnostic ignored "-Wuninitialized"  // disable maybe warnings
#endif
float dsps_sqrtf_f32_ansi(float f)
{
    int* f_ptr = (int*)&f;
    const int result = 0x1fbb4000 + (*f_ptr >> 1);
    float* f_result = (float*)&result;
    return *f_result;
}
#ifdef __GNUC__
#pragma GCC diagnostic pop
#endif

int8_t dsps_biquad_gen_lpf_f32(SAMPLE *coeffs, float f, float qFactor)
{
    //qFactor = sqrtf(qFactor);
    
    if (qFactor < 0.51f) {
        qFactor = 0.51f;
    }
    if (f > 0.45f) {
        f = 0.45f;
    }
    float Fs = 1;

    //float w0 = 2 * M_PI * f / Fs;
    //w0 = MAX(0.01f, w0);  // so f >= Fs * 0.01 / (2 pi) = 70.2 Hz
    //float c = cosf(w0);
    //float s = sinf(w0);
    float w0 = f / Fs;
    w0 = MAX(0.01f / (2 * (float)M_PI) , w0);  // so f >= Fs * 0.01 / (2 pi) = 70.2 Hz
    float c = cos2pi(w0);
    float s = sin2pi(w0);

    float alpha = s / (2 * qFactor);
    // sin w0 / (2 Q) < 1
    // => sin w0 < 2 Q
    // If Q >= 0.5, no problem.

    
    float b0 = (1 - c) / 2;
    float b1 = 1 - c;
    float b2 = b0;
    float a0 = 1 + alpha;
    float a1 = -2 * c;
    float a2 = 1 - alpha;

    // Where exactly are those poles?  Impose minima on (1 - r) and w0.
    float r = -99, ww = 0;
    if (false && a2 > 0) { 
        printf("before: r %f a %f %f %f\n", (double)sqrtf(a2 / a0), (double)a0, (double)a1, (double)a2);
        // Limit how close complex poles can get to the unit circle.
        r = MIN(0.99f, sqrtf(a2 / a0));
        float alphadash = (1 - r * r) / (1 + r * r);
        float cosww = c / sqrtf(1 - alphadash * alphadash);
        if (fabsf(cosww) < 1.0f) {
            ww = acosf(cosww);
            a1 = a0 * (-2 * r * cosf(ww));
            a2 = a0 * r * r;
            printf(" after: r %f a %f %f %f\n", (double)r, (double)a0, (double)a1, (double)a2);
        }
    }

    coeffs[0] = F2S(-b0 / a0);
    coeffs[1] = F2S(-b1 / a0);
    coeffs[2] = F2S(-b2 / a0);
    coeffs[3] = F2S(a1 / a0);
    coeffs[4] = F2S(a2 / a0);

    //printf("Flpf t=%f f=%f q=%f alpha %f b0 %f b1 %f b2 %f a1 %f a2 %f r %f theta %f\n", amy_global.total_blocks*AMY_BLOCK_SIZE / (float)AMY_SAMPLE_RATE, f * AMY_SAMPLE_RATE, qFactor, alpha, 
    //       b0 / a0, b1 / a0, b2 / a0, a1 / a0, a2 / a0, r, w0);
    //printf("Slpf t=%f f=%f q=%f b0 %f b1 %f b2 %f a1 %f a2 %f\n", amy_global.total_blocks*AMY_BLOCK_SIZE / (float)AMY_SAMPLE_RATE, f * AMY_SAMPLE_RATE, qFactor,
    //       S2F(coeffs[0]), S2F(coeffs[1]), S2F(coeffs[2]), S2F(coeffs[3]), S2F(coeffs[4]));

    return 0;
}

int8_t dsps_biquad_gen_hpf_f32(SAMPLE *coeffs, float f, float qFactor)
{
    if (qFactor <= 0.0001f) {
        qFactor = 0.0001f;
    }
    if (f > 0.45f) {
        f = 0.45f;
    }
    float Fs = 1;

    //float w0 = 2 * M_PI * f / Fs;
    //float c = cosf(w0);
    //float s = sinf(w0);
    float w0 = f / Fs;
    float c = cos2pi(w0);
    float s = sin2pi(w0);

    float alpha = s / (2 * qFactor);

    float b0 = (1 + c) / 2;
    float b1 = -(1 + c);
    float b2 = b0;
    float a0 = 1 + alpha;
    float a1 = -2 * c;
    float a2 = 1 - alpha;

    coeffs[0] = F2S(b0 / a0);
    coeffs[1] = F2S(b1 / a0);
    coeffs[2] = F2S(b2 / a0);
    coeffs[3] = F2S(a1 / a0);
    coeffs[4] = F2S(a2 / a0);
    return 0;
}

int8_t dsps_biquad_gen_bpf_f32(SAMPLE *coeffs, float f, float qFactor)
{
    if (qFactor <= 0.0001f) {
        qFactor = 0.0001f;
    }
    if (f > 0.45f) {
        f = 0.45f;
    }
    float Fs = 1;

    //float w0 = 2 * M_PI * f / Fs;
    //float c = cosf(w0);
    //float s = sinf(w0);
    float w0 = f / Fs;
    float c = cos2pi(w0);
    float s = sin2pi(w0);

    float alpha = s / (2 * qFactor);

    float b0 = s / 2;
    float b1 = 0;
    float b2 = -b0;
    float a0 = 1 + alpha;
    float a1 = -2 * c;
    float a2 = 1 - alpha;

    coeffs[0] = F2S(b0 / a0);
    coeffs[1] = F2S(b1 / a0);
    coeffs[2] = F2S(b2 / a0);
    coeffs[3] = F2S(a1 / a0);
    coeffs[4] = F2S(a2 / a0);
    return 0;
}

int8_t dsps_biquad_gen_notch_f32(SAMPLE *coeffs, float f, float qFactor)
{
    if (qFactor <= 0.0001f) {
        qFactor = 0.0001f;
    }
    if (f > 0.45f) {
        f = 0.45f;
    }
    float Fs = 1;

    float w0 = f / Fs;
    // The notch depends on precise zero placement: cos2pi()'s absolute LUT
    // error (~2^-15) skews the center by several percent at low f, enough to
    // miss the notch's own bandwidth at high Q. The half-angle form keeps
    // 1 - cos(w0) to the LUT's relative precision instead.
    float sh = sin2pi(w0 / 2);
    float c = 1 - 2 * sh * sh;
    float s = sin2pi(w0);

    float alpha = s / (2 * qFactor);

    float b0 = 1;
    float b1 = -2 * c;
    float b2 = 1;
    float a0 = 1 + alpha;
    float a1 = -2 * c;
    float a2 = 1 - alpha;

    coeffs[0] = F2S(b0 / a0);
    coeffs[1] = F2S(b1 / a0);
    coeffs[2] = F2S(b2 / a0);
    coeffs[3] = F2S(a1 / a0);
    coeffs[4] = F2S(a2 / a0);
    return 0;
}

/* SMULR6 truncates both operands to 12 fractional bits.  At low cutoff the
 * split-feedback corrections e = 2 + a1 and f = 1 - a2 are ~2^-10, so they keep
 * only 2-3 significant bits and the pole lands well off target: HPF/BPF at
 * Q >= 2 rings up into clipping or loses its resonance, and the LPF numerator
 * rounds to zero.  Exact multiply, ~2 more instructions. */
#ifdef AMY_HAS_MUL64
#define FILT_MUL_SS(a, b) SMUL64R(a, b)
#else
#define FILT_MUL_SS(a, b) SMULR6(a, b)
#endif

// FILT_MUL_SS for a coefficient fixed across a loop.  SMUL64R's shift does not land
// on a word boundary, so it needs both words of the product and shifts to join them.
// Moving that shift into the coefficient, once, leaves just the high word, with the
// same result as long as the shifted coefficient fits, which is |a| < 0.5.
#ifdef AMY_HAS_MUL64
#define FILT_MULH(a, b) ((SAMPLE)(((int64_t)(a) * (int64_t)(b)) >> 32))
#ifndef USE_ROUNDING_IN_SMUL64
#define FILT_HAS_MULH
#define FILT_MULH_FITS(a) ((a) >= -(1 << (S_FRAC_BITS - 1)) && (a) < (1 << (S_FRAC_BITS - 1)))
#define FILT_MULH_COEF(a) ((SAMPLE)((uint32_t)(a) << (32 - S_FRAC_BITS)))
#endif
#endif

// One sample through n first-order allpass stages sharing coefficient a;
// w[0..n-1] are the per-stage memories.  Transposed direct form II of
// H(z) = (a + z^-1)/(1 + a z^-1) with one state word per stage, so six stages
// plus the feedback sample fit filter_delay.  The same a feeds both
// multiplies, so each stage is exactly allpass for any representable |a| < 1 -
// coefficient quantization moves the phase curve but never the gain.
static inline SAMPLE allpass1_chain(SAMPLE x0, SAMPLE a, SAMPLE *w, int n) {
    for (int k = 0; k < n; ++k) {
        SAMPLE y0 = FILT_MUL_SS(a, x0) + w[k];
        w[k] = x0 - FILT_MUL_SS(a, y0);
        x0 = y0;
    }
    return x0;
}

#define PHASER_STAGES 6

// 6-stage phaser: global feedback around the allpass chain, 50/50 dry mix,
// in place on block.  w[0..PHASER_STAGES-1] = stage memories,
// w[PHASER_STAGES] = feedback sample.  The chain is unity-gain and the loop
// gain is fb < 1 at every frequency, so no block-floating-point wrapper is
// needed: worst-case resonant gain 1/(1-fb) stays inside s8.23 headroom.
static AMY_IRAM_ATTR void dsps_phaser_f32_ansi(SAMPLE *block, int len, SAMPLE a, SAMPLE fb, SAMPLE *w) {
    for (int i = 0; i < len; ++i) {
        SAMPLE x0 = block[i];
        SAMPLE y0 = allpass1_chain(x0 + FILT_MUL_SS(fb, w[PHASER_STAGES]), a, w, PHASER_STAGES);
        w[PHASER_STAGES] = y0;
        block[i] = SHIFTR(x0 + y0, 1);
    }
}

#ifndef AMY_HAS_MUL64
// On the RP2040 (and other ARMV6 platforms) we use block-floating-point)
#define USE_BLOCK_FLOATING_POINT
#endif

#define FILTER_SCALEUP_BITS 0  // Apply this gain to input before filtering to avoid underflow in intermediate value.
#define FILTER_BIQUAD_SCALEUP_BITS 0  // Apply this gain to input before filtering to avoid underflow in intermediate value.
#define FILTER_BIQUAD_SCALEDOWN_BITS 0  // Extra headroom for EQ filters to avoid clipping on loud signals.

int8_t dsps_biquad_f32_ansi(const SAMPLE *input, SAMPLE *output, int len, SAMPLE *coef, SAMPLE *w) {
    AMY_PROFILE_START(DSPS_BIQUAD_F32_ANSI)

    // Zeros then poles - Direct Form I
    // We need 2 memories for input, and 2 for output.
    SAMPLE x1 = w[0];
    SAMPLE x2 = w[1];
    SAMPLE y1 = w[2];
    SAMPLE y2 = w[3];
    for (int i = 0 ; i < len ; i++) {
        SAMPLE x0 = SHIFTL(input[i], FILTER_BIQUAD_SCALEUP_BITS);
        // SAMPLE x0 = SHIFTR(input[i], FILTER_BIQUAD_SCALEDOWN_BITS);
        SAMPLE w0 = FILT_MUL_SS(coef[0], x0) + FILT_MUL_SS(coef[1], x1) + FILT_MUL_SS(coef[2], x2);
        SAMPLE y0 = w0 - FILT_MUL_SS(coef[3], y1) - FILT_MUL_SS(coef[4], y2);
        x2 = x1;
        x1 = x0;
        y2 = y1;
        y1 = y0;
        output[i] = SHIFTR(y0, FILTER_BIQUAD_SCALEUP_BITS);
        //output[i] = SHIFTL(y0, FILTER_BIQUAD_SCALEDOWN_BITS);
    }
    w[0] = x1;
    w[1] = x2;
    w[2] = y1;
    w[3] = y2;
    AMY_PROFILE_STOP(DSPS_BIQUAD_F32_ANSI)

    return 0;
}

int8_t dsps_biquad_f32_ansi_commuted(const SAMPLE *input, SAMPLE *output, int len, SAMPLE *coef, SAMPLE *w) {
    AMY_PROFILE_START(DSPS_BIQUAD_F32_ANSI_COMMUTED)
    // poles before zeros, for Direct Form II
    for (int i = 0 ; i < len ; i++) {
        SAMPLE d0 = input[i] - FILT_MUL_SS(coef[3], w[0]) - FILT_MUL_SS(coef[4], w[1]);
        output[i] = FILT_MUL_SS(coef[0], d0) + FILT_MUL_SS(coef[1], w[0]) + FILT_MUL_SS(coef[2], w[1]);
        w[1] = w[0];
        w[0] = d0;
    }
    AMY_PROFILE_STOP(DSPS_BIQUAD_F32_ANSI_COMMUTED)

    return 0;
}

// Each loop below is written once and expanded for both multiplies.
#define BIQUAD_SPLIT_FB_LOOP(MUL) \
    for (int i = 0 ; i < len ; i++) { \
        SAMPLE x0 = SHIFTL(input[i], FILTER_SCALEUP_BITS); \
        SAMPLE w0 = MUL(b0, x0) + MUL(b1, x1) + MUL(b2, x2); \
        SAMPLE y0 = w0 + SHIFTL(y1, 1) - y2; \
        y0 = y0 - MUL(e, y1) + MUL(f, y2); \
        x2 = x1; \
        x1 = x0; \
        y2 = y1; \
        y1 = y0; \
        output[i] = SHIFTR(y0, FILTER_SCALEUP_BITS); \
    }

int8_t dsps_biquad_f32_ansi_split_fb(const SAMPLE *input, SAMPLE *output, int len, SAMPLE *coef, SAMPLE *w) {
    AMY_PROFILE_START(DSPS_BIQUAD_F32_ANSI_SPLIT_FB)
    // Rewrite the feeedback coefficients as a1 = -2 + e and a2 = 1 - f
    SAMPLE x1 = w[0];
    SAMPLE x2 = w[1];
    SAMPLE y1 = w[2];
    SAMPLE y2 = w[3];
    SAMPLE b0 = coef[0], b1 = coef[1], b2 = coef[2];
    SAMPLE e = F2S(2.0f) + coef[3];  // So coef[3] = -2 + e
    SAMPLE f = F2S(1.0f) - coef[4];  // So coef[4] = 1 - f
    //fprintf(stderr, "e=%f (%d) f=%f\n", S2F(e), (e < F2S(0.0625)), S2F(f));
#ifdef FILT_HAS_MULH
    if (FILT_MULH_FITS(b0) && FILT_MULH_FITS(b1) && FILT_MULH_FITS(b2) && FILT_MULH_FITS(e) && FILT_MULH_FITS(f)) {
        b0 = FILT_MULH_COEF(b0);
        b1 = FILT_MULH_COEF(b1);
        b2 = FILT_MULH_COEF(b2);
        e = FILT_MULH_COEF(e);
        f = FILT_MULH_COEF(f);
        BIQUAD_SPLIT_FB_LOOP(FILT_MULH);
    } else
#endif
    {
        BIQUAD_SPLIT_FB_LOOP(FILT_MUL_SS);
    }
    w[0] = x1;
    w[1] = x2;
    w[2] = y1;
    w[3] = y2;
    AMY_PROFILE_STOP(DSPS_BIQUAD_F32_ANSI_SPLIT_FB)

    return 0;
}

AMY_IRAM_ATTR SAMPLE scan_max(SAMPLE* block, int len) {
    AMY_PROFILE_START(SCAN_MAX)

    // Find the max abs sample value in a block.
    SAMPLE max = 0;
    while (len--) {
        SAMPLE val = *block++;
        if (val > max) max = val;
        else if ((-val) > max) max = -val;
    }
    AMY_PROFILE_STOP(SCAN_MAX)
    return max;
}

#ifdef USE_BLOCK_FLOATING_POINT

// 16 bit pseudo floating-point multiply.
// See https://colab.research.google.com/drive/1_uQto5WSVMiSPHQ34cHbCC6qkF614EoN#scrollTo=njPHwSB9VIJi

#ifdef AMY_USE_FIXEDPOINT
static inline SAMPLE ABS(SAMPLE a) {
    if (a > 0)
        return a;
    else
        return -a;
}
#endif

static inline int headroom(SAMPLE a) {
    // How many bits bigger can this value get before overflow?
#ifdef AMY_USE_FIXEDPOINT
    return __builtin_clz(ABS(a) | 1) - 1;  // -1 for sign bit.
#else  // !AMY_USE_FIXEDPOINT
    // How many bits can you shift before this max overflows?
    int bits = 0;
    while(a < F2S(128.0f) && bits < 32) {
        a = SHIFTL(a, 1);
        ++bits;
    }
    return bits;
#endif  // AMY_USE_FIXEDPOINT
}

static inline int nheadroom16(SAMPLE a) {
    // Headroom with MAX(0, 16 - headroom(a)) precomputed.
#ifdef AMY_USE_FIXEDPOINT
    return MAX(0, 16 - (__builtin_clz(ABS(a) | 1) - 1));  // -1 for sign bit.
#else  // !AMY_USE_FIXEDPOINT
    // How many bits can you shift before this max overflows?
    int bits = 0;
    while(a < F2S(128.0f) && bits < 32) {
        a = SHIFTL(a, 1);
        ++bits;
    }
    return bits;
#endif  // AMY_USE_FIXEDPOINT
}

#ifdef AMY_USE_FIXEDPOINT

SAMPLE top16SMUL(SAMPLE a, SAMPLE b) {
    // Multiply the top 15 bits of a and b.
    //int adropped = MAX(0, 16 - headroom(a));
    int adropped = nheadroom16(a);  //MAX(0, 16 - headroom(a));
    if (adropped) {
        a = SHIFTR(SHIFTR(a, adropped - 1) + 1, 1);
    }
    int resultdrop = 23 - adropped;
    int bdropped = MIN(resultdrop, nheadroom16(b)); // MAX(0, 16 - headroom(b)));
    if (bdropped) {
        //b = SHIFTR(b + (1 << (bdropped - 1)), bdropped);
        b = SHIFTR(SHIFTR(b, bdropped - 1) + 1, 1);
    }
    resultdrop -= bdropped;
    SAMPLE result = a * b;
    if (resultdrop) {
        //return SHIFTR(result + (1 << (resultdrop - 1)), resultdrop);
        return SHIFTR(SHIFTR(result, resultdrop - 1) + 1, 1);
    }
    return result;
}

SAMPLE top16SMUL_a_part(SAMPLE a, int *p_resultdrop) {
    // Just the processing of a, so we can split it out
    int adropped = nheadroom16(a);
    if (adropped) {
        //a = SHIFTR(a + (1 << (adropped - 1)), adropped);
        a = SHIFTR(SHIFTR(a, adropped - 1) + 1, 1);
    }
    *p_resultdrop = 23 - adropped;
    return a;
}

SAMPLE top16SMUL_after_a(SAMPLE a_processed, SAMPLE b, int resultdrop, int bnheadroom16) {
    // The rest of top16SMUL after a has been preprocessed by top16SML_a_part.
    //int bdropped = MIN(resultdrop, MAX(0, 16 - bheadroom));
    int bdrop = MIN(resultdrop, bnheadroom16);
    if (bdrop) {
        //b = SHIFTR(b + (1 << (bdrop - 1)), bdrop);
        b = SHIFTR(SHIFTR(b, bdrop - 1) + 1, 1);
        resultdrop -= bdrop;
    }
    SAMPLE result = a_processed * b;
    if (resultdrop) {
        //return SHIFTR(result + (1 << (resultdrop - 1)), resultdrop);
        return SHIFTR(SHIFTR(result, resultdrop - 1) + 1, 1);
    }
    return result;
}

#else // !AMY_USE_FIXEDPOINT

// Sidestep all this logic for SAMPLE == float.

SAMPLE top16SMUL(SAMPLE a, SAMPLE b) {
    return a * b;
}

SAMPLE top16SMUL_a_part(SAMPLE a, int *p_adropped) {
    *p_adropped = 0;  // dropped_bits registration unused in float.
    return a;
}

SAMPLE top16SMUL_after_a(SAMPLE a_processed, SAMPLE b, int adropped_unused, int bheadroom_unused) {
    return a_processed * b;
}

#endif // AMY_USE_FIXEDPOINT

// This is the multiply just for dsps_biquad_f32_ansi_split_fb_twice, which is only used for FILTER_LPF24.
#define FILT_MUL_SS_24(a, b) top16SMUL(a, b)

AMY_IRAM_ATTR SAMPLE dsps_biquad_f32_ansi_split_fb_once(const SAMPLE *input, SAMPLE *output, int len, SAMPLE *coef, SAMPLE *w, SAMPLE max_val) {
    // Apply the filter once (for 12 dB/oct LPF)
    AMY_PROFILE_START(DSPS_BIQUAD_F32_ANSI_SPLIT_FB)
    // Rewrite the feeedback coefficients as a1 = -2 + e and a2 = 1 - f
    SAMPLE x1 = w[0];
    SAMPLE x2 = w[1];
    SAMPLE y1 = w[2];
    SAMPLE y2 = w[3];
    SAMPLE state_max = scan_max(w, 4);
    int abits, bbits, cbits, ebits, fbits;
    SAMPLE a = top16SMUL_a_part(coef[0], &abits);
    SAMPLE e = top16SMUL_a_part(F2S(2.0f) + coef[3], &ebits);  // So coef[3] = -2 + e
    SAMPLE f = top16SMUL_a_part(F2S(1.0f) - coef[4], &fbits);  // So coef[4] = 1 - f
    assert(FILTER_SCALEUP_BITS == 0);
    bbits = nheadroom16(max_val);
    cbits = nheadroom16(SHIFTL(MAX(SHIFTL(state_max, 1), max_val), 2));
    SAMPLE max_out = 0;
    for (int i = 0 ; i < len ; i++) {
        SAMPLE x0 = top16SMUL_after_a(a, input[i], abits, bbits);  // headroom(input[i]);
        SAMPLE w0 = x0 + SHIFTL(x1, 1) + x2;
        SAMPLE y0 = w0 + SHIFTL(y1, 1) - y2;
        y0 = y0
            - top16SMUL_after_a(e, y1, ebits, cbits)
            + top16SMUL_after_a(f, y2, fbits, cbits);
        x2 = x1;
        x1 = x0;
        y2 = y1;
        y1 = y0;
        output[i] = y0;
        if (y0 < 0) y0 = -y0;
        if (y0 > max_out)
            max_out = y0;
    }
    w[0] = x1;
    w[1] = x2;
    w[2] = y1;
    w[3] = y2;
    AMY_PROFILE_STOP(DSPS_BIQUAD_F32_ANSI_SPLIT_FB)

    return max_out;
}

AMY_IRAM_ATTR SAMPLE dsps_biquad_f32_ansi_split_fb_twice_fixedzeros(const SAMPLE *input, SAMPLE *output, int len, SAMPLE *coef, SAMPLE *w, SAMPLE max_val) {
    // Apply the filter twice
    AMY_PROFILE_START(DSPS_BIQUAD_F32_ANSI_SPLIT_FB_TWICE)
    // Rewrite the feeedback coefficients as a1 = -2 + e and a2 = 1 - f
    SAMPLE x1 = w[0];
    SAMPLE x2 = w[1];
    SAMPLE y1 = w[2];
    SAMPLE y2 = w[3];
    SAMPLE v1 = w[4];
    SAMPLE v2 = w[5];
    SAMPLE state_max = scan_max(w, 6);
    int abits, bbits, cbits, ebits, fbits;
    SAMPLE a = top16SMUL_a_part(coef[0], &abits);
    SAMPLE e = top16SMUL_a_part(F2S(2.0f) + coef[3], &ebits);  // So coef[3] = 2 + e
    SAMPLE f = top16SMUL_a_part(F2S(1.0f) - coef[4], &fbits);  // So coef[4] = 1 - f
    assert(FILTER_SCALEUP_BITS == 0);
    bbits = nheadroom16(max_val);
    cbits = nheadroom16(SHIFTL(MAX(SHIFTL(state_max, 1), max_val), 2));
    SAMPLE max_out = 0;
    for (int i = 0 ; i < len ; i++) {
        SAMPLE x0, w0, v0;
        x0 = top16SMUL_after_a(a, input[i], abits, bbits);  // headroom(input[i]);
        w0 = x0 + SHIFTL(x1, 1) + x2;
        v0 = w0 + SHIFTL(v1, 1) - v2;
        v0 = v0
            - top16SMUL_after_a(e, v1, ebits, cbits)
            + top16SMUL_after_a(f, v2, fbits, cbits);
        w0 = v0 + SHIFTL(v1, 1) + v2;
        w0 = top16SMUL_after_a(a, w0, abits, cbits);
        SAMPLE y0 = w0 + SHIFTL(y1, 1) - y2;
        y0 = y0
            - top16SMUL_after_a(e, y1, ebits, cbits)
            + top16SMUL_after_a(f, y2, fbits, cbits);
        x2 = x1;
        x1 = x0;
        v2 = v1;
        v1 = v0;
        y2 = y1;
        y1 = y0;
        output[i] = y0;
        if (y0 < 0) y0 = -y0;
        if (y0 > max_out)
            max_out = y0;
    }
    w[0] = x1;
    w[1] = x2;
    w[2] = y1;
    w[3] = y2;
    w[4] = v1;
    w[5] = v2;
    AMY_PROFILE_STOP(DSPS_BIQUAD_F32_ANSI_SPLIT_FB_TWICE)

    return max_out;
}
#else  // !USE_BLOCK_FLOATING_POINT

AMY_IRAM_ATTR SAMPLE dsps_biquad_f32_ansi_split_fb_once_fixedzeros(const SAMPLE *input, SAMPLE *output, int len, SAMPLE *coef, SAMPLE *w, SAMPLE max_val) {
    // Apply the filter once (for 12 dB/oct LPF)
    AMY_PROFILE_START(DSPS_BIQUAD_F32_ANSI_SPLIT_FB)
    // Rewrite the feeedback coefficients as a1 = -2 + e and a2 = 1 - f
    SAMPLE x1 = w[0];
    SAMPLE x2 = w[1];
    SAMPLE y1 = w[2];
    SAMPLE y2 = w[3];
    SAMPLE a = coef[0];
    SAMPLE e = F2S(2.0f) + coef[3];   // So coef[3] = -2 + e
    SAMPLE f = F2S(1.0f) - coef[4];   // So coef[4] = 1 - f
    SAMPLE max_out = 0;
    for (int i = 0 ; i < len ; i++) {
        SAMPLE x0 = FILT_MUL_SS(a, input[i]);
        SAMPLE w0 = x0 + SHIFTL(x1, 1) + x2;
        SAMPLE y0 = w0 + SHIFTL(y1, 1) - y2;
        y0 = y0 - FILT_MUL_SS(e, y1) + FILT_MUL_SS(f, y2);
        x2 = x1;
        x1 = x0;
        y2 = y1;
        y1 = y0;
        output[i] = y0;
        if (y0 < 0) y0 = -y0;
        if (y0 > max_out)
            max_out = y0;
    }
    w[0] = x1;
    w[1] = x2;
    w[2] = y1;
    w[3] = y2;
    AMY_PROFILE_STOP(DSPS_BIQUAD_F32_ANSI_SPLIT_FB)

    return max_out;
}

#define BIQUAD_SPLIT_FB_TWICE_LOOP(MUL) \
    for (int i = 0 ; i < len ; i++) { \
        SAMPLE x0, w0, v0; \
        x0 = MUL(a, input[i]); \
        w0 = x0 + SHIFTL(x1, 1) + x2; \
        v0 = w0 + SHIFTL(v1, 1) - v2; \
        v0 = v0 - MUL(e, v1) + MUL(f, v2); \
        w0 = v0 + SHIFTL(v1, 1) + v2; \
        w0 = MUL(a, w0); \
        SAMPLE y0 = w0 + SHIFTL(y1, 1) - y2; \
        y0 = y0 - MUL(e, y1) + MUL(f, y2); \
        x2 = x1; \
        x1 = x0; \
        v2 = v1; \
        v1 = v0; \
        y2 = y1; \
        y1 = y0; \
        output[i] = y0; \
        if (y0 < 0) y0 = -y0; \
        if (y0 > max_out) \
            max_out = y0; \
    }

AMY_IRAM_ATTR SAMPLE dsps_biquad_f32_ansi_split_fb_twice_fixedzeros(const SAMPLE *input, SAMPLE *output, int len, SAMPLE *coef, SAMPLE *w, SAMPLE max_val_unused) {
    AMY_PROFILE_START(DSPS_BIQUAD_F32_ANSI_SPLIT_FB)
    // Rewrite the feeedback coefficients as a1 = -2 + e and a2 = 1 - f
    SAMPLE x1 = w[0];
    SAMPLE x2 = w[1];
    SAMPLE y1 = w[2];
    SAMPLE y2 = w[3];
    SAMPLE v1 = w[4];
    SAMPLE v2 = w[5];
    SAMPLE a = coef[0];
    SAMPLE e = F2S(2.0f) + coef[3];  // So coef[3] = -2 + e
    SAMPLE f = F2S(1.0f) - coef[4];  // So coef[4] = 1 - f
    //fprintf(stderr, "e=%f (%d) f=%f\n", S2F(e), (e < F2S(0.0625)), S2F(f));
    SAMPLE max_out = 0;
#ifdef FILT_HAS_MULH
    if (FILT_MULH_FITS(a) && FILT_MULH_FITS(e) && FILT_MULH_FITS(f)) {
        a = FILT_MULH_COEF(a);
        e = FILT_MULH_COEF(e);
        f = FILT_MULH_COEF(f);
        BIQUAD_SPLIT_FB_TWICE_LOOP(FILT_MULH);
    } else
#endif
    {
        BIQUAD_SPLIT_FB_TWICE_LOOP(FILT_MUL_SS);
    }
    w[0] = x1;
    w[1] = x2;
    w[2] = y1;
    w[3] = y2;
    w[4] = v1;
    w[5] = v2;
    AMY_PROFILE_STOP(DSPS_BIQUAD_F32_ANSI_SPLIT_FB)

    return max_out;
}

#endif

void filters_deinit(uint16_t bus) {
    SAMPLE **eq_coeffs = amy_global.bus[bus]->eq.eq_coeffs;
    SAMPLE ***eq_delay = amy_global.bus[bus]->eq.eq_delay;
    for(uint16_t i=0;i<AMY_NCHANS;i++) {
        for(uint16_t j=0;j<3;j++) free(eq_delay[i][j]);
        free(eq_delay[i]);
    }
    for(uint16_t i=0;i<3;i++) free(eq_coeffs[i]);
    free(eq_coeffs);
    free(eq_delay);
    amy_global.bus[bus]->eq.eq_coeffs = NULL;
    amy_global.bus[bus]->eq.eq_delay = NULL;
}


void filters_init(uint16_t bus) {
    SAMPLE ***p_eq_coeffs = &amy_global.bus[bus]->eq.eq_coeffs;
    SAMPLE ****p_eq_delay = &amy_global.bus[bus]->eq.eq_delay;
    // bus_reset() runs at start and again on every RESET_ALL_OSCS: allocate
    // once (global_deinit() frees), and only clear the state below after that.
    if (*p_eq_coeffs == NULL) {
        *p_eq_coeffs = malloc_caps(sizeof(SAMPLE*)*3, amy_global.config.ram_caps_fbl);
        *p_eq_delay = malloc_caps(sizeof(SAMPLE**)*AMY_NCHANS, amy_global.config.ram_caps_fbl);
        for(uint16_t i=0;i<3;i++) {
            (*p_eq_coeffs)[i] = malloc_caps(sizeof(SAMPLE) * 5, amy_global.config.ram_caps_fbl);
        }
        for(uint16_t i=0;i<AMY_NCHANS;i++) {
            (*p_eq_delay)[i] = malloc_caps(sizeof(SAMPLE*) * 3, amy_global.config.ram_caps_fbl);
            for(uint16_t j=0;j<3;j++) {
                (*p_eq_delay)[i][j] = malloc_caps(sizeof(SAMPLE) * FILT_NUM_DELAYS, amy_global.config.ram_caps_fbl);
            }
        }
    }

    for (int c = 0; c < AMY_NCHANS; ++c) {
        for (int b = 0; b < 3; ++b) {
            for (int d = 0; d < FILT_NUM_DELAYS; ++d) {
                (*p_eq_delay)[c][b][d] = 0;
            }
        }
    }
    parametric_eq_update(bus);
}


// Three sections in series, each y = x + (G - 1) F(x): a first-order low
// shelf at EQ_CENTER_LOW, a Q 1 peak at EQ_CENTER_MED and a first-order high
// shelf at EQ_CENTER_HIGH.  F = (1 + A)/2 or (1 - A)/2 for an allpass A, so
// |y|^2 = 1 + cos^2(phi) (G^2 - 1): flat at 0 dB, no overshoot, and a band at
// 0 dB is skipped.  The allpass corner moves by sqrt(G) (Zolzer's cut
// correction, split both ways), so each EQ_CENTER_* is its band's half-gain
// point in dB and +n dB and -n dB mirror.  F runs in direct form 1 and the
// stored state is the band output scaled down (by 2, or by 8 for the high
// shelf), so each multiply is one high-word product.
// Coefficients hold half their value (Q31 in fixed point, Q15 without a
// 32x32 -> 64 multiply), so EQ_MULH(x, EQ_COEF(f)) = x * f / 2 in every build.
#ifdef AMY_USE_FIXEDPOINT
#if defined(AMY_HAS_MUL64) && !defined(AMY_EQ_MUL32)
#define EQ_MULH(x, k) FILT_MULH(x, k)
static SAMPLE EQ_COEF(float f) {
    f = MAX(-1.0f, MIN(0.99999994f, f));
    return (SAMPLE)lrintf(f * 2147483648.0f);
}
#else
// ARMv6-M (RP2040) has only MULS, 32x32 -> low 32, so an int64_t product is an
// __aeabi_lmul call.  With k in Q15, x * k >> 16 splits exactly into x's
// signed high and unsigned low 16 bits, each product fitting in 32 bits
// (|x_lo * k| < 2^31): two MULS, the same floor as the 64-bit form, at the
// cost of Q15 coefs (output within ~-85 dB of it).  A macro, not a function:
// at -Os (the RP2040 default) an inline function stays a call.  AMY_EQ_MUL32
// selects this on any host, to check it.
#define EQ_MULH(x, k) (((x) >> 16) * (k) + ((((x) & 0xffff) * (k)) >> 16))
static SAMPLE EQ_COEF(float f) {
    f = MAX(-1.0f, MIN(0.99996948f, f));
    return (SAMPLE)lrintf(f * 32768.0f);
}
#endif
#else
#define EQ_MULH(x, k) ((x) * (k))
static SAMPLE EQ_COEF(float f) { return 0.5f * f; }
#endif

// Coefficients stay in range for the documented -15..+15 dB.
#define EQ_GAIN_MIN 0.17782794f  // -15 dB
#define EQ_GAIN_MAX 5.6234133f   // +15 dB

// Each band's coef is {b0, fb1[, fb2]}: y0 = b0 (zeros) + fb1 y1 + fb2 y2, the
// feedback terms added (the negated denominator), for the dsps_*shelf/peak
// kernels below.
void parametric_eq_update(uint16_t bus) {
    eq_state_t *eq = &amy_global.bus[bus]->eq;
    float g, sqrt_g, t, a;
    // Low shelf: F = (1 + A1)/2 = (1 + a)/2 (1 + z^-1) / (1 + a z^-1).
    g = MAX(EQ_GAIN_MIN, MIN(EQ_GAIN_MAX, S2F(eq->eq[0])));
    sqrt_g = sqrtf(g);
    t = tanf((float)M_PI * (float)EQ_CENTER_LOW / (float)AMY_SAMPLE_RATE) / sqrt_g;
    a = (t - 1.0f) / (t + 1.0f);
    eq->eq_coeffs[0][0] = EQ_COEF((g - 1.0f) * (1.0f + a) / 2.0f);
    eq->eq_coeffs[0][1] = EQ_COEF(-a);
    // Peak: F = (1 - A2)/2 = (1 + a)/2 (1 - z^-2) / (1 - c (1 - a) z^-1 - a z^-2).
    // With t = s/2 this is dsps_biquad_gen_bpf_f32's band-pass at Q 1.  Exact
    // cosf/sinf rather than cos2pi/sin2pi: this runs only on a gain change.
    float w0 = (float)EQ_CENTER_MED / (float)AMY_SAMPLE_RATE;
    float c = cosf(2.0f * (float)M_PI * w0);
    float s = sinf(2.0f * (float)M_PI * w0);
    g = MAX(EQ_GAIN_MIN, MIN(EQ_GAIN_MAX, S2F(eq->eq[1])));
    sqrt_g = sqrtf(g);
    t = s / 2.0f / sqrt_g;
    a = (t - 1.0f) / (t + 1.0f);
    eq->eq_coeffs[1][0] = EQ_COEF((g - 1.0f) * (1.0f + a) / 2.0f);
    eq->eq_coeffs[1][1] = EQ_COEF(c * (1.0f - a) / 2.0f);  // fb1 / 2, |fb1| < 2
    eq->eq_coeffs[1][2] = EQ_COEF(a);
    // High shelf: F = (1 - A1)/2 = (1 - a)/2 (1 - z^-1) / (1 + a z^-1).
    g = MAX(EQ_GAIN_MIN, MIN(EQ_GAIN_MAX, S2F(eq->eq[2])));
    sqrt_g = sqrtf(g);
    t = tanf((float)M_PI * (float)EQ_CENTER_HIGH / (float)AMY_SAMPLE_RATE) * sqrt_g;
    a = (t - 1.0f) / (t + 1.0f);
    eq->eq_coeffs[2][0] = EQ_COEF((g - 1.0f) * (1.0f - a) / 8.0f);  // b0 up to 2.2 at +15 dB, stored /4
    eq->eq_coeffs[2][1] = EQ_COEF(-a);
    // A band at 0 dB starts clean when it comes back, also after
    // amy_fill_buffer has skipped the whole EQ.
    for (int b = 0; b < 3; ++b) {
        if (eq->eq[b] != F2S(1.0f)) continue;
        for (int ch = 0; ch < AMY_NCHANS; ++ch)
            for (int d = 0; d < FILT_NUM_DELAYS; ++d) eq->eq_delay[ch][b][d] = 0;
    }
}

// Two samples per pass, so the state rotates by renaming (len is even).
// noinline - inlined into the band loop they lose the hardware loop.
// y1, y2 hold the band output / 2.
static AMY_NOINLINE AMY_IRAM_ATTR void dsps_lowshelf_f32_ansi(SAMPLE *block, int len, const SAMPLE *coef, SAMPLE *w) {
    SAMPLE b0 = coef[0], fb1 = coef[1];
    SAMPLE x1 = w[0], y1 = w[1];
    for (int i = 0; i < len; i += 2) {
        SAMPLE xa = block[i];
        SAMPLE ya = EQ_MULH(xa + x1, b0) + 2 * EQ_MULH(y1, fb1);
        block[i] = xa + 2 * ya;
        SAMPLE xb = block[i + 1];
        SAMPLE yb = EQ_MULH(xb + xa, b0) + 2 * EQ_MULH(ya, fb1);
        block[i + 1] = xb + 2 * yb;
        x1 = xb;
        y1 = yb;
    }
    w[0] = x1;
    w[1] = y1;
}

static AMY_NOINLINE AMY_IRAM_ATTR void dsps_peak_f32_ansi(SAMPLE *block, int len, const SAMPLE *coef, SAMPLE *w) {
    SAMPLE b0 = coef[0], fb1 = coef[1], fb2 = coef[2];
    SAMPLE x1 = w[0], x2 = w[1], y1 = w[2], y2 = w[3];
    for (int i = 0; i < len; i += 2) {
        SAMPLE xa = block[i];
        SAMPLE ya = EQ_MULH(xa - x2, b0) + 4 * EQ_MULH(y1, fb1) + 2 * EQ_MULH(y2, fb2);
        block[i] = xa + 2 * ya;
        SAMPLE xb = block[i + 1];
        SAMPLE yb = EQ_MULH(xb - x1, b0) + 4 * EQ_MULH(ya, fb1) + 2 * EQ_MULH(y1, fb2);
        block[i + 1] = xb + 2 * yb;
        x2 = xa;
        x1 = xb;
        y2 = ya;
        y1 = yb;
    }
    w[0] = x1;
    w[1] = x2;
    w[2] = y1;
    w[3] = y2;
}

// y1 holds the band output / 8.
static AMY_NOINLINE AMY_IRAM_ATTR void dsps_highshelf_f32_ansi(SAMPLE *block, int len, const SAMPLE *coef, SAMPLE *w) {
    SAMPLE b0 = coef[0], fb1 = coef[1];
    SAMPLE x1 = w[0], y1 = w[1];
    for (int i = 0; i < len; i += 2) {
        SAMPLE xa = block[i];
        SAMPLE ya = EQ_MULH(xa - x1, b0) + 2 * EQ_MULH(y1, fb1);
        block[i] = xa + 8 * ya;
        SAMPLE xb = block[i + 1];
        SAMPLE yb = EQ_MULH(xb - xa, b0) + 2 * EQ_MULH(ya, fb1);
        block[i + 1] = xb + 8 * yb;
        x1 = xb;
        y1 = yb;
    }
    w[0] = x1;
    w[1] = y1;
}

AMY_IRAM_ATTR void parametric_eq_process(uint16_t bus, SAMPLE *block) {
    AMY_PROFILE_START(PARAMETRIC_EQ_PROCESS)
    eq_state_t *eq = &amy_global.bus[bus]->eq;
    for (int c = 0; c < AMY_NCHANS; ++c) {
        SAMPLE *cblock = block + c * AMY_BLOCK_SIZE;
        for (int b = 0; b < 3; ++b) {
            if (eq->eq[b] == F2S(1.0f)) continue;  // state cleared by parametric_eq_update
            SAMPLE *w = eq->eq_delay[c][b];
            if (b == 0) dsps_lowshelf_f32_ansi(cblock, AMY_BLOCK_SIZE, eq->eq_coeffs[0], w);
            else if (b == 1) dsps_peak_f32_ansi(cblock, AMY_BLOCK_SIZE, eq->eq_coeffs[1], w);
            else dsps_highshelf_f32_ansi(cblock, AMY_BLOCK_SIZE, eq->eq_coeffs[2], w);
        }
    }
    AMY_PROFILE_STOP(PARAMETRIC_EQ_PROCESS)
}


void hpf_buf(SAMPLE *buf, SAMPLE *state) {
    AMY_PROFILE_START(HPF_BUF)

    // Implement a dc-blocking HPF with a pole at (decay + 0j) and a zero at (1 + 0j).
    SAMPLE pole = F2S(0.99f);
    SAMPLE xn1 = state[0];
    SAMPLE yn1 = state[1];
    for (uint16_t i = 0; i < AMY_BLOCK_SIZE; ++i) {
        SAMPLE w = buf[i] - xn1;
        xn1 = buf[i];
        buf[i] = w + FILT_MUL_SS(pole, yn1);
        yn1 = buf[i];
    }
    state[0] = xn1;
    state[1] = yn1;
    AMY_PROFILE_STOP(HPF_BUF)

}

// fx_lowcut: keep a bus's chorus, echo and reverb out of its low end.  Each
// of them adds its output onto the bus (delay.c), so `buf` after them minus
// `dry` before them is what they contributed, one feeding the next included.
// That difference is high-passed and put back on `dry`: below the cutoff the
// bus is the dry signal, and what the effects generate down there themselves
// (chorus sidebands, feedback build-up, rounding DC) goes with the rest.
//
// The filter is two first-order sections in series, y = g*(x - x1) + p*y1 with g = (1 + p) / 2:
// 12 dB/octave, 3 dB down at `hz`.  Each has its zero exactly at DC and amplifies its own
// rounding noise by 1/(1-p) only; a direct-form biquad with both poles this close to 1 squares
// that.  With c = 1 - p and d = x - x1 the same section is y = y1 + d - c*(y1 + d/2): one
// multiply, by the small c, instead of two by coefficients close to 1.
//
// FX_LOWCUT_MUL(v, c, shift) is v * c:
//  - float builds: a plain multiply.
//  - with a 32x32 -> 64 multiply: FILT_MULH, c held as c * 2^32 (it is below 0.5, so it fits), so
//    the product is just its high word: one instruction on the ESP32-S3 (mulsh).  SMUL64R where
//    that is not available (USE_ROUNDING_IN_SMUL64).  SMULR6's 12-bit operands cannot hold c.
//  - ARMv6-M (RP2040) has only MULS, 32x32 -> low 32, so an int64_t product is an __aeabi_lmul
//    call.  There c is a 15-bit mantissa and a shift, c = k * 2^-(16 + shift), and v * k >> 16
//    splits over v's signed high and unsigned low 16 bits as EQ_MULH does: two MULS, and still
//    the floor of v * k * 2^-(16 + shift), with c held to 15 significant bits at any cutoff.
//    That needs k < 2^15, i.e. c < 0.5.  AMY_FX_LOWCUT_MUL32 selects this on any host, to check it.
// c < 0.5 holds because config_fx_lowcut clamps the cutoff to an eighth of the sample rate.
// FX_LOWCUT_GAIN(v, g) is v * g for the crossfade gain g, 0..1 as a SAMPLE.
#if !defined(AMY_USE_FIXEDPOINT)
#define FX_LOWCUT_MUL(v, c, shift) ((v) * (c))
#define FX_LOWCUT_GAIN(v, g) ((v) * (g))
#elif defined(AMY_HAS_MUL64) && !defined(AMY_FX_LOWCUT_MUL32)
#ifdef FILT_HAS_MULH
#define FX_LOWCUT_MULH_COEF
#define FX_LOWCUT_MUL(v, c, shift) FILT_MULH(v, c)
#else
#define FX_LOWCUT_MUL(v, c, shift) SMUL64R(v, c)
#endif
#define FX_LOWCUT_GAIN(v, g) SMUL64R(v, g)
#else
#define FX_LOWCUT_SPLIT_COEF
#define FX_LOWCUT_MULH16(v, k) (((v) >> 16) * (k) + ((((v) & 0xffff) * (k)) >> 16))
#define FX_LOWCUT_MUL(v, c, shift) (FX_LOWCUT_MULH16(v, c) >> (shift))
// The gain as Q15 (2^15 still fits the split's low half).
#define FX_LOWCUT_GAIN(v, g) (FX_LOWCUT_MULH16(v, (g) >> (S_FRAC_BITS - 15)) << 1)
#endif
// One sample through both sections: x in, y1b out; d is scratch.
#define FX_LOWCUT_STEP(x) do { \
        SAMPLE d = (x) - x1a; \
        x1a = (x); \
        y1a += d - FX_LOWCUT_MUL(y1a + SHIFTR(d, 1), coef, shift); \
        d = y1a - x1b; \
        x1b = y1a; \
        y1b += d - FX_LOWCUT_MUL(y1b + SHIFTR(d, 1), coef, shift); \
    } while (0)
// Switching the cut off, or back on before that has finished, crossfades between the cut and the
// uncut effects over this many blocks (a quarter second), so it does not click.
#define FX_LOWCUT_FADE (AMY_SAMPLE_RATE / AMY_BLOCK_SIZE / 4)

void fx_lowcut_set(fx_lowcut_state_t *lc, float hz) {
    if (hz > 0) {
        if (lc->fade == 0) {
            // From off: a cleared high-pass passes its input, so it starts without a step.
            memset(lc->state, 0, sizeof(lc->state));
            lc->fade = FX_LOWCUT_FADE;
        }
        // Two sections are 3 dB down at hz when each one's (prewarped) corner is sqrt(sqrt(2) - 1) of it.
        // A running cut keeps its state when moved.
        float t = 0.6435943f * tanf((float)M_PI * hz / AMY_SAMPLE_RATE);
        float c = 2.0f * t / (1.0f + t);   // 1 - pole, below 0.5
        lc->coef_shift = 0;
#if defined(FX_LOWCUT_SPLIT_COEF)
        float k = c * 65536.0f;
        while (k < 16384.0f && lc->coef_shift < 30) { k *= 2.0f; ++lc->coef_shift; }
        lc->coef = (SAMPLE)lrintf(MIN(k, 32767.0f));
#elif defined(FX_LOWCUT_MULH_COEF)
        lc->coef = (SAMPLE)lrintf(MIN(c, 0.49999997f) * 4294967296.0f);
#else
        lc->coef = F2S(c);
#endif
    }
    lc->hz = hz;
}

AMY_IRAM_ATTR void bus_fx_lowcut(SAMPLE *buf, const SAMPLE *dry, fx_lowcut_state_t *lc) {
    const SAMPLE coef = lc->coef;
    const uint8_t shift = lc->coef_shift;
    (void)shift;
    // `open` is the share of the uncut effects: 0 with the cut on, and on its way while `fade` is.
    uint16_t target = lc->hz > 0 ? FX_LOWCUT_FADE : 0;
    SAMPLE open_step = F2S(1.0f / (FX_LOWCUT_FADE * AMY_BLOCK_SIZE));
    SAMPLE open_start = (FX_LOWCUT_FADE - lc->fade) * AMY_BLOCK_SIZE * open_step;
    if (lc->fade < target) open_step = -open_step;
    for (int chan = 0; chan < AMY_NCHANS; ++chan) {
        SAMPLE *b = buf + chan * AMY_BLOCK_SIZE;
        const SAMPLE *dr = dry + chan * AMY_BLOCK_SIZE;
        SAMPLE x1a = lc->state[chan][0][0], y1a = lc->state[chan][0][1];
        SAMPLE x1b = lc->state[chan][1][0], y1b = lc->state[chan][1][1];
        if (lc->fade == target) {
            // The cut is simply on: the usual case.
            for (uint16_t i = 0; i < AMY_BLOCK_SIZE; ++i) {
                SAMPLE x = b[i] - dr[i];
                FX_LOWCUT_STEP(x);
                b[i] = dr[i] + y1b;
            }
        } else {
            SAMPLE open = open_start;
            for (uint16_t i = 0; i < AMY_BLOCK_SIZE; ++i) {
                SAMPLE x = b[i] - dr[i];
                FX_LOWCUT_STEP(x);
                b[i] = dr[i] + y1b + FX_LOWCUT_GAIN(x - y1b, open);
                open += open_step;
            }
        }
        lc->state[chan][0][0] = x1a;
        lc->state[chan][0][1] = y1a;
        lc->state[chan][1][0] = x1b;
        lc->state[chan][1][1] = y1b;
    }
    if (lc->fade < target) lc->fade++;
    else if (lc->fade > target) lc->fade--;
}

void check_overflow(SAMPLE* block, int osc, char *msg) {
    // Search for overflow in a sample buffer as an unusually large sample-to-sample delta.
#ifdef AMY_DEBUG
    SAMPLE last = block[0];
    SAMPLE max = 0;
    SAMPLE maxdiff = 0;
    int len = AMY_BLOCK_SIZE;
    while (len--) {
        SAMPLE val = *block++;
        SAMPLE diff = val - last;
        if (diff < 0)  diff = -diff;
        if (diff > maxdiff) maxdiff = diff;
        last = val;
        if (val < 0)  val = -val;
        if (val > max)  max = val;
    }
    if (maxdiff > F2S(0.2f))
        fprintf(stderr, "Overflow at timeframe %.3f max=%.3f maxdiff=%.3f osc=%d msg=%s\n",
                (double)((float)(amy_global.total_blocks*AMY_BLOCK_SIZE) / AMY_SAMPLE_RATE),
                (double)S2F(max), (double)S2F(maxdiff), osc, msg);

#endif // AMY_DEBUG
}

SAMPLE block_norm(SAMPLE* block, int len, int bits) {
    AMY_PROFILE_START(BLOCK_NORM)

    SAMPLE max_val = 0;
    if (bits >= 0) {
        // do this even if bits == 0 to ensure max_val is set.
        while(len--) {
            *block = SHIFTL(*block, bits);
            if (*block > 0) {
                if (*block > max_val)
                    max_val = *block;
            } else {
                if (-*block > max_val)
                    max_val = -*block;
            }
            ++block;
        }
    } else {
        // bits is negative - right-shift.
        bits = -bits;
        while(len--) {
            *block = SHIFTR(*block, bits);
            if (*block > 0) {
                if (*block > max_val)
                    max_val = *block;
            } else {
                if (-*block > max_val)
                    max_val = -*block;
            }
            ++block;
        }
    }
    AMY_PROFILE_STOP(BLOCK_NORM)
    return max_val;
}

SAMPLE block_denorm(SAMPLE* block, int len, int bits) {
    return block_norm(block, len, -bits);
}

AMY_IRAM_ATTR SAMPLE filter_process(SAMPLE * block, uint16_t osc, SAMPLE max_val) {

    SAMPLE coeffs[5];

    SAMPLE filtmax = scan_max(synth[osc]->filter_delay, 2 * FILT_NUM_DELAYS);
    if (max_val == 0 && filtmax == 0) return 0;

    AMY_PROFILE_START(FILTER_PROCESS)

    AMY_PROFILE_START(FILTER_PROCESS_STAGE0)

    float ratio = freq_of_logfreq(msynth[osc]->filter_logfreq)/(float)AMY_SAMPLE_RATE;
    if(ratio < LOWEST_RATIO) ratio = LOWEST_RATIO;
    if(synth[osc]->filter_type==FILTER_PHASER) {
        // Not a biquad: dedicated allpass-chain runner, no coeffs[5], no BFP wrapper.
        float f = ratio;
        if (f > 0.45f) f = 0.45f;
        // Each stage is -90 degrees at f, centering the middle notch there.
        float t = sin2pi(f / 2) / cos2pi(f / 2);   // tan(pi*f)
        float a = (t - 1.0f) / (t + 1.0f);
        // Regeneration from the resonance param: Q 0.51..8.0 -> fb 0..0.85.
        float fb = 0.85f * (msynth[osc]->resonance - 0.51f) / (8.0f - 0.51f);
        if (fb < 0.0f) fb = 0.0f;
        if (fb > 0.85f) fb = 0.85f;
        AMY_PROFILE_STOP(FILTER_PROCESS_STAGE0)
        AMY_PROFILE_START(FILTER_PROCESS_STAGE1)
        dsps_phaser_f32_ansi(block, AMY_BLOCK_SIZE, F2S(a), F2S(fb), synth[osc]->filter_delay);
        AMY_PROFILE_STOP(FILTER_PROCESS_STAGE1)
        AMY_PROFILE_STOP(FILTER_PROCESS)
        // Post-filter max_val is a hint on this path (see split_fb below); the
        // mix of two unity-gain paths keeps the incoming bound representative.
        return max_val;
    }
    if(synth[osc]->filter_type==FILTER_LPF || synth[osc]->filter_type==FILTER_LPF24)
        dsps_biquad_gen_lpf_f32(coeffs, ratio, msynth[osc]->resonance);
    else if(synth[osc]->filter_type==FILTER_BPF)
        dsps_biquad_gen_bpf_f32(coeffs, ratio, msynth[osc]->resonance);
    else if(synth[osc]->filter_type==FILTER_HPF)
        dsps_biquad_gen_hpf_f32(coeffs, ratio, msynth[osc]->resonance);
    else if(synth[osc]->filter_type==FILTER_NOTCH)
        dsps_biquad_gen_notch_f32(coeffs, ratio, msynth[osc]->resonance);
    else {
        fprintf(stderr, "Unrecognized filter type %d\n", synth[osc]->filter_type);
        return 0;
    }
    AMY_PROFILE_STOP(FILTER_PROCESS_STAGE0)

#ifdef NOTDEF
    printf("FlPr t=%.3f f=%.3f q=%.3f %.3f %.3f %.3f %.3f %.3f ST %.6f %.6f %.6f %.6f %.6f %.6f %.6f %.6f B %.6f %.6f %.6f %.6f\n",
           amy_global.total_blocks*AMY_BLOCK_SIZE / (float)AMY_SAMPLE_RATE,
           ratio * AMY_SAMPLE_RATE, msynth[osc]->resonance, 
           S2F(coeffs[0]), S2F(coeffs[1]), S2F(coeffs[2]), S2F(coeffs[3]), S2F(coeffs[4]),
           S2F(synth[osc]->filter_delay[0]), 
           S2F(synth[osc]->filter_delay[1]), 
           S2F(synth[osc]->filter_delay[2]), 
           S2F(synth[osc]->filter_delay[3]),
           S2F(synth[osc]->filter_delay[4]), 
           S2F(synth[osc]->filter_delay[5]), 
           S2F(synth[osc]->filter_delay[6]),
           S2F(synth[osc]->filter_delay[7]),
           S2F(block[0]), S2F(block[1]), S2F(block[2]), S2F(block[3])
           );
#endif

    AMY_PROFILE_START(FILTER_PROCESS_STAGE1)
    //SAMPLE max_val = scan_max(block, AMY_BLOCK_SIZE);
    // Also have to consider the filter state.
#ifdef USE_BLOCK_FLOATING_POINT
    int filtnormbits = synth[osc]->last_filt_norm_bits + headroom(filtmax);
#define HEADROOM_BITS 6
#define STATE_HEADROOM_BITS 2
    int normbits = MIN(MAX(0, headroom(max_val) - HEADROOM_BITS), MAX(0, filtnormbits - STATE_HEADROOM_BITS));
    normbits = MIN(normbits, synth[osc]->last_filt_norm_bits + 1);  // Increase at most one bit per block.
    normbits = MIN(8, normbits);  // Without this, I get a weird sign flip at the end of TestLFO - intermediate overflow?
#endif
    //printf("time %f max_val %f filtmax %f lastfiltnormbits %d filtnormbits %d normbits %d\n", amy_global.total_blocks*AMY_BLOCK_SIZE / (float)AMY_SAMPLE_RATE, S2F(max_val), S2F(filtmax), synth[osc]->last_filt_norm_bits, filtnormbits, normbits);
    if(synth[osc]->filter_type==FILTER_LPF24) {
        // 24 dB/oct by running the same filter twice.
        max_val = dsps_biquad_f32_ansi_split_fb_twice_fixedzeros(block, block, AMY_BLOCK_SIZE, coeffs, synth[osc]->filter_delay, max_val);
        //} else if(synth[osc]->filter_type==FILTER_LPF) {
        // Optimized block-floating point 12 dB/oct LPF
        //max_val = dsps_biquad_f32_ansi_split_fb_once(block, block, AMY_BLOCK_SIZE, coeffs, synth[osc]->filter_delay, max_val);
    } else {
#ifdef USE_BLOCK_FLOATING_POINT
        block_norm(synth[osc]->filter_delay, 2 * FILT_NUM_DELAYS, normbits - synth[osc]->last_filt_norm_bits);
        block_norm(block, AMY_BLOCK_SIZE, normbits);
#endif
        dsps_biquad_f32_ansi_split_fb(block, block, AMY_BLOCK_SIZE, coeffs, synth[osc]->filter_delay);
#ifdef USE_BLOCK_FLOATING_POINT
        max_val = block_denorm(block, AMY_BLOCK_SIZE, normbits);
        synth[osc]->last_filt_norm_bits = normbits;
#endif
    }
    //dsps_biquad_f32_ansi_commuted(block, block, AMY_BLOCK_SIZE, coeffs, synth[osc]->filter_delay);
    //block_denorm(synth[osc]->filter_delay, 2 * FILT_NUM_DELAYS, normbits);
    // Final high-pass to remove residual DC offset from sub-fundamental LPF.  (Not needed now source waveforms are zero-mean).
    AMY_PROFILE_STOP(FILTER_PROCESS_STAGE1)
    AMY_PROFILE_STOP(FILTER_PROCESS)
#ifdef NOTDEF
    printf("FlP2 t=%.3f f=%.3f q=%.3f %.3f %.3f %.3f %.3f %.3f ST %.6f %.6f %.6f %.6f %.6f %.6f %.6f %.6f B %.6f %.6f %.6f %.6f\n",
           amy_global.total_blocks*AMY_BLOCK_SIZE / (float)AMY_SAMPLE_RATE,
           ratio * AMY_SAMPLE_RATE, msynth[osc]->resonance, 
           S2F(coeffs[0]), S2F(coeffs[1]), S2F(coeffs[2]), S2F(coeffs[3]), S2F(coeffs[4]),
           S2F(synth[osc]->filter_delay[0]), 
           S2F(synth[osc]->filter_delay[1]), 
           S2F(synth[osc]->filter_delay[2]), 
           S2F(synth[osc]->filter_delay[3]),
           S2F(synth[osc]->filter_delay[4]), 
           S2F(synth[osc]->filter_delay[5]), 
           S2F(synth[osc]->filter_delay[6]),
           S2F(synth[osc]->filter_delay[7]),
           S2F(block[0]), S2F(block[1]), S2F(block[2]), S2F(block[3])
           );
#endif
    return max_val;
}


void reset_filter(uint16_t osc) {
    // Reset all the filter state to zero.
    // The LPF has typically accumulated a large DC offset, so you have to reset both
    // the LPF *and* the dc-blocking HPF at the same time.
    for(int i = 0; i < 2 * FILT_NUM_DELAYS; ++i) synth[osc]->filter_delay[i] = 0;
    synth[osc]->last_filt_norm_bits = 0;
}


void reset_parametric(uint16_t bus) {
    SAMPLE ***eq_delay = amy_global.bus[bus]->eq.eq_delay;
    for (int c = 0; c < AMY_NCHANS; ++c) {
        for (int b = 0; b < 3; ++b) {
            for (int d = 0; d < FILT_NUM_DELAYS; ++d) {
                eq_delay[c][b][d] = 0;
            }
        }
    }
}


// DIST_CRUSH's wet path is DC-blocked (pole at DIST_HPF_POLE, zero at 1,
// corner at DIST_HPF_HZ): the sample-and-hold folds partials near multiples
// of AMY_SAMPLE_RATE/rate down to sub-audio DC swings, and nothing downstream
// removes DC.  The corner sits below the lowest musical fundamental, so only
// the fold-down goes, not the audible grit.
#define DIST_HPF_HZ 10.0f
#define DIST_HPF_POLE (1.0f - 2 * (float)M_PI * DIST_HPF_HZ / AMY_SAMPLE_RATE)

// One stage per pass, so every loop body stays call-free and keeps the
// Xtensa zero-overhead-loop form.  Each pass crossfades against its own
// input by the shared mix; passes return the abs max of what they wrote
// (folding can amplify a quiet input, so the pre-distortion max must not
// be reused).

static AMY_IRAM_ATTR SAMPLE dist_pass_clip(SAMPLE *block, uint16_t len,
                                           SAMPLE drive, SAMPLE mix, SAMPLE dry) {
    SAMPLE max_out = 0;
    for (uint16_t i = 0; i < len; ++i) {
        SAMPLE x = block[i];
        SAMPLE v = SMULR6(x, drive);
        if (v > F2S(1.0f)) v = F2S(1.0f);
        if (v < F2S(-1.0f)) v = F2S(-1.0f);
        // Cubic soft knee y = v - v^3/3: unity small-signal gain, 2/3 at the rails.
        SAMPLE y = MUL4_SS(v, F2S(1.0f) - MUL4_SS(MUL4_SS(v, v), F2S(0.33333334f)));
        y = MUL4_SS(dry, x) + MUL4_SS(mix, y);
        block[i] = y;
        if (y < 0) y = -y;
        if (y > max_out) max_out = y;
    }
    return max_out;
}

static AMY_IRAM_ATTR SAMPLE dist_pass_fold(SAMPLE *block, uint16_t len,
                                           SAMPLE drive, SAMPLE mix, SAMPLE dry) {
    SAMPLE max_out = 0;
    for (uint16_t i = 0; i < len; ++i) {
        SAMPLE x = block[i];
        SAMPLE v = SMULR6(x, drive);
        // Triangle wavefolder: y = 1 - |((v + 1) mod 4) - 2|, identity on [-1, 1].
        SAMPLE y;
#ifdef AMY_USE_FIXEDPOINT
        // AND is a nonnegative mod-4 in two's complement.
        SAMPLE fold = (v + F2S(1.0f)) & ((4 << S_FRAC_BITS) - 1);
        y = fold - F2S(2.0f);
        if (y < 0) y = -y;
        y = F2S(1.0f) - y;
#else
        SAMPLE fold = v + 1.0f;
        fold -= 4.0f * floorf(fold * 0.25f);
        y = 1.0f - fabsf(fold - 2.0f);
#endif
        y = MUL4_SS(dry, x) + MUL4_SS(mix, y);
        block[i] = y;
        if (y < 0) y = -y;
        if (y > max_out) max_out = y;
    }
    return max_out;
}

static AMY_IRAM_ATTR SAMPLE dist_pass_crush(SAMPLE *block, uint16_t len,
                                            SAMPLE drive, SAMPLE mix, SAMPLE dry,
                                            const dist_config_t *cfg, dist_state_t *st) {
    SAMPLE max_out = 0;
    // Bit-depth + sample-rate reduction.
    SAMPLE hold = st->hold;
    uint16_t count = st->hold_count;
    uint16_t rate = cfg->rate;
    int bits = cfg->bits;
    // Quantize to `bits` magnitude bits, rounding to nearest: truncation
    // is a half-step DC offset that the echo feedback loop integrates.
#ifdef AMY_USE_FIXEDPOINT
    SAMPLE qmask = (SAMPLE)~0;
    SAMPLE qhalf = 0;
    if (bits <= S_FRAC_BITS) {
        qmask = ~((1 << (S_FRAC_BITS + 1 - bits)) - 1);
        qhalf = 1 << (S_FRAC_BITS - bits);   // half a quantization step
    }
#else
    float qscale = 0;  // 0 = no quantization
    float qinv = 0;
    if (bits <= 23) {
        qscale = (float)(1 << (bits - 1));
        qinv = 1.0f / qscale;
    }
#endif
    // DC blocker, wet path only, so mix still crossfades to bit-exact
    // dry.  Only `yn1` is carried: x[n] - x[n-1] is nonzero only at a
    // capture (that is when the held value moves).  Impulse response l1
    // norm is 2, keeping the wet term inside MUL4_SS's range.
    SAMPLE pole = F2S(DIST_HPF_POLE);
    SAMPLE yn1 = st->hpf_yn1;
    for (uint16_t i = 0; i < len; ++i) {
        SAMPLE x = block[i];
        // Advance the pole, then let a capture inject the step:
        // y[n] = pole * y[n-1] + (hold[n] - hold[n-1]).
        yn1 = FILT_MUL_SS(pole, yn1);
        if (count == 0) {
            SAMPLE v = SMULR6(x, drive);
            // Saturate before quantizing: keeps hold on the CLIP/FOLD
            // level scale and the wet term inside MUL4_SS's [-16, 16).
            if (v > F2S(1.0f)) v = F2S(1.0f);
            if (v < F2S(-1.0f)) v = F2S(-1.0f);
#ifdef AMY_USE_FIXEDPOINT
            v = (v + qhalf) & qmask;
#else
            if (qscale != 0)  v = floorf(v * qscale + 0.5f) * qinv;
#endif
            yn1 += v - hold;
            hold = v;
            count = rate;
        }
        --count;
        SAMPLE y = MUL4_SS(dry, x) + MUL4_SS(mix, yn1);
        block[i] = y;
        if (y < 0) y = -y;
        if (y > max_out) max_out = y;
    }
    st->hold = hold;
    st->hold_count = count;
    st->hpf_yn1 = yn1;
    return max_out;
}

// Distortion over one channel of `len` samples, in place.  Scope-agnostic:
// `cfg` and `st` are the caller's, so the same shaper serves the per-osc
// timbral stage and a chained-osc head shaping a whole voice.  `st` carries
// DIST_CRUSH's sample-and-hold and DC blocker, so every independent signal path
// needs its own (channels included - sharing one across a stereo pair smears
// them).
// Enabled stages stack in a fixed clip -> fold -> crush order (shaping
// before lo-fi; the reverse order is reachable per voice by putting the
// crusher on a chain member and the clipper on its SILENT head).  Drive and
// mix are shared across the chain.  Params arrive range-clamped: bits and
// rate from play_delta(), drive and mix from the coef combine in
// hold_and_modify().  Pre-gain uses SMULR6: a SILENT-head chain sum runs
// several oscs' worth of full scale, so drive * x can pass MUL6A_SS's
// [-64, 64) product range and wrap sign; SMULR6 is exact on 64-bit-mul
// hardware, and its 32x32 fallback keeps [-128, 128).
AMY_IRAM_ATTR SAMPLE dist_block(SAMPLE * block, uint16_t len,
                                const dist_config_t *cfg, dist_state_t *st) {
    AMY_PROFILE_START(DIST_PROCESS)
    SAMPLE drive = F2S(cfg->drive);
    SAMPLE mix = F2S(cfg->mix);
    SAMPLE dry = F2S(1.0f) - mix;
    SAMPLE max_out = 0;
    if (cfg->stages & DIST_CLIP)
        max_out = dist_pass_clip(block, len, drive, mix, dry);
    if (cfg->stages & DIST_FOLD)
        max_out = dist_pass_fold(block, len, drive, mix, dry);
    if (cfg->stages & DIST_CRUSH)
        max_out = dist_pass_crush(block, len, drive, mix, dry, cfg, st);
    AMY_PROFILE_STOP(DIST_PROCESS)
    return max_out;
}

// Per-osc entry point: the osc owns both its config and its hold state.
AMY_IRAM_ATTR SAMPLE dist_process(SAMPLE * block, uint16_t osc) {
    // Stages, bits and rate are authored on the osc; drive and mix are
    // combined from their coef vectors once per block in hold_and_modify.
    // Composing the config here rather than storing one keeps modulated
    // state in msynth, where the rest of the per-block values live.
    // Only called with synth[osc]->dist set (and stages nonzero).
    osc_dist_t *dist = synth[osc]->dist;
    const dist_config_t cfg = {
        .stages = dist->stages,
        .drive = msynth[osc]->dist_drive,
        .bits = dist->bits,
        .rate = dist->rate,
        .mix = msynth[osc]->dist_mix,
    };
    return dist_block(block, AMY_BLOCK_SIZE, &cfg, &dist->state);
}

// Wrap guard: the bus sum is unbounded, and SMULR6's 32x32 fallback caps the
// drive product at [-128, 128), so pre-clamp to 8x full scale - the edge of
// the mixdown's usable range anyway.
#ifdef AMY_USE_FIXEDPOINT
#define DIST_BUS_MAX (F2S(8.0f) - 1)   // one LSB inside the fallback's domain
#else
#define DIST_BUS_MAX F2S(8.0f)
#endif

// Per-bus entry point, first in the bus FX chain so echo/reverb take clean
// tails of the shaped signal; per-channel state per dist_block's contract.
AMY_IRAM_ATTR void dist_process_bus(uint16_t bus, SAMPLE *busbuf) {
    for (uint16_t c = 0; c < AMY_NCHANS; ++c) {
        SAMPLE *block = busbuf + c * AMY_BLOCK_SIZE;
        for (uint16_t i = 0; i < AMY_BLOCK_SIZE; ++i) {
            if (block[i] > DIST_BUS_MAX) block[i] = DIST_BUS_MAX;
            if (block[i] < -DIST_BUS_MAX) block[i] = -DIST_BUS_MAX;
        }
        dist_block(block, AMY_BLOCK_SIZE, &amy_global.bus[bus]->dist,
                   &amy_global.bus[bus]->dist_state[c]);
    }
}

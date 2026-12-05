// amy_fixedpoint.h - common definitions for fixed-point arithmetic.

// We use 3 fixed-point formats:
//  - Lookup tables are stored as int16_t, using s.15 (one sign bit, then 15 bits expressing the fractional part, for [-1.0, 1.0) range).
//  - Oscillator phases and increments are stored as int32_t using s.31 (since these implicitly cannot exceed 1.0)
//  - Samples and other arguments are stored as int32_t using s8.23 (23 fractional bits, range [-256.0, 256.0) to permit headroom.
// s.15 conforms to ANSI "_Fract" type, s.31 to "long _Fract", and s8.23 to "long _Accum"
// (see https://www.open-std.org/jtc1/sc22/wg14/www/docs/n1169.pdf).

// Fixed point multiply is accomplished by standard integer multiply followed by a right-shift to re-center the decimal point.
// In general, (w.x) * (y.z) will yeild a (w+y).(x+z) result, which will need to be shifted right by, for instance z bits to
// regain a *.x representation.  For example, multiplying two s8.23 values, using an int32 x int32 -> int64 multiplication,
// would give a s16.46 result, which would need to be right-shifted by 23 bits to realign the "decimal point" to be left of the
// 23rd bit.
//
// In this example, even after the shift, we'd still have potentially 16 significant bits above the point, which might not
// fit in the 8 bits for the integral part of s8.23 (depending on the actual values of the original factors).  And if the multiply
// is actuall int32 x int32 -> int32 (a common case), that overflow can happen during the multiply itself.
//
// The overall right-shift needed to realign the point can be applied either before or after the multiplication as long as the total
// number of bits is achieved, where the total shift is the sum of the shifts to each input factor and the output result.  Applying
// shifts to a factor before the multiply discards that many bits of resolution (the bits at the bottom that are shifted out before
// calculation); applying it after multiplication limits the range of the result (since that many of the top bits will be
// uninformative/sign extension).  In general, then, we want to apply enough shifts to the factors to avoid overflow in the multiply,
// but otherwise as few as possible.

// By limiting ourselves to the 32x32 -> 32 hardware multiplier in the RP2040, we have to decide which parameters to shift.
// Without knowing anything about the input values, we should shift down the bits on the operands, so the result will not overflow
// and will be correctly aligned on output.  This means discarding lots of input bits, however, which could be harmful if we are
// multiplying a large and a small value: right-shifting the small value will lose resolution, and after multiplying by the large
// value, that lost resolution could again become significant.

// Without assumptions, we apply the right-shift to the operands before multiplication, so the result needs no further adjustment:
// mul_kk(a, b) = ((a >> 12) * (b >> 11)
// If, however, we assume the result of the product is not going to exceed some value, we can reserve some of the right-shift for
// the result, preserving more bits for the input.  For instance, if we assume an s8.23 result has its magnitude bounded by 16
// (4 bits left of the point), we could do
// mul_kk(a, b) = ((a >> 10) * (b >> 9)) >> 4.
// If we further assume that a is large but b is always less than 1, we can prefer to shift it down less, e.g.
// mul_kk(a, b) = ((a >> 12) * (b >> 7)) >> 4
// If we know that a and b are smaller than 1 (15 bits each), the result must also be less than 1, so we can sign-extend the
// top 8 bits:
// mul_kk(a, b) = ((a >> 8) * (b >> 7)) >> 8

// In general, then, the multiply operation has three parameters:
//  - max value of result -> number of right-shift bits applied to result
//  - resolution sensitivity of first factor -> right-shift applied before mult
//  - resolution sensitivity of second factor -> right-shift applied to it before mult
// These parameters are in fact constrained since the total number of right-shifts must match the needed alignment.
// We can directly parameterize these as:
// accum mulN_kAkB(x, y) { return ( (x >> A) * (y >> B) ) >> N; }
// where N + A + B must equal the number of fraction bits (23).

// How best to express these?
//  - we can define a range, e.g. -16 to 16, dictating the number of bits applied after multiplication, and thus the
//    remaining number of bits that need to be applied to the operands.
//  - we can define a "sensitive" arg, meaning we discard fewer bits for that arg.  But that makes the other arg less sensitive.

// ROUNDING: If we use integer multiplication, then shift down the result to realign, we are effectively truncating the bit
// representation.  For positive numbers, this is rounding down: both (6 >> 1) and (7 >> 1) give 3.  For negative values,
// this is actually rounding towards negative infinity: In 8 bits, -6 is 0xfa; sign-extended shift right is 0xfd or -3,
// but -7 is 0xf9 and its sign-extended shift right is 0xfc or -4.
//
// This systematic bias can cause problems, particularly in feedback systems (like IIR filter).  We can restore conventional
// rounding by adding 1 to the value just before the final right-shift: ((6 + 1) >> 1) is 3, but ((7 + 1) >> 1) is 4.
// (-6 + 1) >> 1 = -3 and (-7 + 1) >> 1 = -4.  When the final right-shift is by k bits, we should add (1 << (k - 1))
// immediately before the shift to achieve rounding. But this adds several instructions to each multiply, so we only
// do it for the multplies used in digital filtering, where failure to round can cause issues.


#ifndef AMY_USE_FIXEDPOINT

//#warning "floating point calc"
#define ARITH "float"

#define GENFXP float
#define LUTSAMPLE int16_t
#define PHASOR float
#define SAMPLE float

#define S2P(s) (s)
#define P2S(p) (p)
#define L2S(l) ((l) / 32768.0f)
#define S2L(s) ((int)floorf(s * 32768.0f))
#define S2F(s) (s)
#define F2S(f) (f)
#define G2F(g) (g)
#define F2G(f) (f)
#define P2F(p) (p)
// Wrap into [0, 1).  Not-finite input (inf from wire junk) gives 0 rather than a
// NaN phase, which never recovers and whose (int) LUT index is INT_MIN on x86;
// so does the 1.0 that rounding makes of a tiny negative f.
static inline float amy_f2p(float f) {
    float p = f - floorf(f);
    return (p >= 0.0f && p < 1.0f) ? p : 0.0f;
}
#define F2P(f) amy_f2p(f)

#define AMY_I2S(i, b) ((i) / (float)(1 << (b)))
// Integer part of s interpreted as a proportion of a b-bit table.
#define INT_OF_S(s, b) ((int)floorf((s) * (float)(1 << (b))))
#define S_FRAC_OF_S(s, b) ((s) * (1 << (b)) - floorf((s) * (1 << (b))))

#define MUL0_SS(a, b) ((a) * (b))
#define MUL1_SS(a, b) ((a) * (b))
#define MUL4_SS(a, b) ((a) * (b))
#define MUL5A_SS(a, b) ((a) * (b))
#define MUL6A_SS(a, b) ((a) * (b))
#define MUL8_SS(a, b) ((a) * (b))
#define MUL8F_SS(a, b) ((a) * (b))
#define MUL4E_SS(a, b) ((a) * (b))
#define MUL4_SP_S(a, b) ((a) * (b))
#define SMULR6(a, b) ((a) * (b))
#define SMULR7(a, b) ((a) * (b))

#define SHIFTR(s, b) ((s) * exp2f(-(b)))
#define SHIFTL(s, b) ((s) * exp2f(b))

#define INT_OF_P(p, b) (((int)floorf((p) * (float)(1 << (b))) + (1 << (b))) % (1 <<(b)))
#define I2P(i, b) ((i) / (float)(1 << (b)))

#define S_FRAC_OF_P(p, b) ((p) * (1 << (b)) - floorf((p) * (1 << (b))))
#define P_WRAPPED_SUM(p, i) ((p) + (i) - floorf((p) + (i)))

#else

//#warning "FIXED point calc"
#define ARITH "FIXED"

typedef int16_t s_15;    //  s.15 LUT sample
typedef int32_t s_31;    //  s.31 phasor
typedef int32_t s8_23;  //  s8.23 sample
typedef int32_t s16_15; // s16.15 general

#define LUTSAMPLE s_15
#define PHASOR s_31
#define SAMPLE s8_23
#define GENFXP s16_15 // "65536 Hz should be enough for anyone?" -- dpwe

#define L_FRAC_BITS 15
#define P_FRAC_BITS 31
#define S_FRAC_BITS 23
#define G_FRAC_BITS 15

// Convert a SAMPLE to a PHASOR
#define S2P(s) ((s) << (P_FRAC_BITS - S_FRAC_BITS))
// Convert a PHASOR to a SAMPLE
#define P2S(p) ((p) >> (P_FRAC_BITS - S_FRAC_BITS))
// Convert a LUTSAMPLE (s.15) to a SAMPLE (s8.23)
#define L2S(l) (((int32_t)(l)) << (S_FRAC_BITS - L_FRAC_BITS))
// L is also the format used in the final output.
#define S2L(s) ((s) >> (S_FRAC_BITS - L_FRAC_BITS))  // s >> 8
// Scale an integer into a SAMPLE, where integer is a numerator and 2**B is denominator.
#define AMY_I2S(I, B) ((I) << (S_FRAC_BITS - (B)))
// Regard SAMPLE as index into B-bit table, return integer (floor) index, strip sign bit.
#define INT_OF_S(S, B) (int32_t)(S >> (S_FRAC_BITS - B))
// Fractonal part of SAMPLE within a B bit table, returns a SAMPLE.
// Add 1 to B shift-up and cast to uint32_t to strip sign bit, pad a zero sign bit on way down.
#define S_FRAC_OF_S(S, B) (((S) & ((1 << (S_FRAC_BITS - (B))) - 1)) << (B))

// Convert between SAMPLE and float

#define S2F_orig(s) ((float)(s) / (float)(1 << S_FRAC_BITS))
#define F2S_orig(f) (SAMPLE)((f) * (float)(1 << S_FRAC_BITS))


// Non-FPU S2F/F2S
// Define the union
typedef union {
    float f;
    uint32_t u;
} float_cast;

static inline float S2F_nofpu(SAMPLE s) {
    if (s == 0) return 0.0f;

    // 1. Extract and handle the sign
    uint32_t sign = (s < 0) ? 0x80000000 : 0x00000000;
    uint32_t abs_val = (s < 0) ? -s : s;

    // 2. Count leading zeros to find the exponent
    // __builtin_clz finds the position of the first set bit
    int leading_zeros = __builtin_clz(abs_val);
    int shift = leading_zeros - 8;

    // 3. Align mantissa and calculate biased exponent
    uint32_t mantissa;
    int32_t biased_exponent = 127 - shift;

    if (shift >= 0) {
        mantissa = (abs_val << shift) & 0x007FFFFF;
    } else {
        mantissa = (abs_val >> (-shift)) & 0x007FFFFF;
    }

    // 4. Combine into final IEEE 754 bit pattern
    float_cast num;
    num.u = sign | (biased_exponent << 23) | mantissa;
    return num.f;
}

static inline SAMPLE F2S_nofpu(float f) {
    // 1. Interpret float bits as an unsigned 32-bit integer
    float_cast num;
    num.f = f;
    uint32_t bits = num.u;

    // 2. Extract sign, biased exponent, and mantissa
    uint32_t sign     = bits >> 31;
    int32_t  exponent = (int32_t)((bits >> 23) & 0xFF) - 127;
    uint32_t mantissa = bits & 0x7FFFFF;

    int32_t fixed_point;

    // 3. Handle special cases
    if (exponent == 128) {  // Can skip
        // Infinity or NaN -> Saturation to max/min limits
        return sign ? INT32_MIN : INT32_MAX;
    }

    // Segfault if you comment this out
    if (exponent < -23) {
        // Underflow: number is too small to represent in Q8.23
        return 0;
    }

    // 4. Restore the implicit leading 1 bit for normalized numbers
    // For denormalized numbers (exponent == -127), the leading bit is 0
    uint32_t value = (exponent == -127) ? mantissa : (mantissa | 0x800000);

    // 5. Align the binary point to the 23rd fractional position
    // Since the float mantissa inherently occupies the lower 23 bits,
    // an exponent of 0 requires exactly 0 shifting.
    if (exponent >= 0) {
        // Ensure shifting left won't overflow the 32-bit boundary safely (can skip)
        if (exponent > 7) return sign ? INT32_MIN : INT32_MAX; // Overflow protection
        fixed_point = (int32_t)(value << exponent);
    } else {
        fixed_point = (int32_t)(value >> (-exponent));
    }

    // 6. Apply two's complement if the sign bit was negative
    return sign ? -fixed_point : fixed_point;
}
// _orig is faster than _nofpu on ESP32 "make speedtest" (4352 vs 4245 us for 6 Juno 1's).
#define F2S(f) F2S_orig(f)
#define S2F(s) S2F_orig(s)

// Convert between GENFXP and float
#define G2F(s) ((float)(s) / (float)(1 << G_FRAC_BITS))
#define F2G(f) (GENFXP)((f) * (float)(1 << G_FRAC_BITS))

// Convert between PHASOR and float
// 1 << P_FRAC_BITS is 1 << 31 which actually flips to (-2^31).
// So make the constant one less and do the last power of 2 in float.
#define P2F(s) ((float)(s) / (2.0f * (float)(1 << (P_FRAC_BITS - 1))))
#define F2P(f) ((PHASOR)((f) * 2.0f * (float)(1 << (P_FRAC_BITS - 1))))

// Fixed-point multiply routines

#if !defined(__ARM_ARCH_6M__)  // Should cover cortex-M0, cortex-M0-plus (including RP2040), cortex-M1 - the only processors we're likely to encounter that don't have 32x32 -> 64
// 64 x 64 -> 64 is fast on ESP32-S3
// Also use MUL64 for non-MCU builds
#define AMY_HAS_MUL64
#endif

// When ee have only 32x32 -> 32, we have to worry about preserving resolution.
#define FXMUL_TEMPLATE(a, b, a_bitloss, b_bitloss, reqd_bitloss) ((((a) >> a_bitloss) * ((b) >> b_bitloss)) >> (reqd_bitloss - a_bitloss - b_bitloss))

#ifdef AMY_HAS_MUL64
static inline SAMPLE SMUL64R(SAMPLE a, SAMPLE b) {
#if 0 && defined(__XTENSA__) && defined(CONFIG_IDF_TARGET_ESP32S3)
    // To my surprise, this minimal LX7-optimized version is slower than the int64_t C version on ESP32-S3 (speedtest of 3029 us vs. 2495us (2721us with rounding)).

    // Multiply two s8.23 fixed-point numbers, result also s8.23.
    // Uses Xtensa LX7 MUL32 (mull/mulsh) + SRC funnel shift.
    int32_t result, lo, hi;

    __asm__ volatile (
        "mull    %[lo], %[a], %[b]     \n\t"   // lo = low 32 bits of a*b
        "mulsh   %[hi], %[a], %[b]     \n\t"   // hi = high 32 bits (signed) of a*b
        "ssai    23                    \n\t"   // SAR = 23
        "src     %[res], %[hi], %[lo]  \n\t"   // res = ({hi:lo} >> SAR)[31:0]
        : [res] "=&r" (result), [lo] "=&r" (lo), [hi] "=&r" (hi)
        : [a] "r" (a), [b] "r" (b)
          /* : "sar" */
    );

    return result;
#endif
#ifdef USE_ROUNDING_IN_SMUL64
    return (SAMPLE)((((int64_t)a * (int64_t)b) + (1 << (S_FRAC_BITS - 1))) >> S_FRAC_BITS);
#else
    // Rounding is not critical with so much resolution....
    return (SAMPLE)((((int64_t)a * (int64_t)b)) >> S_FRAC_BITS);
#endif
}

// All the different (rounded) mults are just SMUL64R
//#define MUL0_SS(a, b) SMUL64R(a, b)
//#define MUL4_SS(a, b) SMUL64R(a, b)
//#define MUL5A_SS(a, b) SMUL64R(a, b)
//#define MUL6A_SS(a, b) SMUL64R(a, b)
//#define MUL8_SS(a, b) SMUL64R(a, b)
//#define MUL8F_SS(a, b) SMUL64R(a, b)
//#define MUL4E_SS(a, b) SMUL64R(a, b)
//#define MUL4_SP_S(a, b) SMUL64R(a, b)
#define SMULR6(a, b) SMUL64R(a, b)
#define SMULR7(a, b) SMUL64R(a, b)

#else  // !AMY_HAS_MUL64
static inline SAMPLE SMULR6(SAMPLE a, SAMPLE b) {
    // s8.23 fixed-point multiplication with rounding, 1 zero on output (-128..128)
    SAMPLE r = 1 + ((a + (1 << 10)) >> 11) * ((b + (1 << 10)) >> 11);
    return r >> 1;
}

static inline SAMPLE SMULR7(SAMPLE a, SAMPLE b) {
    // Rounding on input and output; 3 zeros on output (so output is limited to -32.0 .. 32.0).
    SAMPLE r = 4 + ((a + (1 << 9)) >> 10) * ((b + (1 << 9)) >> 10);
    return r >> 3;
}
#endif
// from https://colab.research.google.com/drive/1_uQto5WSVMiSPHQ34cHbCC6qkF614EoN#scrollTo=73JbLFhg44QG


// Multiply two SAMPLE values when the result will always be [-1.0, 1.0).
#define MUL0_SS(a, b) FXMUL_TEMPLATE(a, b, 8, 7, S_FRAC_BITS)  // 8+7 = 15, so additional 8 bits shift right on output to make 23 req'd total.

// Multiply two SAMPLE values when the result will always be [-2.0, 2.0).
#define MUL1_SS(a, b) FXMUL_TEMPLATE(a, b, 9, 7, S_FRAC_BITS)  // 9+7 = 16, so result is >>1, leaving 1 bit integer part.

// Multiply two SAMPLE values when the result will always be [-16.0, 16.0).
#define MUL4_SS(a, b)  FXMUL_TEMPLATE(a, b, 10, 9, S_FRAC_BITS)  // 10+9 = 19, so result is >>4, leaving 4 bits integer part.

// Multiply two SAMPLE values when the result will always be [-64.0, 64.0).
// Assume first arg is an unscaled sample and second is an amplitude which can be much larger.
// This is the one used in the interpolating LUT oscillators for (sample, amp)
#define MUL6A_SS(a, b)  FXMUL_TEMPLATE(a, b, 8, 13, S_FRAC_BITS)  // 8+13 = 21, so result is >>2, leaving 6 bits integer part.
// Output in [-32, 32), more resolution kept for first arg (sample) than 2nd (scale)
#define MUL5A_SS(a, b)  FXMUL_TEMPLATE(a, b, 9, 11, S_FRAC_BITS)  // 9+11 = 20, so result is >>3, leaving 5 bits integer part.

// Multiply two SAMPLE values and allow result to occupy full [-256, 256) range
#define MUL8_SS(a, b)  FXMUL_TEMPLATE(a, b, 12, 11, S_FRAC_BITS)  // 12+11 = 23, so no more shift on result.

// Shifts
#define SHIFTR(s, b) ((s) >> (b))
#define SHIFTL(s, b) ((s) << (b))

// Regard PHASOR as index into B-bit table, return integer (floor) index, strip sign bit.
#define INT_OF_P(P, B) (int32_t)((((uint32_t)((P) << 1)) >> (P_FRAC_BITS + 1 - (B))))
// Scale an integer into a phasor, where integer is index into a B-bit table.
#define I2P(I, B) ((I) << (P_FRAC_BITS - (B)))

// Fractonal part of phasor within B bits, returns a SAMPLE.
// Add 1 to B shift-up and cast to uint32_t to strip sign bit, pad a zero sign bit on way down.
#define S_FRAC_OF_P(P, B) (int32_t)(((uint32_t)(((P) << ((B) + 1)))) >> (1 + P_FRAC_BITS - S_FRAC_BITS))
// Increment phasor but wrap at +1.0
#define P_WRAPPED_SUM(P, I) (int32_t)(((uint32_t)((((uint32_t)(P)) + ((uint32_t)(I))) << (32 - P_FRAC_BITS))) >> (32 - P_FRAC_BITS))

#endif // AMY_USED_FIXEDPOINT

// Fixed-point lookup table structure (copied from e.g. sine_lutset_fxpt.h).
#ifndef LUTENTRY_FXPT_DEFINED
#define LUTENTRY_FXPT_DEFINED
typedef struct {
    const int16_t *table;
    int table_size;
    int log_2_table_size;
    int highest_harmonic;
    float scale_factor;
} lut_entry_fxpt;
#endif // LUTENTRY_FXPT_DEFINED

#define LUT lut_entry_fxpt


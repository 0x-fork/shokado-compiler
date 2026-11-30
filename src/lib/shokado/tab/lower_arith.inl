// SKD(first, last, want, bits, rewrite, pattern)
#ifndef SKD
#define SKD(...)
#endif

#define OP(name, ...) \
	{ SKD_LOWER_NODE_OP, SKD_IR_##name, 0.0 }, __VA_ARGS__, { SKD_LOWER_NODE_END, 0, 0.0 }
#define A           { SKD_LOWER_NODE_ARG, 0, 0.0 }
#define B           { SKD_LOWER_NODE_ARG, 1, 0.0 }
#define C           { SKD_LOWER_NODE_ARG, 2, 0.0 }
#define F(real)     { SKD_LOWER_NODE_CONSTANT, 0, (real) }
#define SPLAT(real) { SKD_LOWER_NODE_SPLAT, 0, (real) }
#define NONE        { SKD_LOWER_NODE_END, 0, 0.0 }
#define LANE(name, ...) \
	{ SKD_LOWER_NODE_LANE, SKD_IR_##name, 0.0 }, __VA_ARGS__, { SKD_LOWER_NODE_END, 0, 0.0 }
#define FIRST(name, ...) \
	{ SKD_LOWER_NODE_FIRST, SKD_IR_##name, 0.0 }, __VA_ARGS__, { SKD_LOWER_NODE_END, 0, 0.0 }
#define DOT(a, b)   { SKD_LOWER_NODE_DOT, 0, 0.0 }, a, b, { SKD_LOWER_NODE_END, 0, 0.0 }
#define TEST(name, ...) \
	{ SKD_LOWER_NODE_TEST, SKD_IR_##name, 0.0 }, __VA_ARGS__, { SKD_LOWER_NODE_END, 0, 0.0 }
#define LANE_TEST(name, ...) \
	{ SKD_LOWER_NODE_LANE_TEST, SKD_IR_##name, 0.0 }, __VA_ARGS__, { SKD_LOWER_NODE_END, 0, 0.0 }
#define CAST(name, arg) \
	{ SKD_LOWER_NODE_CAST, SKD_IR_##name, 0.0 }, arg, { SKD_LOWER_NODE_END, 0, 0.0 }

SKD(IDOT,            IDOT,            IDOT,        SKD_LOWER_ANY, idot,        NONE)
SKD(IPOWI_VIRT,      FPOWI_VIRT,      POWI,        SKD_LOWER_ANY, powi,        NONE)
SKD(ISFINITE,        ISNORMAL,        CLASSIFY,    SKD_LOWER_ANY, classify,    NONE)
SKD(ANY,             ALL,             REDUCE,      SKD_LOWER_ANY, reduce,      NONE)
SKD(FCLAMP,          FCLAMP,          CLAMP,       SKD_LOWER_ANY, pattern,     OP(FMIN, OP(FMAX, A, B), C))
SKD(UCLAMP,          UCLAMP,          CLAMP,       SKD_LOWER_ANY, pattern,     OP(UMIN, OP(UMAX, A, B), C))
SKD(ICLAMP,          ICLAMP,          CLAMP,       SKD_LOWER_ANY, pattern,     OP(IMIN, OP(IMAX, A, B), C))
SKD(FSIGN,           FSIGN,           SIGN,        SKD_LOWER_ANY, sign,        NONE)
SKD(ISIGN,           ISIGN,           ISIGN,       SKD_LOWER_ANY, sign,        NONE)
SKD(IABS,            IABS,            IABS,        SKD_LOWER_ANY, pattern,     OP(IMAX, A, OP(INEG, A)))
SKD(FPOW,            FPOW,            POW,         SKD_LOWER_ANY, pattern,     OP(FEXP2, OP(FMUL, OP(FLOG2, A), B)))
SKD(FEXP,            FEXP,            EXP,         SKD_LOWER_ANY, pattern,     OP(FEXP2, OP(FMUL, A, F(SKD_LOWER_LOG2E))))
SKD(FLDEXP,          FLDEXP,          LDEXP,       SKD_LOWER_ANY, pattern,     OP(FMUL, A, OP(FEXP2, CAST(CONVERT, B))))
SKD(FLENGTH,         FLENGTH,         LENGTH,      SKD_LOWER_ANY, length,      NONE)
SKD(FNORMALIZE,      FNORMALIZE,      NORMALIZE,   SKD_LOWER_ANY, pattern,     OP(FMUL, A, LANE(FRSQRT, DOT(A, A))))
SKD(FCROSS,          FCROSS,          CROSS,       SKD_LOWER_ANY, cross,       NONE)
SKD(FSMOOTHSTEP,     FSMOOTHSTEP,     SMOOTHSTEP,  SKD_LOWER_ANY, smoothstep,  NONE)
SKD(FREFLECT,        FREFLECT,        REFLECT,     SKD_LOWER_ANY, pattern,     OP(FSUB, A, OP(FMUL, B, LANE(FMUL, DOT(B, A), F(2.0)))))
SKD(FDIST,           FDIST,           DISTANCE,    SKD_LOWER_ANY, pattern,     OP(FLENGTH, FIRST(FSUB, A, B)))
SKD(FFACEFORWARD,    FFACEFORWARD,    FACEFORWARD, SKD_LOWER_ANY, pattern,     OP(SELECT, LANE_TEST(FLT, DOT(B, C), F(0.0)), A, OP(FNEG, A)))
SKD(FREFRACT,        FREFRACT,        REFRACT,     SKD_LOWER_ANY, refract,     NONE)
SKD(MFDET,           MFDET,           DETERMINANT, SKD_LOWER_ANY, determinant, NONE)
SKD(MFINV,           MFINV,           INVERSE,     SKD_LOWER_ANY, inverse,     NONE)
SKD(FMIX,            FMIX,            MIX,         SKD_LOWER_ANY, pattern,     OP(FADD, A, OP(FMUL, C, OP(FSUB, B, A))))
SKD(FSTEP,           FSTEP,           STEP,        SKD_LOWER_ANY, pattern,     OP(SELECT, TEST(FLT, B, A), SPLAT(0.0), SPLAT(1.0)))
SKD(IREM,            IREM,            IREM,        SKD_LOWER_ANY, pattern,     OP(ISUB, A, OP(IMUL, B, OP(IDIV, A, B))))
SKD(FREM,            FREM,            FREM,        SKD_LOWER_ANY, pattern,     OP(FSUB, A, OP(FMUL, B, OP(FTRUNC, OP(FDIV, A, B)))))
SKD(FRADIANS,        FRADIANS,        ANGLES,      SKD_LOWER_ANY, pattern,     OP(FMUL, A, SPLAT(SKD_LOWER_RADIAN)))
SKD(FDEGREES,        FDEGREES,        ANGLES,      SKD_LOWER_ANY, pattern,     OP(FMUL, A, SPLAT(SKD_LOWER_DEGREE)))
SKD(FSATURATE,       FSATURATE,       SATURATE,    SKD_LOWER_ANY, pattern,     OP(FCLAMP, A, SPLAT(0.0), SPLAT(1.0)))
SKD(FLOG,            FLOG,            LOG,         SKD_LOWER_ANY, pattern,     OP(FMUL, OP(FLOG2, A), F(SKD_LOWER_LN2)))
SKD(FLOG10,          FLOG10,          DECIMAL,     SKD_LOWER_ANY, pattern,     OP(FMUL, OP(FLOG2, A), F(SKD_LOWER_LOG10_2)))
SKD(FATAN2,          FATAN2,          ATAN2,       SKD_LOWER_ANY, atan2,       NONE)
SKD(FASINH,          FATANH,          HYPERBOLIC,  SKD_LOWER_ANY, hyperbolic,  NONE)
SKD(FEXP10,          FEXP10,          DECIMAL,     SKD_LOWER_ANY, pattern,     OP(FEXP2, OP(FMUL, A, F(SKD_LOWER_LOG2_10))))
SKD(FSINPI,          FSINPI,          PI,          SKD_LOWER_ANY, pattern,     OP(FSIN, OP(FMUL, A, F(SKD_LOWER_PI))))
SKD(FCOSPI,          FCOSPI,          PI,          SKD_LOWER_ANY, pattern,     OP(FCOS, OP(FMUL, A, F(SKD_LOWER_PI))))
SKD(FTANPI,          FTANPI,          PI,          SKD_LOWER_ANY, pattern,     OP(FTAN, OP(FMUL, A, F(SKD_LOWER_PI))))
SKD(FSINCOS,         FSINCOS,         SINCOS,      SKD_LOWER_ANY, sincos,      NONE)
SKD(FNEXTAFTER,      FNEXTAFTER,      NEXTAFTER,   SKD_LOWER_ANY, nextafter,   NONE)
SKD(FILOGB,          FILOGB,          ILOGB,       SKD_LOWER_ANY, ilogb,       NONE)
SKD(FMODF,           FMODF,           MODF,        SKD_LOWER_ANY, modf,        NONE)
SKD(FFREXP,          FFREXP,          FREXP,       SKD_LOWER_ANY, frexp,       NONE)
SKD(FMIN3,           FMIN3,           NANS,        SKD_LOWER_ANY, nans,        NONE)
SKD(FMAX3,           FMAX3,           NANS,        SKD_LOWER_ANY, nans,        NONE)
SKD(FMED3,           FMED3,           NANS,        SKD_LOWER_ANY, nans,        NONE)
SKD(IMIN3,           FMED3,           TRINARY,     SKD_LOWER_ANY, trinary,     NONE)
SKD(IMIN3,           FMED3,           NARROW,      8 | 16,        trinary,     NONE)
SKD(BCOUNT,          BREV,            WIDTHS,      8 | 16,        widths,      NONE)
SKD(BFI,             UBFE,            WIDTHS,      8 | 16,        bitfields,   NONE)
SKD(BFI,             UBFE,            WIDTHS,      64,            bitfields64, NONE)
SKD(IADDC,           ISUBB,           UNSIGNED,    SKD_LOWER_ANY, unsigned,    NONE)
SKD(ICLZ,            ICTZ,            UNSIGNED,    SKD_LOWER_ANY, unsigned,    NONE)
SKD(ICLZ,            ICTZ,            ZEROS,       8 | 16,        widths,      NONE)
SKD(ICLZ,            ICLZ,            LEADING,     32,            zeros,       NONE)
SKD(ICLZ,            ICLZ,            LEADING64,   64,            zeros,       NONE)
SKD(ICLZ,            ICLZ,            REVERSED,    32 | 64,       pattern,     OP(ICTZ, OP(BREV, A)))
SKD(ICTZ,            ICTZ,            TRAILING,    32,            zeros,       NONE)
SKD(ICTZ,            ICTZ,            TRAILING64,  64,            zeros,       NONE)
SKD(ILSB,            ILSB,            FINDLSB,     SKD_LOWER_ANY, findbits,    NONE)
SKD(IMSB,            UMSB,            FINDMSB,     SKD_LOWER_ANY, findbits,    NONE)
SKD(IROTATE,         IROTATE,         ROTATE,      SKD_LOWER_ANY, rotate,      NONE)
SKD(IADDSAT,         USUBSAT,         SATURATING,  SKD_LOWER_ANY, saturating,  NONE)
SKD(IMADSAT,         UMADSAT,         MADSAT,      SKD_LOWER_ANY, saturating,  NONE)
SKD(IABSDIFF,        UABSDIFF,        ABSDIFF,     SKD_LOWER_ANY, absdiff,     NONE)
SKD(IHADD,           URHADD,          HALVING,     SKD_LOWER_ANY, halving,     NONE)
SKD(IADDSAT,         USUBSAT,         NARROW,      8,             saturating,  NONE)
SKD(IABSDIFF,        UABSDIFF,        NARROW,      8,             absdiff,     NONE)
SKD(IHADD,           URHADD,          NARROW,      8,             halving,     NONE)
SKD(IMULHI,          UMADHI,          MULHI,       SKD_LOWER_ANY, mulhi,       NONE)
SKD(IMUL24,          UMAD24,          MUL24,       SKD_LOWER_ANY, mad,         NONE)
SKD(IMAD,            IMAD,            MAD,         SKD_LOWER_ANY, mad,         NONE)
SKD(DPDXFINE,        DPDXFINE,        FINENESS,    SKD_LOWER_ANY, pattern,     OP(DPDX, A))
SKD(DPDYFINE,        DPDYFINE,        FINENESS,    SKD_LOWER_ANY, pattern,     OP(DPDY, A))
SKD(DPDXCOARSE,      DPDXCOARSE,      FINENESS,    SKD_LOWER_ANY, pattern,     OP(DPDX, A))
SKD(DPDYCOARSE,      DPDYCOARSE,      FINENESS,    SKD_LOWER_ANY, pattern,     OP(DPDY, A))
SKD(FWIDTHFINE,      FWIDTHFINE,      FINENESS,    SKD_LOWER_ANY, pattern,     OP(FWIDTH, A))
SKD(FWIDTHCOARSE,    FWIDTHCOARSE,    FINENESS,    SKD_LOWER_ANY, pattern,     OP(FWIDTH, A))
SKD(FWIDTHFINE,      FWIDTHFINE,      FWIDTH,      SKD_LOWER_ANY, pattern,     OP(FADD, OP(FABS, OP(DPDXFINE, A)), OP(FABS, OP(DPDYFINE, A))))
SKD(FWIDTHCOARSE,    FWIDTHCOARSE,    FWIDTH,      SKD_LOWER_ANY, pattern,     OP(FADD, OP(FABS, OP(DPDXCOARSE, A)), OP(FABS, OP(DPDYCOARSE, A))))
SKD(FWIDTH,          FWIDTH,          FWIDTH,      SKD_LOWER_ANY, pattern,     OP(FADD, OP(FABS, OP(DPDX, A)), OP(FABS, OP(DPDY, A))))
SKD(PACKSNORM4X8,    PACKUNORM2X16,   NORMS,       SKD_LOWER_ANY, pack,        NONE)
SKD(UNPACKSNORM4X8,  UNPACKUNORM2X16, NORMS,       SKD_LOWER_ANY, unpack,      NONE)
SKD(PACKUNORM10A2,   PACKUNORM10A2,   PACKS,       SKD_LOWER_ANY, pack,        NONE)
SKD(PACKSNORM10A2,   PACKSNORM10A2,   SNORMS,      SKD_LOWER_ANY, pack,        NONE)
SKD(PACKUNORM565,    PACKUNORM565,    PACKS,       SKD_LOWER_ANY, pack,        NONE)
SKD(PACKSRGB4X8,     PACKSRGB4X8,     PACKS,       SKD_LOWER_ANY, srgb_pack,   NONE)
SKD(UNPACKUNORM10A2, UNPACKUNORM10A2, PACKS,       SKD_LOWER_ANY, unpack,      NONE)
SKD(UNPACKSNORM10A2, UNPACKSNORM10A2, SNORMS,      SKD_LOWER_ANY, unpack,      NONE)
SKD(UNPACKUNORM565,  UNPACKUNORM565,  PACKS,       SKD_LOWER_ANY, unpack,      NONE)
SKD(UNPACKSRGB4X8,   UNPACKSRGB4X8,   PACKS,       SKD_LOWER_ANY, srgb_unpack, NONE)
SKD(PACK8,           PACKCLAMPS8,     PACK8,       SKD_LOWER_ANY, pack8,       NONE)
SKD(UNPACKU8,        UNPACKS8,        PACK8,       SKD_LOWER_ANY, unpack8,     NONE)
SKD(PACKHALF,        UNPACKHALF,      HALF,        SKD_LOWER_ANY, half,        NONE)
SKD(PACKHALF,        UNPACKHALF,      HALFBITS,    SKD_LOWER_ANY, halfbits,    NONE)
SKD(PACKHALF2X16,    PACKHALF2X16,    HALFBITS,    SKD_LOWER_ANY, halfbits,    NONE)
SKD(UNPACKHALF2X16,  UNPACKHALF2X16,  HALFBITS,    SKD_LOWER_ANY, halfbits,    NONE)
SKD(PACKHALF2X16,    PACKHALF2X16,    HALVES,      SKD_LOWER_ANY, halves,      NONE)
SKD(UNPACKHALF2X16,  UNPACKHALF2X16,  HALVES,      SKD_LOWER_ANY, halves,      NONE)
SKD(DOT4ADDI8,       DOT4ADDU8,       DOTS,        SKD_LOWER_ANY, dots,        NONE)
SKD(FDOT2ADD,        FDOT2ADD,        HALFDOT,     SKD_LOWER_ANY, dots,        NONE)
SKD(MSAD,            MSAD,            MSAD,        SKD_LOWER_ANY, msad,        NONE)

SKD(NURI,            NURI,            NURI,        SKD_LOWER_ANY, operand,     NONE)
#undef CAST
#undef LANE_TEST
#undef TEST
#undef DOT
#undef FIRST
#undef LANE
#undef NONE
#undef SPLAT
#undef F
#undef C
#undef B
#undef A
#undef OP
#undef SKD

// SKD(search, replace, fast)
#ifndef SKD
#define SKD(...)
#endif

#define IF(test, name, ...) \
	{ SKD_RULE_OP, SKD_RULE_TEST_##test, SKD_IR_##name, 0.0, 0 }, __VA_ARGS__, \
	{ SKD_RULE_END, SKD_RULE_TEST_NONE, 0, 0.0, 0 }
#define OP(name, ...) IF(NONE, name, __VA_ARGS__)
#define LET(var, ...) { SKD_RULE_LET, SKD_RULE_TEST_NONE, (var), 0.0, 0 }, __VA_ARGS__
#define IS(test, var) { SKD_RULE_VAR, SKD_RULE_TEST_##test, (var), 0.0, 0 }
#define A IS(NONE, 0)
#define B IS(NONE, 1)
#define C IS(NONE, 2)
#define D IS(NONE, 3)
#define N(bits) { SKD_RULE_INT, SKD_RULE_TEST_NONE, 0, 0.0, (SKDUint64)(bits) }
#define F(real) { SKD_RULE_REAL, SKD_RULE_TEST_NONE, 0, (real), 0 }
#define B2F(a) IF(B2F, SELECT, a, F(1.0), F(0.0))
#define INEXACT      SKD_IR_FAST_ALLOWREASSOC
#define CONTRACT     SKD_IR_FAST_ALLOWCONTRACT
#define NONANS       SKD_IR_FAST_NONANS
#define NOINFS       SKD_IR_FAST_NOINFS
#define NOSIGNEDZERO SKD_IR_FAST_NOSIGNEDZERO
#define FLIP(x, y, fast) \
	SKD(OP(LNOT, IF(ONCE, x, A, B)), OP(y, A, B), fast) \
	SKD(OP(LNOT, IF(ONCE, y, A, B)), OP(x, A, B), fast)
#define NUMBERS(x, y) \
	SKD(OP(LNOT, IF(ONCE, x, IS(NUMBER, 0), IS(NUMBER, 1))), OP(y, A, B), 0) \
	SKD(OP(LNOT, IF(ONCE, y, IS(NUMBER, 0), IS(NUMBER, 1))), OP(x, A, B), 0)
#define SPLIT(op) \
	SKD(OP(op, A, OP(SELECT, B, IS(CONSTANT, 2), IS(CONSTANT, 3))), \
		OP(SELECT, B, OP(op, A, C), OP(op, A, D)), 0)
#define CHOOSE(op) \
	SKD(OP(op, IS(CONSTANT, 0), OP(SELECT, B, IS(CONSTANT, 2), IS(CONSTANT, 3))), \
		OP(SELECT, B, OP(op, A, C), OP(op, A, D)), 0) \
	SKD(OP(op, OP(SELECT, B, IS(CONSTANT, 2), IS(CONSTANT, 3)), IS(CONSTANT, 0)), \
		OP(SELECT, B, OP(op, C, A), OP(op, D, A)), 0)
#define PICK(test, first, second, fast) \
	SKD(OP(SELECT, OP(test, A, B), A, B), OP(first, A, B), fast) \
	SKD(OP(SELECT, OP(test, A, B), B, A), OP(second, A, B), fast)
#define SELF(yes, no, fast) SKD(OP(yes, A, A), N(1), fast) SKD(OP(no, A, A), N(0), fast)
#define IDEM(op) SKD(OP(op, A, A), A, 0) SKD(OP(op, A, LET(1, OP(op, A, C))), B, 0)
#define ABSORB(x, y) SKD(OP(x, A, OP(y, A, B)), A, 0) SKD(OP(y, A, OP(x, A, B)), A, 0)

SKD(OP(FMUL, OP(FSIGN, A), OP(FFLOOR, OP(FADD, OP(FABS, A), F(0.5)))), OP(FTRUNC, OP(FADD, A, OP(FMUL, OP(FSIGN, A), F(0.5)))), 0)
SKD(OP(FNEG, OP(FNEG, A)),                                             OP(FCANONICALIZE, A), 0)
SKD(OP(INEG, OP(INEG, A)),                                             A, 0)
SKD(OP(FABS, OP(FNEG, A)),                                             OP(FABS, A), 0)
SKD(OP(FABS, LET(1, IF(U2F, CONVERT, A))),                             B, 0)
SKD(OP(IABS, OP(IABS, A)),                                             OP(IABS, A), 0)
SKD(OP(IABS, OP(INEG, A)),                                             OP(IABS, A), 0)
SKD(IF(NSZ, FADD, A, F(0.0)),                                          OP(FCANONICALIZE, A), 0)
SKD(OP(FADD, A, F(-0.0)),                                              OP(FCANONICALIZE, A), 0)
SKD(OP(FCANONICALIZE, IS(CANONICAL, 0)),                               A, 0)
SKD(OP(FADD, B2F(A), F(0.0)),                                          B2F(A), 0)
SKD(OP(IADD, A, N(0)),                                                 A, 0)
SKD(OP(FADD, OP(FMUL, A, B), OP(FMUL, A, C)),                          OP(FMUL, A, OP(FADD, B, C)), INEXACT)
SKD(OP(IADD, OP(IMUL, A, B), OP(IMUL, A, C)),                          OP(IMUL, A, OP(IADD, B, C)), 0)
SKD(OP(IADD, OP(ISHL, B, A), OP(ISHL, C, A)),                          OP(ISHL, OP(IADD, B, C), A), 0)
SKD(OP(BAND, LET(3, OP(BAND, A, B)), IF(ONCE, BAND, A, C)),            OP(BAND, D, C), 0)
SKD(OP(BOR, LET(3, OP(BOR, A, B)), IF(ONCE, BOR, A, C)),               OP(BOR, D, C), 0)
SKD(OP(BAND, IF(ONCE, BOR, A, B), IF(ONCE, BOR, A, C)),                OP(BOR, A, OP(BAND, B, C)), 0)
SKD(OP(BOR, IF(ONCE, BAND, A, B), IF(ONCE, BAND, A, C)),               OP(BAND, A, OP(BOR, B, C)), 0)
SKD(OP(BOR, OP(BAND, A, B), LET(3, OP(BOR, A, C))),                    D, 0) // (a & b) | (a | c) -> ((a & b) | a) | c -> a | c
SKD(OP(BAND, LET(3, OP(BAND, A, B)), OP(BOR, A, C)),                   D, 0) // (a & b) & (a | c) -> b & (a & (a | c)) -> b & a
SKD(OP(ISUB, A, N(0)),                                                 A, 0)
SKD(OP(ISUB, A, A),                                                    N(0), 0)
SKD(OP(ISUB, N(0), A),                                                 OP(INEG, A), 0)
SKD(OP(IMUL, A, N(1)),                                                 A, 0)
SKD(OP(IMUL, A, N(0)),                                                 N(0), 0)
SKD(OP(IMUL, A, N(-1)),                                                OP(INEG, A), 0)
SKD(OP(IDIV, A, N(1)),                                                 A, 0)
SKD(OP(UDIV, A, N(1)),                                                 A, 0)
SKD(OP(IDIV, A, N(-1)),                                                OP(INEG, A), 0)
SKD(OP(IREM, A, N(1)),                                                 N(0), 0)
SKD(OP(UREM, A, N(1)),                                                 N(0), 0)
SKD(OP(IREM, A, N(-1)),                                                N(0), 0)
SPLIT(IDIV)
SPLIT(UDIV)
SPLIT(IREM)
SPLIT(UREM)
CHOOSE(IEQ) CHOOSE(FEQ) CHOOSE(BEQ) CHOOSE(INE) CHOOSE(FNE) CHOOSE(BNE)
CHOOSE(ILT) CHOOSE(ULT) CHOOSE(FLT) CHOOSE(ILEQ) CHOOSE(ULEQ) CHOOSE(FLEQ)
CHOOSE(IGT) CHOOSE(UGT) CHOOSE(FGT) CHOOSE(IGEQ) CHOOSE(UGEQ) CHOOSE(FGEQ)
SKD(OP(BAND, A, A),                                                    A, 0)
SKD(OP(BAND, A, N(-1)),                                                A, 0)
SKD(OP(BAND, A, N(0)),                                                 N(0), 0)
SKD(OP(BAND, A, OP(BNOT, A)),                                          N(0), 0)
SKD(OP(BAND, A, OP(BOR, A, B)),                                        A, 0)
SKD(OP(BAND, IF(ONCE, BNOT, A), IF(ONCE, BNOT, B)),                    OP(BNOT, OP(BOR, A, B)), 0)
SKD(OP(BOR, A, A),                                                     A, 0)
SKD(OP(BOR, A, N(0)),                                                  A, 0)
SKD(OP(BOR, A, N(-1)),                                                 N(-1), 0)
SKD(OP(BOR, A, OP(BNOT, A)),                                           N(-1), 0)
SKD(OP(BOR, A, OP(BAND, A, B)),                                        A, 0)
SKD(OP(BOR, IF(ONCE, BNOT, A), IF(ONCE, BNOT, B)),                     OP(BNOT, OP(BAND, A, B)), 0)
SKD(OP(BXOR, A, N(0)),                                                 A, 0)
SKD(OP(BXOR, A, A),                                                    N(0), 0)
SKD(OP(BXOR, A, OP(BNOT, A)),                                          N(-1), 0)
SKD(OP(BXOR, A, N(-1)),                                                OP(BNOT, A), 0)
SKD(OP(BXOR, OP(BNOT, A), OP(BNOT, B)),                                OP(BXOR, A, B), 0)
SKD(OP(ISHL, A, N(0)),                                                 A, 0)
SKD(OP(ISHR, A, N(0)),                                                 A, 0)
SKD(OP(USHR, A, N(0)),                                                 A, 0)
SKD(OP(ISHL, N(0), A),                                                 N(0), 0)
SKD(OP(ISHR, N(0), A),                                                 N(0), 0)
SKD(OP(USHR, N(0), A),                                                 N(0), 0)
SKD(OP(ISHR, N(-1), A),                                                N(-1), 0)
SKD(OP(LAND, A, A),                                                    A, 0)
SKD(OP(LAND, OP(FEQ, A, B), OP(FNE, A, B)),                            N(0), 0)
SKD(OP(LAND, OP(FLT, A, B), OP(FLT, B, A)),                            N(0), 0)
SKD(OP(LAND, OP(IEQ, A, B), OP(INE, A, B)),                            N(0), 0)
SKD(OP(LAND, OP(BEQ, A, B), OP(BNE, A, B)),                            N(0), 0)
SKD(OP(LAND, OP(ILT, A, B), OP(ILT, B, A)),                            N(0), 0)
SKD(OP(LAND, OP(ULT, A, B), OP(ULT, B, A)),                            N(0), 0)
SKD(OP(BEQ, A, OP(LNOT, A)),                                           N(0), 0)
SKD(OP(BNE, A, OP(LNOT, A)),                                           N(1), 0)
SKD(OP(LOR, A, A),                                                     A, 0)
SKD(OP(LAND, IF(ONCE, LNOT, A), IF(ONCE, LNOT, B)),                    OP(LNOT, OP(LOR, A, B)), 0)
SKD(OP(LOR, IF(ONCE, LNOT, A), IF(ONCE, LNOT, B)),                     OP(LNOT, OP(LAND, A, B)), 0)
SKD(OP(FABS, LET(1, OP(FABS, A))),                                     B, 0)
SKD(OP(FSIGN, LET(1, OP(FSIGN, A))),                                   B, 0)
SKD(OP(FFLOOR, LET(1, OP(FFLOOR, A))),                                 B, 0)
SKD(OP(FFLOOR, LET(1, OP(FTRUNC, A))),                                 B, 0)
SKD(OP(FTRUNC, LET(1, OP(FTRUNC, A))),                                 B, 0)
SKD(OP(FTRUNC, LET(1, OP(FFLOOR, A))),                                 B, 0)
SKD(OP(IADD, A, OP(INEG, B)),                                          OP(ISUB, A, B), 0)
SKD(OP(ISUB, A, OP(INEG, B)),                                          OP(IADD, A, B), 0)
SKD(OP(IMUL, OP(INEG, A), OP(INEG, B)),                                OP(IMUL, A, B), 0)
SKD(OP(FADD, A, OP(FNEG, B)),                                          OP(FSUB, A, B), 0)
SKD(OP(FSUB, A, OP(FNEG, B)),                                          OP(FADD, A, B), 0)
SKD(OP(FMUL, OP(FNEG, A), OP(FNEG, B)),                                OP(FMUL, A, B), 0)
SKD(OP(FDIV, OP(FNEG, A), OP(FNEG, B)),                                OP(FDIV, A, B), 0)
SKD(OP(FSUB, A, F(0.0)),                                               A, 0)
SKD(OP(FSUB, A, F(-0.0)),                                              A, NOSIGNEDZERO)
SKD(OP(FSUB, F(0.0), A),                                               OP(FNEG, A), NOSIGNEDZERO)
SKD(OP(FSUB, A, A),                                                    F(0.0), NONANS | NOINFS)
SKD(OP(FMUL, A, F(1.0)),                                               A, 0)
SKD(OP(FMUL, A, F(-1.0)),                                              OP(FNEG, A), 0)
SKD(OP(FNEG, IF(ONCE, FMUL, A, IS(CONSTANT, 1))),                      OP(FMUL, A, OP(FNEG, B)), 0)
SKD(OP(FMUL, A, F(0.0)),                                               F(0.0), NONANS | NOINFS | NOSIGNEDZERO)
SKD(OP(FDIV, A, F(1.0)),                                               A, 0)
SKD(OP(FDIV, A, F(-1.0)),                                              OP(FNEG, A), 0)
SKD(OP(FDIV, A, A),                                                    F(1.0), NONANS | NOINFS)
SKD(OP(BNOT, OP(BNOT, A)),                                             A, 0)
SKD(OP(LNOT, OP(LNOT, A)),                                             A, 0)
FLIP(IEQ, INE, 0)
FLIP(BEQ, BNE, 0)
FLIP(FEQ, FNE, 0)
FLIP(ILT, IGEQ, 0)
FLIP(ILEQ, IGT, 0)
FLIP(ULT, UGEQ, 0)
FLIP(ULEQ, UGT, 0)
FLIP(FLT, FGEQ, NONANS)
FLIP(FLEQ, FGT, NONANS)
NUMBERS(FLT, FGEQ)
NUMBERS(FLEQ, FGT)
SELF(IEQ, INE, 0)
SELF(BEQ, BNE, 0)
SELF(FEQ, FNE, NONANS)
SELF(ILEQ, ILT, 0)
SELF(IGEQ, IGT, 0)
SELF(ULEQ, ULT, 0)
SELF(UGEQ, UGT, 0)
SELF(FLEQ, FLT, NONANS)
SELF(FGEQ, FGT, NONANS)
SKD(OP(BEQ, A, N(1)),                                                  A, 0)
SKD(OP(BNE, A, N(0)),                                                  A, 0)
SKD(OP(SELECT, A, B, B),                                               B, 0)
SKD(OP(SELECT, OP(LNOT, A), B, C),                                     OP(SELECT, A, C, B), 0)
SKD(IF(BOOL, SELECT, A, N(1), N(0)),                                   A, 0)
PICK(ILT, IMIN, IMAX, 0)
PICK(ILEQ, IMIN, IMAX, 0)
PICK(IGT, IMAX, IMIN, 0)
PICK(IGEQ, IMAX, IMIN, 0)
PICK(ULT, UMIN, UMAX, 0)
PICK(ULEQ, UMIN, UMAX, 0)
PICK(UGT, UMAX, UMIN, 0)
PICK(UGEQ, UMAX, UMIN, 0)
PICK(FLT, FMIN, FMAX, NONANS | NOSIGNEDZERO)
PICK(FLEQ, FMIN, FMAX, NONANS | NOSIGNEDZERO)
PICK(FGT, FMAX, FMIN, NONANS | NOSIGNEDZERO)
PICK(FGEQ, FMAX, FMIN, NONANS | NOSIGNEDZERO)
IDEM(IMIN)
IDEM(IMAX)
ABSORB(IMIN, IMAX)
IDEM(UMIN)
IDEM(UMAX)
ABSORB(UMIN, UMAX)
IDEM(FMIN)
IDEM(FMAX)
SKD(OP(BFI, A, B, C, N(0)),                                            A, 0)
SKD(OP(BFI, A, B, N(0), IS(WIDTH, 2)),                                 B, 0)
SKD(OP(IBFE, A, N(0), IS(WIDTH, 1)),                                   A, 0)
SKD(OP(UBFE, A, N(0), IS(WIDTH, 1)),                                   A, 0)
SKD(OP(BFI, A, A, N(0), B),                                            A, 0)
SKD(OP(IBFE, A, B, N(0)),                                              N(0), 0)
SKD(OP(UBFE, A, B, N(0)),                                              N(0), 0)
SKD(OP(IBFE, N(0), A, B),                                              N(0), 0)
SKD(OP(UBFE, N(0), A, B),                                              N(0), 0)
SKD(OP(IBFE, N(-1), A, IS(NONZERO, 1)),                                N(-1), 0)
SKD(OP(UBFE, OP(BFI, A, B, C, D), C, D),                               OP(UBFE, B, N(0), D), 0)
SKD(OP(IBFE, OP(BFI, A, B, C, D), C, D),                               OP(IBFE, B, N(0), D), 0)
SKD(OP(BFI, A, OP(UBFE, A, B, C), B, C),                               A, 0)
SKD(OP(BFI, A, OP(IBFE, A, B, C), B, C),                               A, 0)
SKD(OP(ISNAN, A),                                                      N(0), NONANS)
SKD(OP(ISINF, A),                                                      N(0), NOINFS)
SKD(OP(ISFINITE, A),                                                   N(1), NONANS | NOINFS)
SKD(OP(ISFINITE, A),                                                   OP(LNOT, OP(ISINF, A)), NONANS)
SKD(OP(ISFINITE, A),                                                   OP(LNOT, OP(ISNAN, A)), NOINFS)
SKD(OP(FADD, IF(ONCE, FMUL, IS(SAME, 0), IS(SAME, 1)), IS(SAME, 2)),   OP(FMA, A, B, C), CONTRACT)
SKD(OP(FSUB, IF(ONCE, FMUL, IS(SAME, 0), IS(SAME, 1)), IS(SAME, 2)),   OP(FMA, A, B, OP(FNEG, C)), CONTRACT)
SKD(OP(FSUB, IS(SAME, 2), IF(ONCE, FMUL, IS(SAME, 0), IS(SAME, 1))),   OP(FMA, OP(FNEG, A), B, C), CONTRACT)
SKD(OP(SIMDSHUFFLE, A, IS(CONSTANT, 1)),                               OP(SIMDBROADCAST, A, B), 0)

#undef IF
#undef OP
#undef LET
#undef IS
#undef A
#undef B
#undef C
#undef D
#undef N
#undef F
#undef B2F
#undef INEXACT
#undef CONTRACT
#undef NONANS
#undef NOINFS
#undef NOSIGNEDZERO
#undef FLIP
#undef NUMBERS
#undef SPLIT
#undef CHOOSE
#undef PICK
#undef SELF
#undef IDEM
#undef ABSORB
#undef SKD

// SKD(name, kind, storage, computed, combine, over, source, invalidation)
#ifndef SKD
#define SKD(...)
#endif

SKD(GENERIC,            CLASSIFICATION, BIT,   SYNTHESIZED, OR,     ALL,     skd_type_is_param,           INTERN)
SKD(FUNCTIONS,          CLASSIFICATION, BIT,   LOCAL,       RULE,   NONE,    NONE,                        INTERN)
SKD(heap,               CLASSIFICATION, ID,    SYNTHESIZED, JOIN,   MEMBERS, NONE,                        INTERN)  // Heap of every handle: 1 resource, 2 sampler, 0 none or mixed
SKD(RUNTIME,            LAYOUT,         BIT,   SYNTHESIZED, OR,     LAST,    skd_type_unsized,            INTERN)
SKD(PADDED,             LAYOUT,         BIT,   SYNTHESIZED, LAYOUT, MEMBERS, NONE,                        INTERN)
SKD(depth,              LAYOUT,         COUNT, SYNTHESIZED, MAX,    ALL,     NONE,                        INTERN)  // Longest chain through parts and args, 1 for a leaf
SKD(size,               LAYOUT,         COUNT, SYNTHESIZED, LAYOUT, MEMBERS, NONE,                        INTERN)
SKD(align,              LAYOUT,         COUNT, SYNTHESIZED, LAYOUT, MEMBERS, NONE,                        INTERN)
SKD(natural,            LAYOUT,         COUNT, SYNTHESIZED, MAX,    MEMBERS, NONE,                        INTERN)  // Vectors as their size, of three as four, bools as a byte, aggregates as their most aligned member
SKD(offsets,            LAYOUT,         SLICE, SYNTHESIZED, LAYOUT, FIELDS,  NONE,                        INTERN)
SKD(lanes,              LAYOUT,         SLICE, SYNTHESIZED, SUM,    FIELDS,  NONE,                        INTERN)
SKD(leaves,             LAYOUT,         COUNT, SYNTHESIZED, SUM,    MEMBERS, NONE,                        INTERN)  // Scalar lanes and handles in a value, saturated
SKD(nodes,              LAYOUT,         COUNT, SYNTHESIZED, SUM,    MEMBERS, NONE,                        INTERN)  // Aggregates and lanes in a constant, saturated
SKD(innermost,          LAYOUT,         ID,    SYNTHESIZED, NONE,   MEMBERS, NONE,                        INTERN)
SKD(functions,          LAYOUT,         COUNT, LOCAL,       SUM,    NONE,    NONE,                        INTERN)
SKD(statics,            LAYOUT,         COUNT, LOCAL,       SUM,    NONE,    NONE,                        INTERN)
SKD(constants,          LAYOUT,         COUNT, LOCAL,       SUM,    NONE,    NONE,                        INTERN)
SKD(declared_constants, LAYOUT,         COUNT, LOCAL,       SUM,    NONE,    NONE,                        INTERN)
SKD(frame,              LAYOUT,         SLICE, LOCAL,       LAYOUT, NONE,    NONE,                        INTERN)
SKD(frame_size,         LAYOUT,         COUNT, LOCAL,       LAYOUT, NONE,    NONE,                        INTERN)
SKD(HANDLES,            CONTENTS,       BIT,   SYNTHESIZED, OR,     MEMBERS, skd_type_is_handle,          INTERN)
SKD(SAMPLED,            CONTENTS,       BIT,   SYNTHESIZED, OR,     MEMBERS, skd_type_is_sampled,         INTERN)
SKD(TEXELS,             CONTENTS,       BIT,   SYNTHESIZED, AND,    PARTS,   skd_type_texels_fit,         INTERN)
SKD(contents,           CONTENTS,       MASK,  SYNTHESIZED, OR,     MEMBERS, NONE,                        INTERN)  // Widths, then scalar kinds and type kinds of the type and its members
SKD(contexts,           CONTENTS,       MASK,  SYNTHESIZED, OR,     FIELDS,  NONE,                        INTERN)
SKD(DATA,               CONTENTS,       BIT,   SYNTHESIZED, RULE,   FIELDS,  NONE,                        INTERN)  // Structs: a field that is not a context input, in SKDStructFlag
SKD(order,              VALUES,         SLICE, LOCAL,       NONE,   NONE,    NONE,                        INTERN)
SKD(runs,               VALUES,         SLICE, LOCAL,       NONE,   NONE,    NONE,                        INTERN)  // Enums and domains: runs of consecutive values, each with its first position

#undef SKD

// SKD(name, kind, storage, computed, combine, over, source, invalidation)
//
// Results of a type, filled by skd_type_derive when the type is made and fixed once it is interned.
// Each BIT row is a flag of SKDTypeFlag computed from 'source' and combined over the parts named by
// 'over': ALL is the parts and args, PARTS the parts, MEMBERS the parts of structs, arrays, tables
// and tuples, FIELDS the fields of structs. Rows combined by LAYOUT or RULE, and rows of other
// storage, are filled by the layout and count rules of skd_type_derive.
#ifndef SKD
#define SKD(...)
#endif

SKD(GENERIC,            CLASSIFICATION, BIT,   SYNTHESIZED, OR,     ALL,     skd_type_is_param,           INTERN)  // A parameter is in the parts or args
SKD(FUNCTIONS,          CLASSIFICATION, BIT,   LOCAL,       RULE,   NONE,    NONE,                        INTERN)  // Signatures: a parameter is a signature
SKD(heap,               CLASSIFICATION, ID,    SYNTHESIZED, JOIN,   MEMBERS, NONE,                        INTERN)  // Heap of every handle: 1 resource, 2 sampler, 0 none or mixed
SKD(RUNTIME,            LAYOUT,         BIT,   SYNTHESIZED, LAST,   FIELDS,  skd_type_is_unsized,         INTERN)  // An unsized array, or a struct ending in one
SKD(PADDED,             LAYOUT,         BIT,   SYNTHESIZED, LAYOUT, MEMBERS, NONE,                        INTERN)  // Array strides that are not a multiple of 16, nested arrays included
SKD(depth,              LAYOUT,         COUNT, SYNTHESIZED, MAX,    ALL,     NONE,                        INTERN)  // Longest chain through parts and args, 1 for a leaf
SKD(size,               LAYOUT,         COUNT, SYNTHESIZED, LAYOUT, MEMBERS, NONE,                        INTERN)  // Bytes under the struct's layout rule
SKD(align,              LAYOUT,         COUNT, SYNTHESIZED, LAYOUT, MEMBERS, NONE,                        INTERN)
SKD(natural,            LAYOUT,         COUNT, SYNTHESIZED, MAX,    MEMBERS, NONE,                        INTERN)  // Vectors as their size, of three as four, bools as a byte, aggregates as their most aligned member
SKD(offsets,            LAYOUT,         SLICE, SYNTHESIZED, LAYOUT, FIELDS,  NONE,                        INTERN)  // Structs: byte offset of each field
SKD(lanes,              LAYOUT,         SLICE, SYNTHESIZED, SUM,    FIELDS,  NONE,                        INTERN)  // Structs: lane of a constant where each field starts
SKD(leaves,             LAYOUT,         COUNT, SYNTHESIZED, SUM,    MEMBERS, NONE,                        INTERN)  // Scalar lanes and handles in a value, saturated
SKD(nodes,              LAYOUT,         COUNT, SYNTHESIZED, SUM,    MEMBERS, NONE,                        INTERN)  // Aggregates and lanes in a constant, saturated
SKD(innermost,          LAYOUT,         ID,    SYNTHESIZED, NONE,   MEMBERS, NONE,                        INTERN)  // Arrays and tables: element under every nested array
SKD(functions,          LAYOUT,         COUNT, LOCAL,       SUM,    NONE,    NONE,                        INTERN)  // Signatures: parameters that are functions
SKD(statics,            LAYOUT,         COUNT, LOCAL,       SUM,    NONE,    NONE,                        INTERN)  // Signatures: parameters that are functions or 'const'
SKD(constants,          LAYOUT,         COUNT, LOCAL,       SUM,    NONE,    NONE,                        INTERN)  // Signatures: generics that are constants
SKD(declared_constants, LAYOUT,         COUNT, LOCAL,       SUM,    NONE,    NONE,                        INTERN)  // Signatures: constants before the generics of static parameters
SKD(frame,              LAYOUT,         SLICE, LOCAL,       LAYOUT, NONE,    NONE,                        INTERN)  // Signatures: offset of each parameter, then each result, aligned
SKD(frame_size,         LAYOUT,         COUNT, LOCAL,       LAYOUT, NONE,    NONE,                        INTERN)  // Signatures: bytes of the frame, a multiple of 16
SKD(HANDLES,            CONTENTS,       BIT,   SYNTHESIZED, OR,     MEMBERS, skd_type_is_handle,          INTERN)  // A handle is the type or in its members
SKD(SAMPLED,            CONTENTS,       BIT,   SYNTHESIZED, OR,     MEMBERS, skd_type_is_sampled,         INTERN)  // A sampled texture is the type or in its members
SKD(TEXELS,             CONTENTS,       BIT,   SYNTHESIZED, AND,    PARTS,   skd_type_texels_fit,         INTERN)  // Every image in the parts has f32, i32, or u32 texels
SKD(contents,           CONTENTS,       MASK,  SYNTHESIZED, OR,     MEMBERS, NONE,                        INTERN)  // Widths, then scalar kinds and type kinds of the type and its members
SKD(contexts,           CONTENTS,       MASK,  SYNTHESIZED, OR,     FIELDS,  NONE,                        INTERN)  // Structs: context inputs in the fields, nested structs included
SKD(DATA,               CONTENTS,       BIT,   SYNTHESIZED, RULE,   FIELDS,  NONE,                        INTERN)  // Structs: a field that is not a context input, in SKDStructFlag
SKD(DENSE,              VALUES,         BIT,   LOCAL,       NONE,   NONE,    skd_type_is_dense,           INTERN)  // Enums: each enumerator's value is its position
SKD(order,              VALUES,         SLICE, LOCAL,       NONE,   NONE,    NONE,                        INTERN)  // Enums: positions sorted by value, stably
SKD(runs,               VALUES,         SLICE, LOCAL,       NONE,   NONE,    NONE,                        INTERN)  // Enums and domains: runs of consecutive values, each with its first position

#undef SKD

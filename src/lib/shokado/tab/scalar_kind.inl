// SKD(name, text, literal, least, spirv_format, glsl_format)
#ifndef SKD
#define SKD(...)
#endif

SKD(BOOL,  "boolean",          "bool literal",    32, 0,  "")
SKD(SINT,  "signed integer",   "integer literal", 8,  24, "r32i")
SKD(UINT,  "unsigned integer", "integer literal", 8,  33, "r32ui")
SKD(FLOAT, "floating-point",   "float literal",   16, 3,  "r32f")

#undef SKD

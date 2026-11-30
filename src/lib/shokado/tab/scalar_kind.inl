// SKD(name, spirv_format, glsl_format)
#ifndef SKD
#define SKD(...)
#endif

SKD(BOOL,  0,  "")
SKD(SINT,  24, "r32i")
SKD(UINT,  33, "r32ui")
SKD(FLOAT, 3,  "r32f")

#undef SKD

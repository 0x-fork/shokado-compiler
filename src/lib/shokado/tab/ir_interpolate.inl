// SKD(name, text, glsl, spirv, at, air, dxil)
#ifndef SKD
#define SKD(...)
#endif

SKD(SMOOTH,         "Smooth",        "",               0,  "air.center",   "air.perspective",    2)
SKD(FLAT,           "Flat",          "flat ",          14, "",             "air.flat",           1)
SKD(NO_PERSPECTIVE, "NoPerspective", "noperspective ", 13, "air.center",   "air.no_perspective", 4)
SKD(CENTROID,       "Centroid",      "centroid ",      16, "air.centroid", "air.perspective",    3)

#undef SKD

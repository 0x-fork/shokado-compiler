#ifndef SKD_IR_VERIFY_H
#define SKD_IR_VERIFY_H

#include "skd_common.h"

SKD_EXTERN_C_BEGIN

typedef struct SKDIRModule SKDIRModule;

SKD_API SKDStatus skd_ir_verify(const SKDIRModule* module, SKDContext* ctx);

SKD_EXTERN_C_END

#endif

#ifndef BTO_SEMA_H
#define BTO_SEMA_H

#include "skd_eval.h"

SKD_EXTERN_C_BEGIN

// Semantic analysis pass. Responsible for resolving names, checking types, folding constants, and
// building IR. Imports bring in the exports of modules listed in the import table.

typedef struct BTOAST         BTOAST;
typedef struct BTOSemaOptions BTOSemaOptions;
typedef struct SKDIRModule    SKDIRModule;

struct BTOSemaOptions {
	SKDEvalOptions eval;
};

SKD_API BTOSemaOptions bto_sema_default_options(void);
SKD_API SKDStatus bto_sema(BTOAST* ast, SKDIRModules imports, SKDIRModule* module,
                           const BTOSemaOptions* options, SKDContext* ctx);

SKD_EXTERN_C_END

#endif

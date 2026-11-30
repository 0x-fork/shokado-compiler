#ifndef SKD_EVAL_H
#define SKD_EVAL_H

#include "skd_ir.h"
#include "skd_vm_loader.h"

SKD_EXTERN_C_BEGIN

typedef struct SKDEval SKDEval;

struct SKDEvalOptions {
	SKDUint64 steps;
	SKDUint64 memory;
	SKDBool   checked;
};

struct SKDEval {
	SKDContext*       ctx;
	SKDIRModule       piece;
	SKDVMLoader       loader;
	SKDVec(SKDUint32) addresses;
	SKDUint64         steps;
	SKDUint32         undefined_function;
};

SKD_API SKDEvalOptions skd_eval_default_options(void);
void skd_eval_init(SKDEval* evaluator, const SKDEvalOptions* options, SKDIRLocate locate,
                   const void* udata, SKDContext* ctx);
void skd_eval_fini(SKDEval* evaluator);
void skd_eval_acquire(SKDEval* evaluator);
void skd_eval_release(SKDEval* evaluator);
SKDStatus skd_eval_call(SKDEval* evaluator, const SKDIRModule* module, SKDUint32 function,
                        const SKDConst* args, SKDConst* result, SKDLocation from);

SKD_EXTERN_C_END

#endif

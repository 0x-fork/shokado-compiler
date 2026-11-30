#ifndef BTO_EVAL_H
#define BTO_EVAL_H

#include "bto_parse.h"
#include "skd_link.h"
#include "skd_eval.h"

SKD_EXTERN_C_BEGIN

typedef struct BTOEval BTOEval;

struct BTOEval {
	SKDContext*        ctx;
	const BTOAST*      ast;
	const SKDIRModule* home;
	SKDIRModules       imports;
	SKDIRModule        module;
	SKDEval            evaluator;
	SKDIRBuilder       builder;
	SKDLinker          linker;
	SKDArena*          scratch;
	SKDBool            linked;
};

void bto_eval_init(BTOEval* eval, const BTOAST* ast, const SKDIRModule* home, SKDIRModules imports,
                   const SKDEvalOptions* options, SKDContext* ctx);
void bto_eval_fini(BTOEval* eval);
void bto_eval_acquire(BTOEval* eval);
void bto_eval_release(BTOEval* eval);
SKDStatus bto_eval_call(BTOEval* eval, SKDUint32 function, const SKDType* instance,
                        const SKDConst* args, SKDConst* result, SKDLocation from);

SKD_EXTERN_C_END

#endif

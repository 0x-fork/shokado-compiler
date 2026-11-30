#include "bto_eval.h"
#include "skd_context.h"

static SKDStatus bto_eval_link_imports(BTOEval* eval) {
	if (eval->linked) {
		return SKD_STATUS_OK;
	}
	for skd_slice_each(const SKDIRModule* const, module, eval->imports) {
		const SKDStatus status = skd_linker_add(&eval->linker, *module);
		if (status != SKD_STATUS_OK) {
			return status;
		}
	}
	skd_ir_strip(&eval->module);
	eval->linked = true;
	return SKD_STATUS_OK;
}

static SKDStatus bto_eval_link(BTOEval* eval, SKDUint32 function, const SKDType* instance,
                               SKDLocation from, SKDUint32* id)
{
	const SKDStatus imported = bto_eval_link_imports(eval);
	if (imported != SKD_STATUS_OK) {
		return imported;
	}
	const SKDStatus added = skd_linker_add(&eval->linker, eval->home);
	if (added != SKD_STATUS_OK) {
		return added;
	}
	const SKDStatus instanced = skd_linker_instantiate(&eval->linker);
	if (instanced != SKD_STATUS_OK) {
		return instanced;
	} else if (instance) {
		return skd_linker_instance(&eval->linker, eval->home, function, instance, from, id);
	}
	return skd_linker_function(&eval->linker, eval->home, function, id)
		? SKD_STATUS_OK
		: SKD_STATUS_INVALID;
}

void bto_eval_init(BTOEval* eval, const BTOAST* ast, const SKDIRModule* home, SKDIRModules imports,
                   const SKDEvalOptions* options, SKDContext* ctx)
{
	skd_memory_fill(eval, 0, sizeof *eval);
	eval->ctx = ctx;
	eval->ast = ast;
	eval->home = home;
	eval->imports = imports;
	skd_ir_module_init(&eval->module, ctx);
	skd_eval_init(&eval->evaluator, options, bto_ast_locate, ast, ctx);
}

void bto_eval_fini(BTOEval* eval) {
	skd_eval_fini(&eval->evaluator);
	skd_ir_module_fini(&eval->module);
}

void bto_eval_acquire(BTOEval* eval) {
	SKDIRBuilder* const builder = &eval->builder;
	eval->scratch = skd_acquire_scratch(eval->ctx);
	skd_eval_acquire(&eval->evaluator);
	skd_ir_builder_init(builder, &eval->module, eval->ctx);
	const SKDAllocator* const allocator = &eval->scratch->allocator;
	skd_linker_init(&eval->linker, builder, allocator, &eval->evaluator, bto_ast_locate, eval->ast);
}

void bto_eval_release(BTOEval* eval) {
	skd_linker_fini(&eval->linker);
	skd_ir_builder_fini(&eval->builder);
	skd_eval_release(&eval->evaluator);
	skd_release_scratch(eval->ctx, eval->scratch);
}

SKDStatus bto_eval_call(BTOEval* eval, SKDUint32 function, const SKDType* instance,
                        const SKDConst* args, SKDConst* result, SKDLocation from)
{
	SKDUint32 id = 0;
	const SKDStatus linked = bto_eval_link(eval, function, instance, from, &id);
	if (linked != SKD_STATUS_OK) {
		return linked;
	}
	return skd_eval_call(&eval->evaluator, &eval->module, id, args, result, from);
}

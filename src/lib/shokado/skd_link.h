#ifndef SKD_LINK_H
#define SKD_LINK_H

#include "skd_ir_instance.h"

SKD_EXTERN_C_BEGIN

// Linker for IR modules. Every module added is cloned into the output. Imports such as 'm::f' are
// resolved to whatever module m exports as 'f', when m is added before or after. Names are prefixed
// with the name of the module they come from unless it is the name of the output. Imports from a
// module that is never added are left as imports for a later link.

typedef struct SKDLinker      SKDLinker;
typedef struct SKDLinkSource  SKDLinkSource;

struct SKDLinkSource {
	const SKDIRModule* module;
	SKDString          prefix;
	SKDVec(SKDUint32)  ids[SKD_IR_SYMBOL_COUNT];
	SKDVec(SKDUint32)  file_ids;
	SKDLength          n_aliases;
};

struct SKDLinker {
	SKDContext*           ctx;
	SKDStatus             status;
	SKDIRBuilder*         builder;
	SKDIRModule*          output;
	const SKDAllocator*   allocator;
	SKDTypeCloner         types;
	const SKDType*        different;
	SKDVec(SKDLinkSource) sources;
	SKDTable              sources_by_module;
	SKDSet(SKDString)     given;
	SKDTable              undefined;
	SKDSet(SKDString)     imports;
	SKDSet(SKDIRFile)     files;
	SKDLength             file_capacity; // of the files of the output
	SKDIRInstancer        instancer;
};

SKD_API void skd_linker_init(SKDLinker* linker, SKDIRBuilder* builder,
                             const SKDAllocator* allocator, SKDEval* evaluator, SKDIRLocate locate,
                             const void* udata);
SKD_API void skd_linker_fini(SKDLinker* linker);
SKD_API SKDStatus skd_linker_add(SKDLinker* linker, const SKDIRModule* module);
SKD_API SKDStatus skd_linker_instantiate(SKDLinker* linker);
SKD_API SKDStatus skd_linker_instance(SKDLinker* linker, const SKDIRModule* module,
                                      SKDUint32 generic, const SKDType* type, SKDLocation at,
                                      SKDUint32* id);
SKD_API SKDBool skd_linker_function(const SKDLinker* linker, const SKDIRModule* module,
                                    SKDUint32 function, SKDUint32* id);
SKD_API SKDStatus skd_link(SKDIRModule* output, const SKDIRModule* const* modules, SKDLength count,
                           const SKDEvalOptions* options, SKDContext* ctx);

SKD_EXTERN_C_END

#endif

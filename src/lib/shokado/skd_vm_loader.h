#ifndef SKD_VM_LOADER_H
#define SKD_VM_LOADER_H

#include "skd_vm.h"
#include "skd_arena.h"

SKD_EXTERN_C_BEGIN

// VM images are loaded and run without checks. They must come from Shokado in the same process, not
// from outside input.
typedef struct SKDVMLoader SKDVMLoader;

struct SKDVMLoader {
	SKDContext*         ctx;
	SKDArena            arena;
	SKDVM               vm;
	SKDIRLocate         locate;
	const void*         udata;
	SKDLength           memory;
	SKDBool             checked;
	SKDUint64           image_end;
	SKDVec(SKDUint32)   line_starts;
	SKDVec(SKDLocation) line_locations;
};

void skd_vm_loader_init(SKDVMLoader* loader, SKDLength memory, SKDBool checked, SKDIRLocate locate,
                        const void* udata, SKDContext* ctx);
void skd_vm_loader_fini(SKDVMLoader* loader);
// Module generated as VM code in place, with externs as SKDGenOptions::externs, and loaded. The
// entry of each function is stored in entries, valid while the loader is.
SKDStatus skd_vm_loader_compile(SKDVMLoader* loader, SKDIRModule* module, SKDWords externs,
                                SKDWords* entries, SKDLocation from);
SKDStatus skd_vm_loader_call(SKDVMLoader* loader, SKDUint32 entry, const SKDType* type,
                             const SKDConst* args, SKDConst* result, SKDUint64 steps,
                             SKDLocation from);

SKD_EXTERN_C_END

#endif

#ifndef SKD_VM_H
#define SKD_VM_H

#include "skd_ir.h"
#include "skd_const.h"

SKD_EXTERN_C_BEGIN

#define SKD_VM_TRACE 32
#define SKD_VM_TYPES 6

typedef SKDUint32            SKDVMFaults;
typedef struct SKDVM         SKDVM;
typedef struct SKDVMSnapshot SKDVMSnapshot;
typedef struct SKDVMHeader   SKDVMHeader;

enum SKDVMFault {
#define SKD(name, text) SKD_VM_FAULT_##name,
#include "tab/vm_fault.inl"
};

#define SKD_VM_FAULT(name) (1u << SKD_VM_FAULT_##name)
#define SKD_VM_FAULTS_UNDEFINED (~SKD_VM_FAULT(UNSPECIFIED))

#define SKD_VM_SLOTS_FIXED    1
#define SKD_VM_SLOTS_CHECKED  1
#define SKD_VM_SLOTS_WIDTHS   5
#define SKD_VM_SLOTS_SCALARS  4
#define SKD_VM_SLOTS_SPLATS   12
#define SKD_VM_SLOTS_LANES    (SKD_VM_TYPES * 4)
#define SKD_VM_SLOTS_SCALE    SKD_VM_SLOTS_LANES
#define SKD_VM_SLOTS_REDUCE   SKD_VM_SLOTS_LANES
#define SKD_VM_SLOTS_ALIAS    SKD_VM_SLOTS_LANES
#define SKD_VM_SLOTS_CONVERTS (SKD_VM_TYPES * SKD_VM_TYPES * 8)

enum SKDVMOpcode {
#define SKD(name, lower, slots, ...) \
	SKD_VM_OP_##name, SKD_VM_OP_##name##_LAST = SKD_VM_OP_##name + SKD_VM_SLOTS_##slots - 1,
#include "tab/vm.inl"
	SKD_VM_OP_COUNT
};

struct SKDVMSnapshot {
	SKDUint64 ip;
	SKDUint64 sp;
	SKDUint64 power;
	SKDUint64 left;
	SKDUint8  stack[SKD_VM_SNAPSHOT];
};

struct SKDVM {
	SKDBytes      memory;
	SKDBitset     initialized;
	SKDUint8*     sp;
	SKDUint8*     fp;
	SKDUint64     lr;
	SKDUint64     index;
	SKDUint64     steps;
	SKDUint64     stack_limit;
	SKDUint32     faults;
	SKDUint32     frames;
	SKDUint32     unchecked;
	SKDUint32     trace[SKD_VM_TRACE];
	SKDStatus     status;
	SKDBool       escaped;
	SKDVMSnapshot snapshot;
};

struct SKDVMHeader {
	SKDUint64 image;
	SKDUint64 rodata;
	SKDUint64 origin;
	SKDUint64 functions;
	SKDUint64 lines;
};

typedef void (*SKDVMProduct)(SKDUint32 dims, void* out, const void* left, const void* right);
typedef SKDVMFaults (*SKDVMKernel)(SKDUint32 fast, void* out, const void* a, const void* b,
                                   const void* c, const void* d);

extern const SKDVMKernel SKD_VM_KERNELS[SKD_VM_OP_COUNT];
extern const SKDVMProduct SKD_VM_PRODUCTS[2];

void skd_vm_init(SKDVM* vm, SKDBytes memory, SKDBitset initialized, SKDUint64 steps);
SKDStatus skd_vm_run(SKDVM* vm, SKDUint64 entry);
SKDString skd_vm_fault_text(SKDVMFaults faults);
SKDUint32 skd_vm_kernel(SKDIROpcode opcode);

SKDBool skd_vm_load_value(const SKDVM* vm, const SKDType* type, const SKDUint8* at,
                          SKDUint64* values, SKDLength* i);

SKD_INLINE SKDUint32 skd_vm_type(SKDScalarType scalar) {
	return skd_ctz(scalar.bits) - (scalar.kind == SKD_SCALAR_KIND_FLOAT ? 0 : 3);
}

SKD_INLINE SKDUint32 skd_vm_kernel_of(SKDIROpcode opcode, SKDScalarType scalar) {
	return skd_vm_kernel(opcode) + skd_vm_type(scalar) * 4;
}

SKD_INLINE SKDUint32 skd_vm_convert(SKDScalarType from, SKDScalarType to) {
	const SKDUint32 x = skd_vm_type(from);
	const SKDUint32 y = skd_vm_type(to);
	if (x == y) {
		return SKD_VM_OP_ILLEGAL;
	}
	const SKDScalarKind kind = from.kind == SKD_SCALAR_KIND_FLOAT ? to.kind : from.kind;
	const SKDBool sign = kind == SKD_SCALAR_KIND_SINT;
	return SKD_VM_OP_CONVERT + ((x * SKD_VM_TYPES + y) * 2 + sign) * 4;
}

SKD_INLINE SKDUint32 skd_vm_dims(SKDUint32 rows, SKDUint32 inner, SKDUint32 cols, SKDUint32 left,
                                 SKDUint32 right, SKDUint32 out)
{
	return rows | inner << 4 | cols << 8 | left << 12 | right << 16 | out << 20;
}

SKD_INLINE SKDUint64 skd_vm_signature_frame(const SKDType* signature, SKDUint32* params,
                                            SKDUint32* results)
{
	const SKDTypes inputs = skd_type_params(signature);
	const SKDTypes outputs = skd_type_results(signature);
	SKDUint64 at = 0;
	for skd_slice_enumerate(i, inputs) {
		const SKDUint32 offset = skd_type_place(skd_slice_load(inputs, i), &at);
		if (params) {
			params[i] = offset;
		}
	}
	for skd_slice_enumerate(i, outputs) {
		const SKDUint32 offset = skd_type_place(skd_slice_load(outputs, i), &at);
		if (results) {
			results[i] = offset;
		}
	}
	return SKD_ALIGN(at, 16);
}

SKD_EXTERN_C_END

#endif

#ifndef BTO_BUILD_H
#define BTO_BUILD_H

#include "bto_parse.h"

SKD_EXTERN_C_BEGIN

typedef struct SKDIRModule    SKDIRModule;
typedef struct SKDEvalOptions SKDEvalOptions;

typedef struct BTOBuild   BTOBuild;
typedef struct BTOOperand BTOOperand;

enum BTOOperandKind {
	BTO_OPERAND_VALUE,
	BTO_OPERAND_FIELD,
	BTO_OPERAND_MASK,
	BTO_OPERAND_TYPE
};
typedef enum BTOOperandKind BTOOperandKind;

struct BTOOperand {
	BTOOperandKind kind;
	SKDUint32      param;
	SKDUint32      field;
	SKDUint32      mask;
};

BTOBuild* bto_build_new(BTOAST* ast, SKDIRModule* module, SKDContext* ctx);
void bto_build_delete(BTOBuild* build);
SKDStatus bto_build_part(BTOBuild* build, BTOASTNodes fns);
SKDBool bto_build_find_function(const BTOBuild* build, const BTOASTNode* fn, SKDUint32* id);
const SKDType* bto_build_instance_of(BTOBuild* build, const BTOASTNode* call);
SKDStatus bto_build_rest(BTOBuild* build);
SKDLength bto_build_call_operands(const SKDType* callee, SKDUint32 opcode, BTOOperand* operands);
const SKDType* bto_build_operand_type(const SKDType* callee, BTOOperand operand);

SKD_EXTERN_C_END

#endif

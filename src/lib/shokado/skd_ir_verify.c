#include "skd_ir_verify.h"
#include "skd_ir_eval.h"
#include "skd_context.h"
#include "skd_fmt.h"
#include "skd_math.h"
#include "skd_system.h"
#include "skd_table.h"
#include "skd_type.h"
#include "skd_ir.h"
#include "skd_const.h"

typedef struct SKDIRVerify       SKDIRVerify;
typedef struct SKDIRVerifyOwners SKDIRVerifyOwners;

enum SKDIRVerifyVisit {
	SKD_IR_VERIFY_NEW, SKD_IR_VERIFY_OPEN, SKD_IR_VERIFY_DONE
};

struct SKDIRVerifyOwners {
	const SKDIRBlock* body;
	const SKDIRInst*  owner;
	SKDIRInsts        joins; // after the innermost if
	SKDLength         arm;   // index of the current arm in the innermost if
	SKDIRInsts        exits; // after the innermost loop
	SKDBitset*        edges;
	SKDLength         depth; // in ifs and loops
	SKDUint32         region;
	const SKDIRInst*  loop_const;
};

struct SKDIRVerify {
	SKDContext*                     ctx;
	const SKDIRModule*              module;
	const SKDIRFunction*            function;
	SKDString                       owner;        // function or global being verified, for reports
	SKDMap(const SKDType*, SKDBool) types;        // done when checked, backed by a scratch arena of the context
	SKDSet(SKDString)               nominals;     // backed by a scratch arena of the context
	SKDSet(SKDString)               imports;      // module names imported, backed by a scratch arena of the context
	const SKDAllocator*             allocator;
	SKDBitset                       defined;      // for the function being checked, backed by a scratch arena of the context
	SKDBitset                       ever_defined; // every value defined so far, backed by the same arena as defined
	SKDBitset                       owned;        // blocks some if or loop names, backed by the same arena as defined
	SKDBitset                       reached;      // blocks walked, backed by the same arena as defined
	SKDBitset                       constant;
	SKDVec(SKDIRValue)              scope;        // backed by a scratch arena of the context
	SKDVec(SKDUint32)               calls;
	SKDVec(SKDLength)               starts;
	SKDVec(SKDArg)                  bindings;     // backed by a scratch arena of the context
	SKDSet(const SKDType*)          scoped;       // backed by a scratch arena of the context
	SKDTable                        slots;
	SKDVec(SKDIROperandType)        operands;     // operands of the instruction being checked, backed by a scratch arena of the context
	SKDVec(const SKDType*)          results;      // backed by a scratch arena of the context
	SKDBool                         generic;
	SKDBool                         has_const_ops;
};

static void skd_ir_verify_block(SKDIRVerify* verify, const SKDIRBlock* block,
                                SKDIRVerifyOwners owners);

static SKDBool skd_ir_verify_all(SKDString text, SKDBool (*in)(SKDUint8 c)) {
	for (SKDLength n = skd_string_length(text), i = 0; i < n; i++) {
		if (!in(skd_string_at(text, i))) {
			return false;
		}
	}
	return true;
}

static SKDBool skd_ir_verify_is_identifier(SKDString name) {
	return skd_char_is_alpha(skd_string_at(name, 0)) && skd_ir_verify_all(name, skd_char_is_alnum);
}

// Identifiers and numbers joined by '.'. Overloads and instances end in a number. A struct written
// in place is named after the field it is written for.
static SKDBool skd_ir_verify_is_unqualified(SKDString name) {
	SKDString rest = name;
	for (SKDBool first = true;; first = false) {
		const SKDLength dot = skd_string_index(rest, '.');
		const SKDString part = skd_string_slice(rest, 0, dot);
		const SKDBool number = !first && skd_string_length(part) != 0
		                    && skd_ir_verify_all(part, skd_char_is_digit);
		if (!number && !skd_ir_verify_is_identifier(part)) {
			return false;
		} else if (dot == skd_string_length(rest)) {
			return true;
		}
		rest = skd_string_drop(rest, dot + 1);
	}
}

static SKDBool skd_ir_verify_is_name(SKDString name) {
	const SKDLength split = skd_string_index(name, ':');
	const SKDString rest = skd_string_drop(name, split);
	if (split == skd_string_length(name)) {
		return skd_ir_verify_is_unqualified(name);
	}
	return skd_ir_verify_is_identifier(skd_string_slice(name, 0, split))
	    && skd_string_begins(rest, SKD_STRING("::"))
	    && skd_ir_verify_is_unqualified(skd_string_drop(rest, 2));
}

static SKDString skd_ir_verify_label(const SKDIRInst* inst) {
	return inst ? SKD_IR_OPCODES[skd_ir_opcode(inst)].name : SKD_STRING("parameters");
}

static void skd_ir_verify_report_(SKDIRVerify* verify, SKDString subject, SKDString message,
                                  SKDIRValue value)
{
	SKDContext* const ctx = verify->ctx;
	const SKDDiagnostic diag = skd_diagnostic_bare(SKD_STATUS_INVALID);
	const SKDString named = verify->owner;
	const SKDBool shown = skd_string_length(named) == 0 || skd_ir_verify_is_name(named);
	const SKDString owner = shown ? named : SKD_STRING("?");
	if (value != SKD_IR_VALUE_NONE) {
		skd_report(ctx, diag, "in @{}, {}: {} %r{}", owner, subject, message, value);
	} else {
		skd_report(ctx, diag, "in @{}, {}: {}", owner, subject, message);
	}
	skd_raise(ctx, SKD_STATUS_INVALID);
}

#define skd_ir_verify_report_at(verify, subject, message, value) \
	skd_ir_verify_report_((verify), SKD_STRING(subject), SKD_STRING(message), (value))
#define skd_ir_verify_report(verify, subject, message) \
	skd_ir_verify_report_at((verify), subject, message, SKD_IR_VALUE_NONE)
#define skd_ir_verify_fail_at(verify, inst, message, value) \
	skd_ir_verify_report_((verify), skd_ir_verify_label(inst), SKD_STRING(message), (value))
#define skd_ir_verify_fail(verify, inst, message) \
	skd_ir_verify_fail_at((verify), (inst), message, SKD_IR_VALUE_NONE)

static void skd_ir_verify_encodings(SKDIRVerify* verify) {
	const SKDIRBlocks blocks = verify->function->blocks;
	for skd_slice_each(SKDIRBlock* const, elem, blocks) {
		const SKDIRInsts insts = (*elem)->insts;
		for skd_slice_each(const SKDIRSlot, slot, insts) {
			const SKDIRInst* const inst = slot->inst;
			const SKDUint32 word = inst->word;
			const SKDUint32 opcode = word & SKD_IR_OPCODE_MASK;
			const SKDLength count = word >> SKD_IR_COUNT_SHIFT;
			const SKDLength masks = skd_ir_masks(word);
			const SKDUint32* const mask = &inst->word + 1;
			const SKDLength spare = masks * 32 - (count - 4);
			SKDUint32 marked = 0;
			verify->has_const_ops |= SKD_IR_OPCODES[opcode].phase == SKD_IR_PHASE_CONST;
			for (SKDLength i = 0; i < masks; i++) {
				marked |= mask[i];
			}
			if ((word & SKD_IR_MORE) != 0
			 && (count <= 4 || marked == 0 || (spare != 0 && mask[masks - 1] >> (32 - spare) != 0)))
			{
				skd_ir_verify_fail(verify, inst, "has masks that mark nothing or operands it lacks");
			} else if ((word & SKD_IR_WIDE) != 0 && (word & SKD_IR_MARKS) == 0) {
				skd_ir_verify_fail(verify, inst, "is wide without a literal");
			} else if (count < SKD_IR_OPCODES[opcode].least || count > SKD_IR_OPCODES[opcode].most) {
				skd_ir_verify_fail(verify, inst, "has operands or results its opcode does not allow");
			}
			for (SKDLength i = 0; i < count; i++) {
				const SKDUint32 block_id = skd_ir_index(inst, i);
				const SKDIRWord word = skd_ir_word(opcode, i);
				if (skd_ir_is_fixed(opcode, i) && !skd_ir_is_literal_at(inst, i)) {
					skd_ir_verify_fail(verify, inst, "has a value where only a literal can be");
				} else if (word != SKD_IR_WORD_BLOCK && word != SKD_IR_WORD_TARGET) {
					continue;
				} else if (block_id == 0 || block_id >= skd_slice_length(blocks)
				        || skd_bitset_test(&verify->owned, block_id))
				{
					skd_ir_verify_fail(verify, inst,
						"names a block that doesn't exist, is the body, or another instruction names");
				}
				skd_bitset_mark(&verify->owned, block_id);
			}
		}
	}
}

static void skd_ir_verify_define(SKDIRVerify* verify, const SKDIRInst* owner, SKDIRValue value) {
	const SKDIRValueInfos table = verify->function->values;
	if (value == SKD_IR_VALUE_NONE || value >= skd_slice_length(table)
	 || skd_bitset_test(&verify->defined, value))
	{
		skd_ir_verify_fail_at(verify, owner,
			"defines a value that is out of range or already defined,", value);
	} else if (skd_slice_addr(table, value)->def != owner) {
		skd_ir_verify_fail_at(verify, owner,
			"defines a value whose record names another instruction,", value);
	}
	skd_vec_push(verify->ctx, verify->scope, value);
	skd_bitset_mark(&verify->defined, value);
	skd_bitset_mark(&verify->ever_defined, value);
}

static void skd_ir_verify_defines(SKDIRVerify* verify, const SKDIRInst* inst) {
	const SKDIRValue first = skd_ir_result(inst);
	const SKDUint32 count = skd_ir_result_count(verify->module, verify->function, inst);
	if (count == 0 && first != SKD_IR_VALUE_NONE) {
		skd_ir_verify_fail(verify, inst, "has a result but its callee returns nothing");
	}
	for (SKDUint32 i = 0; i < count; i++) {
		skd_ir_verify_define(verify, inst, first + i);
	}
}

static SKDBool skd_ir_verify_is_defined(const SKDIRVerify* verify, SKDIRValue value) {
	return value != SKD_IR_VALUE_NONE && value < skd_slice_length(verify->function->values)
	    && skd_bitset_test(&verify->defined, value);
}

static void skd_ir_verify_uses(SKDIRVerify* verify, const SKDIRInst* inst) {
	const SKDIRValues operands = skd_ir_operands(inst);
	// PHI operands are checked at the incoming edges instead.
	const SKDBool phi = skd_ir_opcode(inst) == SKD_IR_PHI;
	for (SKDLength n = phi ? 0 : skd_slice_length(operands), i = 0; i < n; i++) {
		const SKDIRValue value = skd_slice_load(operands, i);
		if (!skd_ir_is_literal_at(inst, i) && !skd_ir_verify_is_defined(verify, value)) {
			skd_ir_verify_fail_at(verify, inst, "uses a value that isn't defined here,", value);
		}
	}
}

// Check that every PHI operand is defined where the corresponding edge leaves.
static void skd_ir_verify_edge(SKDIRVerify* verify, const SKDIRInst* jump, SKDIRInsts phis,
                               SKDLength edge)
{
	for skd_slice_each(const SKDIRSlot, elem, phis) {
		const SKDIRInst* const phi = elem->inst;
		const SKDIRValues operands = skd_ir_operands(phi);
		const SKDBool present = edge < skd_slice_length(operands);
		const SKDIRValue value = present ? skd_slice_load(operands, edge) : SKD_IR_VALUE_NONE;
		const SKDBool literal = present && skd_ir_is_literal_at(phi, edge);
		if (!literal && !skd_ir_verify_is_defined(verify, value)) {
			skd_ir_verify_fail_at(verify, jump, "leaves a phi without a defined value,", value);
		}
	}
}

static void skd_ir_verify_untaken(SKDIRVerify* verify, SKDIRInsts phis, SKDLength edge) {
	for skd_slice_each(const SKDIRSlot, elem, phis) {
		const SKDIRInst* const phi = elem->inst;
		const SKDBool present = edge < skd_slice_length(skd_ir_operands(phi));
		if (present && !skd_ir_is_none(skd_ir_operand(phi, edge))) {
			skd_ir_verify_fail(verify, phi, "has a value from an edge no jump takes");
		}
	}
}

static void skd_ir_verify_mark_edge(SKDIRVerify* verify, const SKDIRInst* inst, SKDBitset* edges,
                                    SKDUint32 n_edges, SKDLength edge)
{
	if (skd_ir_index(inst, 0) >= n_edges) {
		skd_ir_verify_fail(verify, inst, "has an edge its loop never numbered");
	} else if (skd_bitset_test(edges, edge)) {
		skd_ir_verify_fail(verify, inst, "has an edge another jump of its loop has");
	}
	skd_bitset_mark(edges, edge);
}

static void skd_ir_verify_jump(SKDIRVerify* verify, const SKDIRInst* inst, SKDIRVerifyOwners owners)
{
	const SKDIROpcode opcode = skd_ir_opcode(inst);
	const SKDBool yield = opcode == SKD_IR_YIELD;
	const SKDIRBlock* const body = owners.body;
	if (!yield && opcode != SKD_IR_CONTINUE && opcode != SKD_IR_BREAK) {
		return;
	} else if (yield && skd_slice_data(owners.joins)) {
		skd_ir_verify_edge(verify, inst, owners.joins, owners.arm);
		return;
	} else if (yield || !body) {
		skd_ir_verify_fail(verify, inst, "has nothing to jump to");
	}
	const SKDUint32 index = skd_ir_index(inst, 0);
	// PHIs at the top of the body are given the entry edge first, then one edge per continue.
	if (opcode == SKD_IR_CONTINUE) {
		const SKDIRInsts heads = { skd_slice_data(body->insts), skd_ir_count_phis(body, 0) };
		skd_ir_verify_mark_edge(verify, inst, owners.edges, body->continues, index);
		skd_ir_verify_edge(verify, inst, heads, index + 1);
	} else {
		skd_ir_verify_mark_edge(verify, inst, owners.edges, body->breaks, body->continues + index);
		skd_ir_verify_edge(verify, inst, owners.exits, index);
	}
}

// Count the IDs in range for a word. Every 32-bit value is allowed for words that are not IDs.
static SKDUint64 skd_ir_verify_n_ids(const SKDIRVerify* verify, SKDIRWord word) {
	switch (word) {
	case SKD_IR_WORD_GLOBAL:   return skd_slice_length(verify->module->globals);
	case SKD_IR_WORD_FUNCTION: return skd_slice_length(verify->module->functions);
	case SKD_IR_WORD_CALLEE:   return skd_slice_length(verify->function->callees);
	case SKD_IR_WORD_NAMED:    return skd_slice_length(verify->module->named);
	default:                   return (SKDUint64)1 << 32;
	}
}

static void skd_ir_verify_index(SKDIRVerify* verify, const SKDIRInst* inst, SKDUint32 region) {
	SKDContext* const ctx = verify->ctx;
	const SKDIRModule* const module = verify->module;
	const SKDIROpcode opcode = skd_ir_opcode(inst);
	const SKDIRValues operands = skd_ir_operands(inst);
	const SKDUint32 idx = skd_slice_length(operands) != 0 ? *skd_slice_data(operands) : 0;
	const SKDLength n_functions = skd_slice_length(module->functions);
	for skd_slice_enumerate(i, operands) {
		const SKDIRWord word = skd_ir_word(opcode, i);
		const SKDUint32 value = skd_slice_load(operands, i);
		if (!skd_ir_word_fits(word, value) || value >= skd_ir_verify_n_ids(verify, word)) {
			skd_ir_verify_report_(verify, skd_ir_verify_label(inst), skd_ir_word_problem(word),
			                      SKD_IR_VALUE_NONE);
		}
	}
	if (opcode == SKD_IR_GLOBAL
	 && skd_slice_load(module->globals, idx)->storage == SKD_IR_STORAGE_BOUND)
	{
		skd_vec_push(ctx, verify->calls, (SKDUint32)n_functions + idx);
	}
	if (opcode == SKD_IR_INPUT
	 && (verify->function->stages & ~skd_ir_context_row((SKDIRContext)idx)->stages) != 0)
	{
		skd_ir_verify_fail(verify, inst, "reads a context parameter from stages that do not have it");
	} else if ((verify->function->stages & ~SKD_IR_OPCODES[opcode].stages) != 0) {
		skd_ir_verify_fail(verify, inst, "is used from stages that do not have it");
	} else if (skd_ir_flags(inst) > (skd_ir_opcode_blocks(opcode) != 0) * SKD_IR_SCOPE_THREAD) {
		skd_ir_verify_fail(verify, inst, "has flags that don't exist");
	} else if (!skd_ir_names_function(opcode)) {
		return;
	}
	const SKDIRFunction* const callee = skd_slice_load(module->functions, idx);
	if (callee->opcode != SKD_IR_NOP) {
		skd_ir_verify_fail(verify, inst,
			"calls a primitive and primitives are instructions that cannot be called");
	} else if ((verify->function->stages & ~callee->stages) != 0) {
		skd_ir_verify_fail(verify, inst, "calls a function from stages the function is not allowed in");
	} else if (region > callee->scope && opcode == SKD_IR_CALL) {
		skd_ir_verify_fail(verify, inst,
			"calls a function from a region less uniform than the function allows");
	}
	skd_vec_push(ctx, verify->calls, idx);
}

// Look up the types of the results and operands of an instruction once for the checks after.
static void skd_ir_verify_view(SKDIRVerify* verify, const SKDIRInst* inst) {
	SKDContext* const ctx = verify->ctx;
	const SKDIRValue result = skd_ir_result(inst);
	const SKDUint32 results = skd_ir_result_count(verify->module, verify->function, inst);
	const SKDLength count = skd_slice_length(skd_ir_operands(inst));
	skd_vec_resize(ctx, verify->results, results);
	skd_vec_resize(ctx, verify->operands, count);
	for (SKDUint32 i = 0; i < results; i++) {
		verify->results[i] = skd_ir_value_type(verify->function, result + i);
	}
	for (SKDLength i = 0; i < count; i++) {
		SKDIROperandType* const operand = &verify->operands[i];
		operand->type = skd_ir_operand_type(verify->module, verify->function, inst, i);
		operand->value = skd_ir_index(inst, i);
		operand->literal = skd_ir_is_literal_at(inst, i);
	}
}

// Check the type of every operand from 'first' on against the type wanted at the position.
static SKDBool skd_ir_verify_wants(const SKDIRVerify* verify, const SKDIRInst* inst,
                                   SKDLength first, SKDLength n_operands)
{
	if (skd_slice_length(skd_ir_operands(inst)) != n_operands) {
		return false;
	}
	for (SKDLength i = first; i < n_operands; i++) {
		const SKDType* const want = skd_ir_operand_want(verify->module, verify->function, inst, i);
		if (verify->operands[i].type != want) {
			return false;
		}
	}
	return true;
}

static SKDBool skd_ir_verify_returns(const SKDIRVerify* verify, const SKDIRInst* inst,
                                     const SKDType* result)
{
	const SKDIRValue first = skd_ir_result(inst);
	if (result->kind != SKD_TYPE_KIND_TUPLE) {
		return skd_ir_value_type(verify->function, first) == result;
	}
	for (SKDLength n = skd_type_length(result), i = 0; i < n; i++) {
		if (skd_ir_value_type(verify->function, first + (SKDIRValue)i) != skd_type_member(result, i)) {
			return false;
		}
	}
	return true;
}

static SKDBool skd_ir_verify_literal(const SKDType* type, SKDIROperand operand) {
	const SKDType* const underlying = skd_type_underlying(type);
	const SKDBool param = type->kind == SKD_TYPE_KIND_PARAM;
	if (param && skd_type_kinds(type) == 0) {
		return false;
	} else if (!param && underlying->kind != SKD_TYPE_KIND_SCALAR) {
		return false;
	}
	const SKDUint64 imm = skd_ir_literal_imm(type, operand);
	const SKDIROperand encoded = skd_ir_literal_of(type, imm);
	return encoded.word == operand.word && (!operand.wide || encoded.high == operand.high)
	    && skd_ir_is_canonical(type, imm);
}

static SKDBool skd_ir_verify_literals(const SKDIRVerify* verify, const SKDIRInst* inst) {
	for (SKDLength n = skd_vec_length(verify->operands), i = 0; i < n; i++) {
		const SKDIROperandType* const operand = &verify->operands[i];
		if (!operand->literal) {
			continue;
		} else if (!operand->type || !skd_ir_verify_literal(operand->type, skd_ir_operand(inst, i))) {
			return false;
		}
	}
	return true;
}

static SKDBool skd_ir_verify_context(const SKDIRVerify* verify, const SKDIRInst* inst) {
	const SKDType* const r = skd_ir_value_type(verify->function, skd_ir_result(inst));
	switch (skd_ir_opcode(inst)) {
	case SKD_IR_GLOBAL: {
		const SKDUint32 id = skd_ir_index(inst, 0);
		const SKDIRGlobal* const global = skd_slice_load(verify->module->globals, id);
		const SKDIRBind kind = (SKDIRBind)global->binding.kind;
		return global->storage == SKD_IR_STORAGE_BOUND && skd_ir_bind_is_handle(kind)
			? r == global->symbol.type
			: r->kind == SKD_TYPE_KIND_REFERENCE && skd_type_in(r, skd_ir_global_space(global))
			  && skd_type_nonref(r) == global->symbol.type;
	}
	case SKD_IR_SLOT: {
		const SKDIRInst* const def = skd_ir_operand_def(verify->function, inst, 0);
		if (!def || skd_ir_opcode(def) != SKD_IR_GLOBAL) {
			return false;
		}
		const SKDIRGlobal* const global = skd_slice_load(verify->module->globals, skd_ir_index(def, 0));
		return global->binding.kind == SKD_IR_BIND_HEAP;
	}
	case SKD_IR_CALL: {
		const SKDUint32 id = skd_ir_index(inst, 0);
		const SKDType* const callee = skd_slice_load(verify->module->functions, id)->symbol.type;
		const SKDLength n_params = skd_slice_length(skd_type_params(callee));
		return callee->kind == SKD_TYPE_KIND_SIGNATURE
		    && skd_slice_length(skd_type_generics(callee)) == 0
		    && skd_type_arguments(callee) == n_params
		    && skd_ir_verify_wants(verify, inst, 1, 1 + skd_ir_call_operands(SKD_IR_CALL, callee))
		    && skd_ir_verify_returns(verify, inst, skd_type_result(callee));
	}
	case SKD_IR_RETURN: {
		const SKDType* const result = skd_type_result(verify->function->symbol.type);
		return skd_ir_verify_wants(verify, inst, 0,
		                           result->kind == SKD_TYPE_KIND_TUPLE ? skd_type_length(result) : 1);
	}
	default: return true;
	}
}

static SKDBool skd_ir_verify_typing(SKDIRVerify* verify, const SKDIRInst* inst) {
	const SKDUint32 opcode = skd_ir_opcode(inst);
	const SKDUint32 results = (SKDUint32)skd_vec_length(verify->results);
	const SKDLength count = skd_vec_length(verify->operands);
	// Out of range results are reported later, once results are defined.
	for (SKDUint32 i = 0; i < results; i++) {
		if (!verify->results[i]) {
			return true;
		}
	}
	const SKDType* const named = skd_ir_names_type(opcode)
		? skd_slice_load(verify->module->named, skd_ir_index(inst, 0))
		: SKD_NULLPTR;
	const SKDIRInstTypes types = { verify->operands, verify->results, named, opcode, count, results };
	return skd_ir_verify_literals(verify, inst) && skd_ir_check_typing(&types)
	    && skd_ir_verify_context(verify, inst);
}

static SKDBool skd_ir_verify_has_generic_type(const SKDIRVerify* verify, const SKDIRInst* inst) {
	const SKDType* const returns = skd_type_result(verify->function->symbol.type);
	for (SKDLength n = skd_vec_length(verify->results), i = 0; i < n; i++) {
		if (verify->results[i] && skd_type_is_generic(verify->results[i])) {
			return true;
		}
	}
	for (SKDLength n = skd_vec_length(verify->operands), i = 0; i < n; i++) {
		const SKDType* const type = verify->operands[i].type;
		if (type && skd_type_is_generic(type)) {
			return true;
		}
	}
	return skd_ir_opcode(inst) == SKD_IR_RETURN && skd_type_is_generic(returns);
}

static SKDBool skd_ir_verify_operand_types(SKDIRVerify* verify, const SKDIRInst* inst) {
	const SKDIRFunction* const fn = verify->function;
	const SKDUint32 opcode = skd_ir_opcode(inst);
	const SKDIRValues operands = skd_ir_operands(inst);
	const SKDLength n_operands = skd_slice_length(operands);
	const SKDUint32 idx = n_operands != 0 ? *skd_slice_data(operands) : 0;
	skd_ir_verify_view(verify, inst);
	switch (opcode) {
	case SKD_IR_CALL_CONST: {
		const SKDType* const callee = skd_ir_callee_type(verify->module, fn, inst);
		return n_operands == 1 + skd_ir_call_operands(opcode, callee)
		    && skd_ir_verify_literals(verify, inst);
	}
	case SKD_IR_PICK_CONST: {
		const SKDUint32 count = (SKDUint32)n_operands - 1;
		const SKDType* const type = verify->operands[1].type;
		const SKDUint32 kinds = type ? skd_type_kinds(type) : 0;
		for (SKDUint32 kind = 0; kinds >> kind != 0; kind++) {
			if ((kinds >> kind & 1u) && skd_ir_pick(idx, (SKDScalarKind)kind, count) == SKD_IR_NOP) {
				return false;
			}
		}
		return kinds != 0 && skd_ir_verify_literals(verify, inst);
	}
	default:
		return verify->generic && skd_ir_verify_has_generic_type(verify, inst)
			? skd_ir_verify_literals(verify, inst)
			: skd_ir_verify_typing(verify, inst);
	}
}

static void skd_ir_verify_nested(SKDIRVerify* verify, const SKDIRInst* inst,
                                 SKDIRVerifyOwners owners, SKDIRInsts after)
{
	const SKDIRFunction* const fn = verify->function;
	const SKDIROpcode opcode = skd_ir_opcode(inst);
	const SKDUint32 count = skd_ir_opcode_blocks(opcode);
	const SKDIRBlock* const body = opcode == SKD_IR_LOOP ? skd_ir_block(fn, inst, 0) : SKD_NULLPTR;
	const SKDIRInsts none = { SKD_NULLPTR, 0 };
	SKDIRVerifyOwners inner = owners;
	SKDBitset edges;
	inner.owner = inst;
	inner.depth++;
	if (opcode == SKD_IR_LOOP_CONST) {
		inner.loop_const = inst;
	} else if (opcode != SKD_IR_IF_CONST) {
		inner.loop_const = SKD_NULLPTR;
	}
	inner.region = SKD_MAX(skd_ir_flags(inst), owners.region);
	if (count != 0 && inner.depth > SKD_IR_DEPTH) {
		skd_ir_verify_fail(verify, inst, "nests deeper than a module may");
	} else if (body && (SKDUint64)body->continues + body->breaks > SKD_IR_EDGES) {
		skd_ir_verify_fail(verify, inst, "has more edges than a loop may");
	} else if (body) {
		const SKDIRInsts heads = { skd_slice_data(body->insts), skd_ir_count_phis(body, 0) };
		skd_ir_verify_edge(verify, inst, heads, 0);
		const SKDLength bits = (SKDLength)body->continues + body->breaks;
		skd_bitset_init(verify->ctx, &edges, verify->allocator, bits);
		inner.body = body;
		inner.joins = none;
		inner.exits = after;
		inner.edges = &edges;
	} else if (opcode == SKD_IR_LOOP_CONST && skd_slice_length(after) != 0) {
		skd_ir_verify_fail(verify, inst, "is followed by PHIs");
	} else if (skd_ir_is_if(opcode) || opcode == SKD_IR_LOOP_CONST) {
		inner.joins = after;
	}
	for (SKDUint32 i = 0; i < count; i++) {
		inner.arm = i;
		skd_bitset_mark(&verify->reached, skd_ir_block_of(inst, i));
		skd_ir_verify_block(verify, skd_ir_block(fn, inst, i), inner);
	}
	if (body) {
		const SKDIRInsts heads = { skd_slice_data(body->insts), skd_ir_count_phis(body, 0) };
		for (SKDLength n = (SKDLength)body->continues + body->breaks, i = 0; i < n; i++) {
			if (skd_bitset_test(&edges, i)) {
				continue;
			} else if (i < body->continues) {
				skd_ir_verify_untaken(verify, heads, i + 1);
			} else {
				skd_ir_verify_untaken(verify, after, i - body->continues);
			}
		}
		skd_bitset_fini(&edges);
	}
}

static void skd_ir_verify_phi(SKDIRVerify* verify, const SKDIRInst* phi, const SKDIRInst* construct,
                              SKDBool head, SKDUint32 yields)
{
	const SKDIRFunction* const fn = verify->function;
	const SKDIRValues operands = skd_ir_operands(phi);
	const SKDIROpcode opcode = skd_ir_opcode(construct);
	const SKDIRBlock* const first = skd_ir_block(fn, construct, 0);
	const SKDLength expected = head
		? first->continues + 1
		: (opcode == SKD_IR_LOOP ? first->breaks : 2);
	if (skd_slice_length(operands) != expected) {
		skd_ir_verify_fail(verify, phi, "has the wrong number of values for its edges");
	}
	for (SKDLength n = head || opcode == SKD_IR_LOOP ? 0 : 2, i = 0; i < n; i++) {
		if (!(yields >> i & 1u) && !skd_ir_is_none(skd_ir_operand(phi, i))) {
			skd_ir_verify_fail(verify, phi, "has a value from an arm that never reaches it");
		}
	}
}

static SKDBool skd_ir_verify_is_constant(const SKDIRVerify* verify, const SKDIRInst* inst,
                                         SKDLength first, SKDLength last)
{
	for (SKDLength i = first; i < last; i++) {
		const SKDUint32 value = skd_ir_index(inst, i);
		if (!skd_ir_is_literal_at(inst, i) && !skd_bitset_test(&verify->constant, value)) {
			return false;
		}
	}
	return true;
}

static SKDBool skd_ir_verify_calls_const_fn(const SKDIRVerify* verify, const SKDIRInst* inst) {
	const SKDType* const callee = skd_ir_callee_type(verify->module, verify->function, inst);
	return skd_type_signature(callee)->as.signature.constant;
}

static SKDBool skd_ir_verify_is_compile_time(const SKDIRVerify* verify, const SKDIRInst* inst) {
	const SKDIRFunction* const fn = verify->function;
	const SKDIROpcode opcode = skd_ir_opcode(inst);
	const SKDLength count = skd_slice_length(skd_ir_operands(inst));
	SKDLength first = 0;
	if (opcode == SKD_IR_IV_CONST || skd_ir_loaded_constant(verify->module, fn, inst, &first)) {
		return true;
	} else if (opcode == SKD_IR_CALL || opcode == SKD_IR_CALL_CONST) {
		return skd_ir_verify_calls_const_fn(verify, inst)
		    && skd_ir_verify_is_constant(verify, inst, 1, count);
	} else if (!skd_ir_evaluates(opcode)) {
		return false;
	}
	const SKDType* const type = skd_ir_value_type(fn, skd_ir_result(inst));
	return !skd_type_is_generic(type) && skd_ir_verify_is_constant(verify, inst, 0, count);
}

static void skd_ir_verify_constant(SKDIRVerify* verify, const SKDIRInst* inst) {
	const SKDIRValue result = skd_ir_result(inst);
	if (!verify->generic && !verify->has_const_ops) {
		return;
	} else if (result == SKD_IR_VALUE_NONE) {
		return;
	} else if (skd_ir_result_count(verify->module, verify->function, inst) != 1) {
		return;
	} else if (skd_ir_verify_is_compile_time(verify, inst)) {
		skd_bitset_mark(&verify->constant, result);
	}
}

static const SKDIRInst* skd_ir_verify_loop_iv(const SKDIRFunction* fn, const SKDIRInst* loop) {
	const SKDIRInsts insts = skd_ir_block(fn, loop, 0)->insts;
	const SKDIRInst* const first = skd_slice_length(insts) != 0
		? skd_slice_data(insts)->inst
		: SKD_NULLPTR;
	return first && skd_ir_opcode(first) == SKD_IR_IV_CONST ? first : SKD_NULLPTR;
}

// Calls through a function parameter pass the 'const' arguments of its function type as operands,
// and the instance pass binds them into the function it calls.
static SKDBool skd_ir_verify_passes_constants(const SKDIRVerify* verify, const SKDIRInst* inst) {
	const SKDType* const callee = skd_ir_callee_type(verify->module, verify->function, inst);
	const SKDType* const signature = skd_type_signature(callee);
	SKDLength operand = 1;
	for skd_slice_enumerate(i, skd_type_params(signature)) {
		if (!skd_ir_is_passed(callee, i)) {
			continue;
		} else if (skd_type_is_const_param_at(signature, i)
		        && !skd_ir_verify_is_constant(verify, inst, operand, operand + 1))
		{
			return false;
		}
		operand++;
	}
	return true;
}

static SKDBool skd_ir_verify_offsets(const SKDIRVerify* verify, const SKDIRInst* inst) {
	const SKDLength count = skd_slice_length(skd_ir_operands(inst));
	for (SKDLength i = 0; i < SKD_IR_IMAGE_OPERAND_COUNT; i++) {
		const SKDIRImageOperandRow* const row = &SKD_IR_IMAGE_OPERANDS[i];
		const SKDLength operand = skd_ir_image_operand(inst, (SKDIRImageOperand)row->bit);
		if (row->constant && operand != count
		 && !skd_ir_is_constant_operand(verify->function, inst, operand))
		{
			return false;
		}
	}
	return true;
}

static void skd_ir_verify_compile_time(SKDIRVerify* verify, const SKDIRInst* inst,
                                       SKDIRVerifyOwners owners)
{
	const SKDIRFunction* const fn = verify->function;
	const SKDIROpcode opcode = skd_ir_opcode(inst);
	const SKDUint32 decided = SKD_IR_OPCODES[opcode].decided;
	const SKDIRInst* const iv = owners.loop_const
		? skd_ir_verify_loop_iv(fn, owners.loop_const)
		: SKD_NULLPTR;
	for (SKDLength i = 0; decided >> i != 0; i++) {
		if ((decided >> i & 1u) != 0 && !skd_ir_verify_is_constant(verify, inst, i, i + 1)) {
			skd_ir_verify_fail_at(verify, inst, "expected a compile-time value but found",
			                      skd_ir_index(inst, i));
		}
	}
	if (opcode == SKD_IR_LOOP_CONST && !skd_ir_verify_loop_iv(fn, inst)) {
		skd_ir_verify_fail(verify, inst, "has no 'iv.const' at the top of its body");
	} else if (opcode == SKD_IR_CALL_CONST && !skd_ir_verify_passes_constants(verify, inst)) {
		skd_ir_verify_fail(verify, inst, "has a 'const' argument that is not a compile-time value");
	} else if (opcode == SKD_IR_IV_CONST && (owners.owner != owners.loop_const || iv != inst)) {
		skd_ir_verify_fail(verify, inst, "is not at the top of a 'loop.const'");
	} else if (opcode == SKD_IR_LATCH_CONST
	        && (!iv || skd_ir_is_literal_at(inst, 0) || skd_ir_index(inst, 0) != skd_ir_result(iv)))
	{
		skd_ir_verify_fail(verify, inst,
			"has a first operand that is not the variable of its 'loop.const'");
	} else if (skd_ir_is_masked(opcode) && !skd_ir_verify_offsets(verify, inst)) {
		skd_ir_verify_fail(verify, inst, "has an offset that is not a compile-time value");
	}
}

static void skd_ir_verify_insts(SKDIRVerify* verify, const SKDIRBlock* block,
                                SKDIRVerifyOwners owners, SKDBool head)
{
	const SKDIRFunction* const fn = verify->function;
	const SKDIRInst* const owner = owners.owner;
	const SKDIRInsts insts = block->insts;
	const SKDIRInst* const last = skd_ir_block_tail(block);
	const SKDBool falls = !last || skd_ir_falls_through(fn, last);
	const SKDLength allocas = block == skd_ir_body(fn) ? skd_ir_count_allocas(block) : 0;
	const SKDIRInst* before = SKD_NULLPTR;
	const SKDIRInst* prev = SKD_NULLPTR;
	SKDUint32 yields = ~0u;
	if (block->fast >> SKD_IR_FAST_COUNT) {
		skd_ir_verify_fail(verify, owner, "has a block with unknown fast-math flags");
	} else if (falls && owner) {
		skd_ir_verify_fail(verify, owner, "has a block that doesn't end in a jump");
	} else if (falls) {
		skd_ir_verify_report(verify, "its body", "doesn't end in a jump");
	}
	for skd_slice_enumerate(i, insts) {
		const SKDIRInst* const inst = skd_slice_addr(insts, i)->inst;
		const SKDIROpcode opcode = skd_ir_opcode(inst);
		const SKDIRInst* const construct = head ? owner : before;
		if (prev && !skd_ir_falls_through(fn, prev)) {
			skd_ir_verify_fail(verify, inst, "comes after the end of its block");
		} else if (opcode == SKD_IR_ALLOCA && i >= allocas) {
			skd_ir_verify_fail(verify, inst, "isn't with the allocas at the top of the body");
		} else if (opcode == SKD_IR_PHI && !head && !before) {
			skd_ir_verify_fail(verify, inst, "isn't right after an if or loop, or first in a loop body");
		} else if (opcode == SKD_IR_PHI) {
			const SKDBool arms = !head && skd_ir_opcode_blocks(skd_ir_opcode(construct)) == 2;
			if (arms && yields == ~0u) {
				yields = skd_ir_block_yields(fn, skd_ir_block(fn, construct, 0))
				       | (SKDUint32)skd_ir_block_yields(fn, skd_ir_block(fn, construct, 1)) << 1;
			}
			skd_ir_verify_phi(verify, inst, construct, head, yields);
		} else {
			head = false;
			before = skd_ir_opcode_blocks(opcode) != 0 ? inst : SKD_NULLPTR;
			yields = ~0u;
		}
		const SKDLength joins = before == inst ? skd_ir_count_phis(block, i + 1) : 0;
		const SKDIRInsts after = { skd_slice_data(insts) + i + 1, joins };
		// Results are checked only after the nested blocks. Inside an if or loop, the results of that
		// same if or loop are not in scope yet.
		skd_ir_verify_uses(verify, inst);
		skd_ir_verify_jump(verify, inst, owners);
		skd_ir_verify_index(verify, inst, owners.region);
		if (!skd_ir_verify_operand_types(verify, inst)) {
			skd_ir_verify_fail(verify, inst, "has operands or results its opcode does not allow");
		} else if (opcode == SKD_IR_BARRIER && owners.region > skd_ir_index(inst, 0)) {
			skd_ir_verify_fail(verify, inst, "is in a region less uniform than its execution scope");
		}
		skd_ir_verify_compile_time(verify, inst, owners);
		skd_ir_verify_nested(verify, inst, owners, after);
		skd_ir_verify_defines(verify, inst);
		skd_ir_verify_constant(verify, inst);
		prev = inst;
	}
}

static void skd_ir_verify_block(SKDIRVerify* verify, const SKDIRBlock* block,
                                SKDIRVerifyOwners owners)
{
	const SKDIRFunction* const fn = verify->function;
	const SKDLength mark = skd_vec_length(verify->scope);
	SKDBool head = owners.owner && skd_ir_opcode(owners.owner) == SKD_IR_LOOP;
	for (; block; block = skd_ir_next(fn, block), head = false) {
		const SKDIRInst* const tail = skd_ir_block_tail(block);
		skd_ir_verify_insts(verify, block, owners, head);
		if (skd_ir_opcode(tail) == SKD_IR_BR) {
			skd_bitset_mark(&verify->reached, *skd_slice_data(skd_ir_operands(tail)));
		}
	}
	// Everything defined in this block goes out of scope as it closes. Nested blocks may still use
	// those values, unlike siblings or anything after the owner.
	for (SKDLength n = skd_vec_length(verify->scope), i = mark; i < n; i++) {
		skd_bitset_clear(&verify->defined, verify->scope[i]);
	}
	skd_vec_resize(verify->ctx, verify->scope, mark);
}

static void skd_ir_verify_entry(SKDIRVerify* verify, SKDIRValue arg, const SKDType* want) {
	skd_ir_verify_define(verify, SKD_NULLPTR, arg);
	if (skd_ir_value_type(verify->function, arg) != want) {
		skd_ir_verify_report(verify, "its body",
			"has arguments of other types than its type's parameters");
	}
}

static void skd_ir_verify_args(SKDIRVerify* verify) {
	const SKDIRFunction* const fn = verify->function;
	const SKDType* const type = fn->symbol.type;
	const SKDTypes params = skd_type_params(type);
	const SKDArgs generics = skd_type_generics(type);
	const SKDLength constants = skd_type_constants(type);
	SKDLength at = constants;
	if (skd_slice_length(fn->args) != constants + skd_type_arguments(type)) {
		skd_ir_verify_report(verify, "its body", "has a different number of arguments than its type");
	}
	for (SKDLength n = skd_slice_length(generics), i = 0, j = 0; i < n; i++) {
		if (!skd_type_is_constant(skd_slice_load(generics, i))) {
			continue;
		}
		const SKDIRValue arg = skd_slice_load(fn->args, j++);
		skd_ir_verify_entry(verify, arg, skd_type_param_type(skd_slice_addr(generics, i)->type));
		skd_bitset_mark(&verify->constant, arg);
	}
	for skd_slice_enumerate(i, params) {
		if (skd_type_is_static(type, i)) {
			continue;
		}
		skd_ir_verify_entry(verify, skd_slice_load(fn->args, at++), skd_slice_load(params, i));
	}
}

static SKDBool skd_ir_verify_binding(SKDIRBinding binding, const SKDType* type, SKDIRStage stage,
                                     SKDBool output)
{
	const SKDIRBind kind = (SKDIRBind)binding.kind;
	const SKDIRBuiltin builtin = (SKDIRBuiltin)binding.number;
	if (kind >= SKD_IR_BIND_COUNT || binding.interpolate >= SKD_IR_INTERPOLATE_COUNT
	 || binding.index > (kind == SKD_IR_BIND_COLOR && binding.number == 0))
	{
		return false;
	} else if (kind == SKD_IR_BIND_BUILTIN && binding.number >= SKD_IR_BUILTIN_COUNT) {
		return false;
	} else if (kind == SKD_IR_BIND_BUILTIN && !skd_ir_builtin_fits(builtin, type)) {
		return false;
	} else if (!skd_ir_bind_allowed(kind, builtin, stage, output)) {
		return false;
	} else if (output) {
		return true;
	}
	return skd_ir_bind_row(kind)->set == SKD_IR_SET_NONE && type->kind != SKD_TYPE_KIND_REFERENCE
	    && !skd_type_is_handle(type);
}

static SKDBool skd_ir_verify_bindings(SKDIRVerify* verify, const SKDIRFunction* fn,
                                      SKDIRBindings bindings, SKDTypes types, SKDBool output)
{
	SKDBool apart = true;
	SKDUint32 other = 0;
	SKDLength distances = 0;
	skd_table_clear(&verify->slots);
	for skd_slice_enumerate(i, bindings) {
		const SKDIRBinding binding = skd_slice_load(bindings, i);
		const SKDIRBind kind = (SKDIRBind)binding.kind;
		const SKDIRBuiltin builtin = (SKDIRBuiltin)binding.number;
		const SKDType* const type = skd_slice_load(types, i);
		const SKDBool fits = skd_ir_verify_binding(binding, type, (SKDIRStage)fn->stage, output);
		if (fits && kind == SKD_IR_BIND_BUILTIN && skd_ir_builtin_row(builtin)->length != 0) {
			distances += skd_type_length(type);
		}
		if (!fits || distances > SKD_IR_DISTANCE_LIMIT) {
			skd_ir_verify_fail(verify, SKD_NULLPTR, "don't fit the function's stage and type");
		}
		const SKDUint32 slot = binding.number + binding.index;
		if (!skd_ir_bind_occupy(verify->ctx, &verify->slots, kind, slot, type, i, &other)) {
			apart = false;
		}
	}
	return apart;
}

static SKDBool skd_ir_verify_count(SKDArg arg, SKDUint64 least, SKDUint64 most) {
	const SKDUint64 count = skd_arg_count(arg);
	if (!skd_arg_has_value(arg)) {
		return skd_type_counts(arg.type);
	}
	return arg.type == &SKD_TYPE_U32 && skd_slice_length(arg.value) == 1 && count >= least
	    && count <= most;
}

static SKDBool skd_ir_verify_leaves(const SKDType* type, const SKDUint64* values, SKDLength* at) {
	const SKDType* const scalar = skd_type_underlying(type);
	if (scalar->kind == SKD_TYPE_KIND_SCALAR) {
		const SKDUint64 value = values[*at];
		(*at)++;
		return skd_ir_is_canonical(scalar, value);
	}
	for (SKDLength n = skd_type_length(type), i = 0; i < n; i++) {
		if (!skd_ir_verify_leaves(skd_type_member(type, i), values, at)) {
			return false;
		}
	}
	return true;
}

static SKDBool skd_ir_verify_inputs(const SKDType* type) {
	SKDUint32 context = 0;
	for skd_slice_enumerate(i, type->parts) {
		if (skd_type_input(type, i, &context)
		 && !skd_ir_context_fits((SKDIRContext)context, skd_slice_load(type->parts, i)))
		{
			return false;
		}
	}
	return true;
}

static SKDBool skd_ir_verify_feature(const SKDType* type) {
	for skd_slice_each(const SKDType* const, part, type->parts) {
		const SKDTypeKind kind = (*part)->kind;
		const SKDBool flag = kind == SKD_TYPE_KIND_SCALAR
		                  && (*part)->as.scalar.kind == SKD_SCALAR_KIND_BOOL;
		if (!flag && kind != SKD_TYPE_KIND_ENUM && kind != SKD_TYPE_KIND_DOMAIN) {
			return false;
		}
	}
	return true;
}

static SKDBool skd_ir_verify_param_type(const SKDType* param) {
	const SKDLength n = skd_slice_length(param->parts);
	if (n == 0) {
		return true;
	} else if (n != 1 || param->as.param.bound != SKD_BOUND_ANY) {
		return false;
	}
	const SKDType* const held = skd_type_param_type(param);
	if (held->kind == SKD_TYPE_KIND_SIGNATURE) {
		return true;
	}
	return !skd_type_is_generic(held) && skd_const_bounded(held) && held->leaves != 0
	    && held->kind != SKD_TYPE_KIND_FUNCTION && held->kind != SKD_TYPE_KIND_REFERENCE
	    && held->kind != SKD_TYPE_KIND_TUPLE;
}

static SKDBool skd_ir_verify_range(SKDScalarType scalar, SKDRange range) {
	if (scalar.kind != SKD_SCALAR_KIND_FLOAT) {
		return skd_type_domain_compare(scalar, range.high, range.low) >= 0;
	}
	return range.low == range.high && !skd_f32_is_nan((SKDUint32)range.low)
	    && (skd_f32_from_bits((SKDUint32)range.low) != 0.0f || range.low == 0);
}

// Check that ranges of a scalar have canonical bounds and are sorted with gaps between them.
static SKDBool skd_ir_verify_ranges(const SKDType* scalar, SKDRanges ranges) {
	const SKDScalarType kind = skd_type_scalar_of(scalar);
	const SKDBool real = kind.kind == SKD_SCALAR_KIND_FLOAT;
	for skd_slice_enumerate(i, ranges) {
		const SKDRange range = skd_slice_load(ranges, i);
		const SKDRange last = skd_slice_load(ranges, i ? i - 1 : 0);
		const SKDBool after = i == 0
		                   || (skd_type_domain_compare(kind, last.high, range.low) < 0
		                    && (real || last.high + 1 != range.low));
		if (!skd_ir_is_canonical(scalar, range.low) || !skd_ir_is_canonical(scalar, range.high)
		 || !after || !skd_ir_verify_range(kind, range))
		{
			return false;
		}
	}
	return true;
}

static SKDBool skd_ir_verify_values(const SKDType* param) {
	const SKDRanges values = param->as.param.values;
	const SKDLength count = skd_slice_length(values);
	return count <= SKD_TYPE_SPANS && (count == 0 || skd_type_counts(param))
	    && skd_ir_verify_ranges(&SKD_TYPE_U32, values);
}

static SKDBool skd_ir_verify_domain(const SKDType* domain) {
	const SKDType* const underlying = *skd_slice_data(domain->parts);
	const SKDRanges ranges = domain->as.domain.ranges;
	const SKDUint64* const positions = domain->as.domain.positions;
	const SKDBool real = skd_type_scalar_of(underlying).kind == SKD_SCALAR_KIND_FLOAT;
	if (skd_slice_length(ranges) == 0 || positions[0] != 0
	 || !skd_ir_verify_ranges(underlying, ranges))
	{
		return false;
	}
	for skd_slice_enumerate(i, ranges) {
		const SKDRange range = skd_slice_load(ranges, i);
		const SKDUint64 span = real ? 1 : range.high - range.low + 1;
		if (positions[i + 1] != skd_type_domain_advance(positions[i], span)) {
			return false;
		}
	}
	return true;
}

static SKDBool skd_ir_verify_order(const SKDType* enumeration) {
	const SKDEnumerator* const enums = skd_slice_data(enumeration->as.enumeration.enums);
	const SKDUint32* const order = enumeration->as.enumeration.order;
	for (SKDLength n = skd_slice_length(enumeration->as.enumeration.enums), i = 0; i < n; i++) {
		const SKDUint32 last = order[i ? i - 1 : 0];
		const SKDUint32 at = order[i];
		if (at >= n || (i != 0 && (enums[last].value > enums[at].value
		                        || (enums[last].value == enums[at].value && last >= at))))
		{
			return false;
		}
	}
	return true;
}

static SKDBool skd_ir_verify_enum_names(const SKDType* enumeration) {
	for skd_slice_each(const SKDEnumerator, elem, enumeration->as.enumeration.enums) {
		if (!skd_ir_verify_is_identifier(elem->name)) {
			return false;
		}
	}
	return skd_ir_verify_is_name(enumeration->as.enumeration.name);
}

static SKDBool skd_ir_verify_field_names(const SKDType* structure) {
	for skd_slice_enumerate(i, structure->parts) {
		if (!skd_ir_verify_is_identifier(structure->as.structure.names[i])) {
			return false;
		}
	}
	return skd_ir_verify_is_name(structure->as.structure.name);
}

static SKDBool skd_ir_verify_first(const SKDTypeKindRow* row, const SKDType* first) {
	const SKDUint32 kinds = skd_type_kinds(first);
	return (row->first >> first->kind & 1u) != 0
	    && (row->lanes == 0 || (kinds != 0 && (kinds & ~row->lanes) == 0));
}

static SKDBool skd_ir_verify_kind(const SKDType* type) {
	const SKDTypeKindRow* const row = &SKD_TYPE_KINDS[type->kind];
	const SKDType* const* const p = skd_slice_data(type->parts);
	const SKDArg* const a = skd_slice_data(type->args);
	const SKDLength n = skd_slice_length(type->parts);
	const SKDLength m = skd_slice_length(type->args);
	if (n != 0 && !skd_ir_verify_first(row, p[0])) {
		return false;
	} else if (row->high != 0 && !skd_ir_verify_count(a[0], row->low, row->high)) {
		return false;
	}
	switch (type->kind) {
	case SKD_TYPE_KIND_PARAM:
		return skd_ir_verify_param_type(type) && skd_ir_verify_values(type)
		    && skd_ir_verify_is_identifier(type->as.param.name);
	case SKD_TYPE_KIND_FUNCTION:
		return skd_slice_length(skd_type_generics(p[0])) == 0
		    && skd_ir_verify_is_name(type->as.function);
	case SKD_TYPE_KIND_TABLE:
		return (p[0]->kind != SKD_TYPE_KIND_DOMAIN || skd_type_domain_count(p[0]) <= 0xffffffffu)
		    && skd_type_key_count(p[0]) != 0;
	case SKD_TYPE_KIND_ENUM: return skd_ir_verify_order(type) && skd_ir_verify_enum_names(type);
	case SKD_TYPE_KIND_DOMAIN:
		return skd_ir_verify_domain(type) && skd_ir_verify_is_name(type->as.domain.name);
	case SKD_TYPE_KIND_STRUCT:
		return (!skd_type_is_generic(type) || m != 0) && skd_ir_verify_inputs(type)
		    && skd_ir_verify_field_names(type)
		    && (!skd_type_is_feature(type) || skd_ir_verify_feature(type));
	case SKD_TYPE_KIND_REFERENCE:
		return !skd_type_in(type, SKD_SPACE_IMAGE)
		    || skd_ir_verify_first(&SKD_TYPE_KINDS[SKD_TYPE_KIND_IMAGE], p[0]);
	case SKD_TYPE_KIND_SIGNATURE: {
		const SKDLength arity = type->as.signature.arity;
		return arity <= SKD_IR_PARAMS
		    && type->as.signature.contexts <= arity
		    && (arity >= 64 || type->as.signature.consts >> arity == 0);
	}
	case SKD_TYPE_KIND_TUPLE: return n <= SKD_IR_LIMIT;
	case SKD_TYPE_KIND_IMAGE: {
		const SKDImageType* const image = &type->as.image;
		const SKDImageDimension dimension = skd_type_dimension_row(image->dimensions);
		const SKDUint64 samples = skd_arg_count(a[1]);
		const SKDBool power = (samples & (samples - 1)) == 0;
		const SKDBool layering = image->layered
			? SKD_IMAGE_DIMENSIONS[dimension].layered && skd_ir_verify_count(a[0], 0, 0x7fffffff)
			: skd_arg_has_value(a[0]) && skd_ir_verify_count(a[0], 0, 0);
		const SKDBool sampling = image->multisampled
			? SKD_IMAGE_DIMENSIONS[dimension].multisampled && image->kind != SKD_IMAGE_SAMPLED
			  && skd_ir_verify_count(a[1], 0, SKD_IR_SAMPLE_LIMIT) && power
			: skd_arg_has_value(a[1]) && skd_ir_verify_count(a[1], 0, 0);
		const SKDBool texel = p[0]->kind != SKD_TYPE_KIND_SCALAR || p[0]->as.scalar.bits == 32;
		return texel && layering && sampling;
	}
	default: return true;
	}
}

static SKDBool skd_ir_verify_type(SKDIRVerify* verify, const SKDType* type, SKDBool top);

static SKDBool skd_ir_verify_unique(SKDIRVerify* verify, const SKDType* type) {
	const SKDString name = skd_type_nominal_name(type);
	SKDUint32 found = 0;
	if (!skd_type_is_nominal(type)) {
		return true;
	} else if (skd_set_find(skd_string, &verify->nominals, name, &found)) {
		return false;
	}
	skd_set_insert(verify->ctx, skd_string, &verify->nominals, name);
	return true;
}

// Args are counts for kinds with a fixed number of args and are checked in skd_ir_verify_kind.
// Otherwise args are values.
static SKDBool skd_ir_verify_arg(SKDIRVerify* verify, const SKDType* type, SKDLength index) {
	const SKDArg arg = skd_slice_load(type->args, index);
	SKDLength at = 0;
	if (!skd_ir_verify_type(verify, arg.type, false)) {
		return false;
	} else if (SKD_TYPE_KINDS[type->kind].args != SKD_TYPE_ANY_COUNT) {
		return true;
	} else if (!skd_arg_has_value(arg)) {
		return arg.type->kind != SKD_TYPE_KIND_SIGNATURE && arg.type->kind != SKD_TYPE_KIND_TUPLE;
	}
	return !skd_type_is_generic(arg.type) && skd_const_bounded(arg.type)
	    && skd_slice_length(arg.value) == arg.type->leaves
	    && skd_ir_verify_leaves(arg.type, skd_slice_data(arg.value), &at);
}

// Every part of a type is visited. Types loaded from an image are not to be trusted. Any of them
// can be null, garbage, or even contain itself. Shared types are checked the first time they are
// seen.
static SKDBool skd_ir_verify_has_valid_layout(const SKDType* type) {
	const SKDLayoutRule rule = skd_type_layout(type);
	if (rule == SKD_LAYOUT_NONE) {
		return true;
	} else if (type->as.structure.flags & SKD_STRUCT_BOUND) {
		return false;
	}
	for skd_slice_each(const SKDType* const, part, type->parts) {
		const SKDType* const leaf = skd_type_unarray(*part);
		if (leaf->kind == SKD_TYPE_KIND_STRUCT && skd_type_layout(leaf) != rule) {
			return false;
		} else if (!skd_layout_fits(*part, rule)) {
			return false;
		}
	}
	return true;
}

static SKDBool skd_ir_verify_type(SKDIRVerify* verify, const SKDType* type, SKDBool top) {
	const SKDLength idx = skd_vec_length(verify->types.values);
	SKDUint32 found = 0;
	if (!type || type->size > SKD_TYPE_SIZE_LIMIT
	 || (top && (skd_type_is_const_param(type) || skd_type_is_space(type))))
	{
		return false;
	} else if (skd_map_find(skd_pointer, &verify->types, type, &found)) {
		return verify->types.values[found];
	}
	skd_map_insert(verify->ctx, skd_pointer, &verify->types, type, false);
	if (!skd_ir_verify_unique(verify, type) || !skd_ir_verify_has_valid_layout(type)) {
		return false;
	} else if (type->kind == SKD_TYPE_KIND_SIGNATURE
	        && type->as.signature.arity >= skd_slice_length(type->parts))
	{
		return false;
	}
	for skd_slice_enumerate(i, type->parts) {
		const SKDType* const part = skd_slice_load(type->parts, i);
		const SKDBool param = (type->kind == SKD_TYPE_KIND_SIGNATURE && i != 0
		                    && i <= type->as.signature.arity)
		                   || (skd_type_is_function(type) && i == 0);
		const SKDBool referred = type->kind == SKD_TYPE_KIND_REFERENCE && i == 1;
		if (!skd_ir_verify_type(verify, part, false)
		 || (part->kind == SKD_TYPE_KIND_SIGNATURE && !param)
		 || (part->kind == SKD_TYPE_KIND_TUPLE && (type->kind != SKD_TYPE_KIND_SIGNATURE || i != 0))
		 || skd_type_is_const_param(part) || skd_type_is_space(part) != referred)
		{
			return false;
		}
	}
	for skd_slice_enumerate(i, type->args) {
		if (!skd_ir_verify_arg(verify, type, i)) {
			return false;
		}
	}
	const SKDBool valid = skd_ir_verify_kind(type);
	verify->types.values[idx] = valid;
	return valid;
}

static SKDBool skd_ir_verify_in_scope(SKDIRVerify* verify, const SKDType* type, SKDArgs generics) {
	SKDUint32 found = 0;
	if (!skd_type_is_generic(type) || skd_set_find(skd_pointer, &verify->scoped, type, &found)) {
		return true;
	}
	skd_set_insert(verify->ctx, skd_pointer, &verify->scoped, type);
	if (type->kind == SKD_TYPE_KIND_PARAM) {
		return type->as.param.index < skd_slice_length(generics)
		    && skd_slice_addr(generics, type->as.param.index)->type == type;
	}
	for skd_slice_each(const SKDType* const, elem, type->parts) {
		if (!skd_ir_verify_in_scope(verify, *elem, generics)) {
			return false;
		}
	}
	for skd_slice_each(const SKDArg, elem, type->args) {
		if (!skd_ir_verify_in_scope(verify, elem->type, generics)) {
			return false;
		}
	}
	return true;
}

static SKDBool skd_ir_verify_generics(SKDIRVerify* verify, const SKDType* type) {
	const SKDArgs generics = skd_type_generics(type);
	skd_set_clear(&verify->scoped);
	for skd_slice_enumerate(i, generics) {
		const SKDArg param = skd_slice_load(generics, i);
		if (skd_arg_has_value(param) || param.type->kind != SKD_TYPE_KIND_PARAM
		 || param.type->as.param.index != i)
		{
			return false;
		}
	}
	return skd_ir_verify_in_scope(verify, type, generics);
}

static SKDBool skd_ir_verify_function_generics(SKDIRVerify* verify, const SKDIRFunction* fn) {
	const SKDArgs generics = skd_type_generics(fn->symbol.type);
	if (!verify->generic && !skd_type_is_generic(fn->symbol.type)) {
		return true;
	} else if (!verify->generic && fn->opcode == SKD_IR_NOP) {
		return false;
	} else if (!skd_ir_verify_generics(verify, fn->symbol.type)) {
		return false;
	}
	for (SKDLength n = skd_slice_length(fn->values), i = 1; i < n; i++) {
		if (!skd_ir_verify_in_scope(verify, skd_slice_addr(fn->values, i)->type, generics)) {
			return false;
		}
	}
	for skd_slice_each(const SKDIRCallee, elem, fn->callees) {
		if (!skd_ir_verify_in_scope(verify, elem->type, generics)) {
			return false;
		}
	}
	return true;
}

static SKDBool skd_ir_verify_param_arg(const SKDType* param, SKDArg bound) {
	const SKDRanges values = param->as.param.values;
	const SKDUint64 count = skd_arg_count(bound);
	if (!skd_type_is_const_param(param)) {
		return !skd_arg_has_value(bound);
	} else if (!skd_arg_has_value(bound)) {
		return skd_type_param_type(bound.type) == skd_type_param_type(param);
	} else if (!skd_type_counts(param)) {
		return bound.type == skd_type_param_type(param);
	} else if (!skd_ir_verify_count(bound, 0, 0xffffffffu)) {
		return false;
	} else if (skd_slice_length(values) == 0) {
		return true;
	}
	for skd_slice_each(const SKDRange, range, values) {
		if (count >= range->low && count <= range->high) {
			return true;
		}
	}
	return false;
}

static SKDBool skd_ir_verify_binds(SKDIRVerify* verify, const SKDType* pattern, const SKDType* type)
{
	const SKDArgs generics = skd_type_generics(pattern);
	skd_vec_resize(verify->ctx, verify->bindings, skd_slice_length(generics));
	for skd_slice_enumerate(i, generics) {
		verify->bindings[i] = skd_arg_of(SKD_NULLPTR);
	}
	if (!skd_type_deduce(verify->ctx, pattern, type, verify->bindings)) {
		return false;
	}
	for skd_slice_enumerate(i, generics) {
		const SKDType* const param = skd_slice_addr(generics, i)->type;
		const SKDArg bound = verify->bindings[i];
		if (!bound.type || !skd_arg_allows(param, bound) || !skd_ir_verify_param_arg(param, bound)) {
			return false;
		} else if (!skd_type_is_function(param)) {
			continue;
		}
		const SKDType* const have = skd_type_signature(bound.type);
		if (!skd_type_deduce(verify->ctx, skd_type_signature(param), have, verify->bindings)) {
			return false;
		}
	}
	return true;
}

static SKDBool skd_ir_verify_is_instance_signature(const SKDType* type, const SKDType* instance) {
	const SKDTypes params = skd_type_params(type);
	const SKDTypes wanted = skd_type_params(instance);
	SKDLength at = 0;
	if (skd_slice_length(params) != skd_type_arguments(instance)
	 || skd_type_result(type) != skd_type_result(instance))
	{
		return false;
	}
	for skd_slice_enumerate(i, wanted) {
		if (skd_type_is_static(instance, i)) {
			continue;
		} else if (skd_slice_load(params, at) != skd_slice_load(wanted, i)) {
			return false;
		}
		at++;
	}
	return true;
}

static SKDBool skd_ir_verify_imported(const SKDIRVerify* verify, SKDString name) {
	const SKDLength split = skd_string_index(name, ':');
	const SKDString module = skd_string_slice(name, 0, split);
	SKDUint32 found = 0;
	return split < skd_string_length(name) && skd_ir_verify_is_name(name)
	    && skd_set_find(skd_string, &verify->imports, module, &found);
}

static SKDBool skd_ir_verify_file(const SKDIRVerify* verify, SKDUint32 file) {
	return file == SKD_IR_FILE_NONE || file < skd_slice_length(verify->module->files);
}

static SKDBool skd_ir_verify_writes_depth(const SKDIRFunction* fn) {
	for skd_slice_each(const SKDIRBinding, binding, fn->outputs) {
		if (binding->kind == SKD_IR_BIND_BUILTIN && binding->number == SKD_IR_BUILTIN_DEPTH) {
			return true;
		}
	}
	return false;
}

static void skd_ir_verify_header(SKDIRVerify* verify) {
	const SKDIRModule* const module = verify->module;
	verify->owner = module->name;
	if (skd_string_length(module->name) != 0 && !skd_ir_verify_is_identifier(module->name)) {
		skd_ir_verify_report(verify, "its module name", "isn't an identifier");
	}
	for skd_slice_each(const SKDString, elem, module->imports) {
		verify->owner = *elem;
		if (!skd_ir_verify_is_identifier(*elem)) {
			skd_ir_verify_report(verify, "an import", "isn't an identifier");
		}
		skd_set_insert(verify->ctx, skd_string, &verify->imports, *elem);
	}
	for skd_slice_each(const SKDType* const, elem, module->named) {
		if (!skd_ir_verify_type(verify, *elem, true)) {
			skd_ir_verify_report(verify, "its type table", "has a type that is damaged");
		}
	}
	for skd_slice_each(const SKDIRAlias, alias, module->aliases) {
		const SKDIRSymbol* const symbol = &alias->symbol;
		const SKDType* const type = symbol->type;
		verify->owner = symbol->name;
		if (!skd_ir_verify_is_unqualified(symbol->name)) {
			skd_ir_verify_report(verify, "an exported type", "has no unqualified name");
		} else if (!skd_ir_verify_type(verify, type, true)
		        || (skd_type_is_generic(type) && (type->kind != SKD_TYPE_KIND_STRUCT
		         || !skd_ir_verify_generics(verify, type))))
		{
			skd_ir_verify_report(verify, "an exported type", "is damaged");
		} else if (!skd_ir_verify_file(verify, symbol->file)) {
			skd_ir_verify_report(verify, "an exported type's file", "is none in the file table");
		}
	}
}

static SKDBool skd_ir_verify_instance(SKDIRVerify* verify, const SKDIRFunction* fn) {
	const SKDIRFunctions templates = verify->module->templates;
	const SKDType* const instance = fn->instance;
	if ((fn->template_id == SKD_IR_TEMPLATE_NONE) != !instance) {
		return false;
	} else if (!instance) {
		return true;
	} else if (fn->template_id >= skd_slice_length(templates)) {
		return false;
	} else if (!skd_ir_verify_type(verify, instance, true) || skd_type_is_generic(instance)) {
		return false;
	}
	const SKDType* const pattern = skd_slice_load(templates, fn->template_id)->symbol.type;
	return skd_ir_verify_binds(verify, pattern, instance)
	    && skd_ir_verify_is_instance_signature(fn->symbol.type, instance);
}

static void skd_ir_verify_signature(SKDIRVerify* verify, const SKDIRFunction* fn) {
	const SKDIRValueInfos values = fn->values;
	const SKDBool primitive = fn->opcode != SKD_IR_NOP || fn->intrinsic != SKD_IR_INTRINSIC_NONE;
	const SKDType* const signature = fn->symbol.type;
	verify->owner = fn->symbol.name;
	if (!skd_ir_verify_is_name(fn->symbol.name)) {
		skd_ir_verify_report(verify, "its name", "isn't an identifier");
	} else if (fn->symbol.linkage > SKD_IR_LINKAGE_IMPORT) {
		skd_ir_verify_report(verify, "its linkage", "is none that exists");
	} else if (!skd_ir_is_declarable(fn->opcode)) {
		skd_ir_verify_report(verify, "its opcode", "is none a function can be lowered to");
	} else if (fn->scope > SKD_IR_SCOPE_THREAD) {
		skd_ir_verify_report(verify, "its scope", "is none that exists");
	} else if (!skd_ir_verify_file(verify, fn->symbol.file)) {
		skd_ir_verify_report(verify, "its file", "is none in the file table");
	} else if (fn->stage >= SKD_IR_STAGE_COUNT) {
		skd_ir_verify_report(verify, "its stage", "is none that exists");
	} else if ((fn->stages & ~SKD_IR_STAGE_ALL) != 0
	        || (fn->stage != SKD_IR_STAGE_NONE && (fn->stages >> fn->stage & 1u) == 0))
	{
		skd_ir_verify_report(verify, "its stages", "name one that doesn't exist, or leave out its own");
	} else if (fn->modes >= SKD_IR_MODE_DEPTH_LESS * 2 || skd_ir_depth(fn) >= SKD_IR_DEPTH_COUNT) {
		skd_ir_verify_report(verify, "its modes", "include one that doesn't exist");
	} else if (fn->modes != 0 && fn->stage != SKD_IR_STAGE_FRAGMENT) {
		skd_ir_verify_report(verify, "its modes", "are only allowed on a fragment entry point");
	} else if (skd_ir_depth(fn) != SKD_IR_DEPTH_ANY && !skd_ir_verify_writes_depth(fn)) {
		skd_ir_verify_report(verify, "its modes", "limit a depth it doesn't write");
	} else if (fn->inlining > SKD_IR_INLINE_ALWAYS) {
		skd_ir_verify_report(verify, "its inlining", "is none that exists");
	} else if (fn->method > 1) {
		skd_ir_verify_report(verify, "its method flag", "is neither set nor clear");
	} else if (fn->intrinsic >= SKD_IR_INTRINSIC_COUNT
	        || (fn->intrinsic != SKD_IR_INTRINSIC_NONE && !verify->generic))
	{
		skd_ir_verify_report(verify, "its intrinsic", "is none that exists, or not a template's");
	} else if (verify->generic
	        && (fn->stage != SKD_IR_STAGE_NONE || fn->opcode != SKD_IR_NOP || fn->instance))
	{
		skd_ir_verify_report(verify, "it", "is a template and an entry point, primitive, or instance");
	} else if (fn->instance && primitive) {
		skd_ir_verify_report(verify, "it", "is an instance and a primitive");
	} else if (!fn->instance
	        && !skd_ir_body(fn) != (primitive || fn->symbol.linkage == SKD_IR_LINKAGE_IMPORT))
	{
		skd_ir_verify_report(verify, "its body",
			"is there for a primitive or an import, or missing for anything else");
	} else if ((fn->symbol.linkage == SKD_IR_LINKAGE_IMPORT || (fn->instance && !skd_ir_body(fn)))
	        && !skd_ir_verify_imported(verify, fn->symbol.name))
	{
		skd_ir_verify_report(verify, "its name", "isn't qualified by a module it imports");
	} else if (!skd_ir_verify_type(verify, signature, true)
	        || signature->kind != SKD_TYPE_KIND_SIGNATURE)
	{
		skd_ir_verify_report(verify, "its type", "is damaged or not a function's");
	} else if (fn->intrinsic != SKD_IR_INTRINSIC_NONE
	        && (skd_slice_length(skd_type_generics(signature)) != 1
	         || skd_slice_length(skd_type_params(signature)) != 0
	         || skd_type_result(signature) != &SKD_TYPE_U32))
	{
		skd_ir_verify_report(verify, "its type", "isn't an intrinsic's, 'fn[T]() -> u32'");
	} else if (fn->opcode != SKD_IR_NOP && !skd_ir_fits_opcode(signature, fn->opcode)) {
		skd_ir_verify_report(verify, "its type", "doesn't fit its opcode");
	} else if (fn->method
	        && (fn->stage != SKD_IR_STAGE_NONE || skd_slice_length(skd_type_params(signature)) == 0))
	{
		skd_ir_verify_report(verify, "it", "is a method and an entry point, or has no receiver");
	} else if (!skd_ir_verify_instance(verify, fn)) {
		skd_ir_verify_report(verify, "its instance", "doesn't fit its template");
	} else if (!verify->generic && skd_slice_length(fn->callees) != 0) {
		skd_ir_verify_report(verify, "its calls of templates", "are only allowed in a template");
	}
	for (SKDLength n = skd_slice_length(values), i = 1; i < n; i++) {
		const SKDType* const type = skd_slice_addr(values, i)->type;
		const SKDBool passed = type && skd_type_is_const_param(type);
		const SKDBool open = type && !verify->generic && skd_type_is_generic(type);
		if (!skd_ir_verify_type(verify, type, !passed) || open) {
			skd_ir_verify_report_at(verify, "values", "include one whose type is damaged,", i);
		}
	}
	for skd_slice_each(const SKDIRCallee, elem, fn->callees) {
		if (!skd_ir_verify_type(verify, elem->type, true)) {
			skd_ir_verify_report(verify, "its calls of templates", "include one whose type is damaged");
		}
	}
	if (!skd_ir_verify_function_generics(verify, fn)) {
		skd_ir_verify_report(verify, "its type",
			"has generic parameters that are not its own, or is generic and not a primitive");
	}
}

static SKDBool skd_ir_verify_binding_counts(const SKDIRFunction* fn) {
	const SKDType* const result = skd_type_result(fn->symbol.type);
	const SKDLength n_inputs = skd_slice_length(fn->inputs);
	const SKDLength n_outputs = skd_slice_length(fn->outputs);
	if (fn->stage == SKD_IR_STAGE_NONE) {
		return n_inputs == 0 && n_outputs == 0;
	} else if (n_inputs != skd_slice_length(skd_type_params(fn->symbol.type))) {
		return false;
	} else if (skd_type_length(result) != n_outputs) {
		return false;
	}
	return result->kind == SKD_TYPE_KIND_STRUCT
	    || (result->kind == SKD_TYPE_KIND_TUPLE && n_outputs == 0);
}

static void skd_ir_verify_function(SKDIRVerify* verify, const SKDIRFunction* fn) {
	SKDContext* const ctx = verify->ctx;
	const SKDLength count = skd_slice_length(fn->values);
	const SKDTypes params = skd_type_params(fn->symbol.type);
	const SKDType* const result = skd_type_result(fn->symbol.type);
	SKDIRVerifyOwners owners;
	skd_memory_fill(&owners, 0, sizeof owners);
	owners.region = fn->stage != SKD_IR_STAGE_NONE ? (SKDUint32)SKD_IR_SCOPE_WORKGROUP : fn->scope;
	verify->function = fn;
	verify->owner = fn->symbol.name;
	if (!skd_ir_verify_binding_counts(fn)) {
		skd_ir_verify_fail(verify, SKD_NULLPTR, "don't fit the function's stage and type");
	}
	const SKDBool in = skd_ir_verify_bindings(verify, fn, fn->inputs, params, false);
	const SKDBool out = skd_ir_verify_bindings(verify, fn, fn->outputs, result->parts, true);
	if (!in) {
		skd_ir_verify_report(verify, "its inputs", "bind two values to one slot");
	} else if (!out) {
		skd_ir_verify_report(verify, "its outputs", "bind two values to one slot");
	} else if (!skd_ir_body(fn)) {
		return;
	} else if (count == 0) {
		skd_ir_verify_report(verify, "values", "lack value 0 for none");
	}
	SKDArena* const scratch = skd_acquire_scratch(ctx);
	verify->allocator = &scratch->allocator;
	const SKDLength blocks = skd_slice_length(fn->blocks);
	skd_bitset_init(ctx, &verify->defined, verify->allocator, count);
	skd_bitset_init(ctx, &verify->ever_defined, verify->allocator, count);
	skd_bitset_init(ctx, &verify->owned, verify->allocator, blocks);
	skd_bitset_init(ctx, &verify->reached, verify->allocator, blocks);
	skd_bitset_init(ctx, &verify->constant, verify->allocator, count);
	skd_ir_verify_encodings(verify);
	skd_ir_verify_args(verify);
	skd_ir_verify_block(verify, skd_ir_body(fn), owners);
	if (!skd_bitset_test_range(&verify->reached, 1, blocks - 1)) {
		skd_ir_verify_report(verify, "its blocks", "include one outside its body");
	}
	// Check that every value with an instruction recorded for it is one of the results of that
	// instruction.
	for skd_slice_enumerate(i, fn->values) {
		if (skd_slice_addr(fn->values, i)->def && !skd_bitset_test(&verify->ever_defined, i)) {
			skd_ir_verify_report_at(verify, "values",
				"include one whose record names an instruction that doesn't define it,", i);
		}
	}
	skd_release_scratch(ctx, scratch);
}

static void skd_ir_verify_acyclic(SKDIRVerify* verify, SKDUint8* visits, SKDLength* next,
                                  SKDUint32* stack)
{
	for (SKDLength n = skd_slice_length(verify->module->functions), i = 0; i < n; i++) {
		SKDLength depth = 0;
		if (visits[i] == SKD_IR_VERIFY_NEW) {
			visits[i] = SKD_IR_VERIFY_OPEN;
			next[i] = verify->starts[i];
			stack[depth++] = (SKDUint32)i;
		}
		while (depth != 0) {
			const SKDUint32 fn = stack[depth - 1];
			if (next[fn] == verify->starts[fn + 1]) {
				visits[fn] = SKD_IR_VERIFY_DONE;
				depth--;
				continue;
			}
			const SKDUint32 callee = verify->calls[next[fn]++];
			if (callee >= n) {
				continue;
			} else if (visits[callee] == SKD_IR_VERIFY_OPEN) {
				verify->owner = skd_slice_load(verify->module->functions, fn)->symbol.name;
				skd_ir_verify_report(verify, "call", "makes a cycle of calls and recursion is not allowed");
			} else if (visits[callee] == SKD_IR_VERIFY_NEW) {
				visits[callee] = SKD_IR_VERIFY_OPEN;
				next[callee] = verify->starts[callee];
				stack[depth++] = callee;
			}
		}
	}
}

// The bound globals an entry reaches through its calls must fit its stage and not share a slot.
static void skd_ir_verify_reach(SKDIRVerify* verify, SKDUint32 entry, SKDUint8* visits,
                                SKDUint32* stack)
{
	const SKDIRModule* const module = verify->module;
	const SKDLength n_functions = skd_slice_length(module->functions);
	const SKDIRStage stage = (SKDIRStage)skd_slice_load(module->functions, entry)->stage;
	SKDLength depth = 0;
	SKDUint32 other = 0;
	skd_memory_fill(visits, 0, n_functions + skd_slice_length(module->globals));
	skd_table_clear(&verify->slots);
	visits[entry] = 1;
	stack[depth++] = entry;
	while (depth != 0) {
		const SKDUint32 fn = stack[--depth];
		for (SKDLength i = verify->starts[fn]; i < verify->starts[fn + 1]; i++) {
			const SKDUint32 next = verify->calls[i];
			if (visits[next]) {
				continue;
			}
			visits[next] = 1;
			if (next < n_functions) {
				stack[depth++] = next;
				continue;
			}
			const SKDUint32 id = next - (SKDUint32)n_functions;
			const SKDIRGlobal* const global = skd_slice_load(module->globals, id);
			const SKDIRBind kind = (SKDIRBind)global->binding.kind;
			const SKDUint32 number = global->binding.number;
			const SKDType* const type = global->symbol.type;
			if (!skd_ir_bind_allowed(kind, SKD_IR_BUILTIN_POSITION, stage, false)
			 || !skd_ir_bind_occupy(verify->ctx, &verify->slots, kind, number, type, id, &other))
			{
				verify->owner = skd_slice_load(module->functions, entry)->symbol.name;
				skd_ir_verify_report(verify, "its bindings", "don't fit its stage or share a slot");
			}
		}
	}
}

static void skd_ir_verify_calls(SKDIRVerify* verify) {
	SKDContext* const ctx = verify->ctx;
	const SKDIRFunctions functions = verify->module->functions;
	const SKDLength n_functions = skd_slice_length(functions);
	const SKDLength n_visits = n_functions + skd_slice_length(verify->module->globals);
	SKDArena* const scratch = skd_acquire_scratch(ctx);
	const SKDAllocator* const allocator = &scratch->allocator;
	SKDUint8* const visits = SKD_ALLOC_ARRAY(ctx, allocator, SKDUint8, n_visits, true);
	SKDLength* const next = SKD_ALLOC_ARRAY(ctx, allocator, SKDLength, n_functions, true);
	SKDUint32* const stack = SKD_ALLOC_ARRAY(ctx, allocator, SKDUint32, n_functions, false);
	skd_ir_verify_acyclic(verify, visits, next, stack);
	for (SKDUint32 i = 0; i < n_functions; i++) {
		if (skd_slice_load(functions, i)->stage != SKD_IR_STAGE_NONE) {
			skd_ir_verify_reach(verify, i, visits, stack);
		}
	}
	skd_release_scratch(ctx, scratch);
}

#define SKD_IR_VERIFY_SCRATCH(o, V, H, M, S) \
	M(o, types, 64) S(o, nominals, 16) S(o, imports, 8) S(o, scoped, 16) H(o, slots) \
	V(o, bindings, SKDArg, 8) V(o, scope, SKDIRValue, 64) V(o, calls, SKDUint32, 64) \
	V(o, starts, SKDLength, count + 1) V(o, operands, SKDIROperandType, SKD_IR_LIMIT + 1) \
	V(o, results, const SKDType*, SKD_IR_LIMIT + 1)

static void skd_ir_verify_acquire(SKDIRVerify* verify) {
	SKDContext* const ctx = verify->ctx;
	const SKDLength count = skd_slice_length(verify->module->functions);
	skd_acquire_scratch_members(SKD_IR_VERIFY_SCRATCH, verify)
	skd_vec_resize(ctx, verify->starts, count + 1);
}

static void skd_ir_verify_release(SKDIRVerify* verify) {
	SKDContext* const ctx = verify->ctx;
	skd_release_scratch_members(SKD_IR_VERIFY_SCRATCH, verify)
}

#undef SKD_IR_VERIFY_SCRATCH

static SKDBool skd_ir_verify_callee(SKDIRVerify* verify, const SKDIRFunction* fn,
                                    SKDIRCallee callee)
{
	const SKDIRFunctions templates = verify->module->templates;
	const SKDLength n_templates = skd_slice_length(templates);
	const SKDArgs generics = skd_type_generics(fn->symbol.type);
	const SKDType* const type = callee.type;
	if (callee.template_id == SKD_IR_TEMPLATE_NONE && type && type->kind == SKD_TYPE_KIND_PARAM) {
		const SKDUint32 index = type->as.param.index;
		if (index < skd_slice_length(generics) && skd_slice_addr(generics, index)->type == type
		 && skd_type_is_function(type))
		{
			return true;
		}
	}
	if (callee.template_id >= n_templates || !skd_ir_verify_type(verify, type, true)) {
		return false;
	}
	const SKDType* const pattern = skd_slice_load(templates, callee.template_id)->symbol.type;
	return skd_ir_verify_binds(verify, pattern, type);
}

static void skd_ir_verify_template_signatures(SKDIRVerify* verify) {
	verify->generic = true;
	for skd_slice_each(SKDIRFunction* const, elem, verify->module->templates) {
		skd_ir_verify_signature(verify, *elem);
	}
	verify->generic = false;
}

static void skd_ir_verify_templates(SKDIRVerify* verify) {
	const SKDIRFunctions templates = verify->module->templates;
	verify->generic = true;
	for skd_slice_each(SKDIRFunction* const, elem, templates) {
		const SKDIRFunction* const fn = *elem;
		verify->owner = fn->symbol.name;
		for skd_slice_each(const SKDIRCallee, callee, fn->callees) {
			if (!skd_ir_verify_callee(verify, fn, *callee)) {
				skd_ir_verify_report(verify, "its calls of templates",
					"include one that doesn't fit its template");
			}
		}
		skd_ir_verify_function(verify, fn);
	}
	skd_vec_clear(verify->calls);
	verify->generic = false;
}

static SKDBool skd_ir_verify_bound(const SKDIRGlobal* global) {
	const SKDIRBinding binding = global->binding;
	const SKDIRBind kind = (SKDIRBind)binding.kind;
	const SKDType* const type = global->symbol.type;
	if (kind >= SKD_IR_BIND_COUNT || skd_slice_length(global->data) != 0 || binding.interpolate != 0
	 || binding.index != 0)
	{
		return false;
	} else if (skd_ir_bind_is_handle(kind)) {
		return skd_ir_bind_takes(kind, type);
	} else if (kind == SKD_IR_BIND_HEAP) {
		return skd_type_heap(type) != 0 && type->leaves < 0xffffffffu;
	}
	const SKDType* const leaf = skd_type_unarray(type);
	return skd_ir_bind_is_buffer(kind) && !skd_type_is_handle(type)
	    && type->kind != SKD_TYPE_KIND_REFERENCE
	    && (kind == SKD_IR_BIND_STORAGE || !skd_type_unsized(type))
	    && (leaf->kind != SKD_TYPE_KIND_STRUCT || skd_type_layout(leaf) != SKD_LAYOUT_NONE);
}

static SKDBool skd_ir_verify_unbound(SKDIRBinding binding) {
	return binding.number == 0 && binding.kind == SKD_IR_BIND_NONE && binding.interpolate == 0
	    && binding.index == 0;
}

static SKDBool skd_ir_verify_data(const SKDIRGlobal* global) {
	const SKDType* const type = global->symbol.type;
	const SKDLength n_values = skd_slice_length(global->data);
	if (global->storage == SKD_IR_STORAGE_WORKGROUP) {
		return n_values == 0;
	}
	SKDLength at = 0;
	return global->storage == SKD_IR_STORAGE_CONSTANT && skd_const_bounded(type)
	    && (n_values == 0 || (n_values == skd_const_count(type)
	                       && skd_ir_verify_leaves(type, skd_slice_data(global->data), &at)));
}

static void skd_ir_verify_module(SKDIRVerify* verify) {
	const SKDIRModule* const module = verify->module;
	SKDLength* start = verify->starts;
	skd_ir_verify_header(verify);
	skd_ir_verify_template_signatures(verify);
	for skd_slice_each(SKDIRGlobal* const, elem, module->globals) {
		const SKDIRGlobal* const global = *elem;
		const SKDType* const type = global->symbol.type;
		verify->owner = global->symbol.name;
		if (!skd_ir_verify_is_name(global->symbol.name)) {
			skd_ir_verify_report(verify, "its name", "isn't an identifier");
		} else if (!skd_ir_verify_type(verify, type, true) || skd_type_is_generic(type)) {
			skd_ir_verify_report(verify, "its type", "is damaged");
		} else if (global->symbol.linkage > SKD_IR_LINKAGE_IMPORT) {
			skd_ir_verify_report(verify, "its linkage", "is none that exists");
		} else if (!skd_ir_verify_file(verify, global->symbol.file)) {
			skd_ir_verify_report(verify, "its file", "is none in the file table");
		}
		const SKDBool bound = global->storage == SKD_IR_STORAGE_BOUND;
		if (bound && !skd_ir_verify_bound(global)) {
			skd_ir_verify_report(verify, "its binding", "doesn't fit its type");
		} else if (!bound && !skd_ir_verify_unbound(global->binding)) {
			skd_ir_verify_report(verify, "its binding", "is set on a global that isn't bound");
		} else if (!bound && !skd_ir_verify_data(global)) {
			skd_ir_verify_report(verify, "its data", "doesn't fit its type and storage");
		}
	}
	// All signatures are checked before any body. Calls are checked against the type of the callee.
	for skd_slice_each(SKDIRFunction* const, elem, module->functions) {
		skd_ir_verify_signature(verify, *elem);
	}
	skd_ir_verify_templates(verify);
	for skd_slice_each(SKDIRFunction* const, elem, module->functions) {
		verify->has_const_ops = false;
		skd_ir_verify_function(verify, *elem);
		if (verify->has_const_ops && !skd_ir_find_unset(module, *elem)) {
			skd_ir_verify_report(verify, "its compile-time instructions",
				"remain though every constant it reads has a value");
		}
		*++start = skd_vec_length(verify->calls);
	}
	skd_ir_verify_calls(verify);
}

static void skd_ir_verify_execute(void* udata) {
	SKDIRVerify* const verify = (SKDIRVerify*)udata;
	skd_ir_verify_acquire(verify);
	skd_ir_verify_module(verify);
	skd_ir_verify_release(verify);
}

SKDStatus skd_ir_verify(const SKDIRModule* module, SKDContext* ctx) {
	SKDIRVerify verify;
	skd_profile_begin(ctx, SKD_STRING("verify"));
	skd_memory_fill(&verify, 0, sizeof verify);
	verify.module = module;
	verify.ctx = ctx;
	return skd_profile_end(ctx, skd_context_execute(ctx, skd_ir_verify_execute, &verify));
}

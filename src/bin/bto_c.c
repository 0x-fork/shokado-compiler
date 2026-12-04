#include "bto_host.h"
#include "skd_stream.h"
#include "skd_ir.h"
#include "skd_opt.h"
#include "skd_gen.h"
#include "skd_const.h"

static void override_math_flags(SKDIRModule* module, SKDUint32 flags) {
	for skd_slice_each(SKDIRFunction* const, elem, module->functions) {
		const SKDIRBlocks blocks = (*elem)->blocks;
		for skd_slice_each(SKDIRBlock* const, block, blocks) {
			(*block)->fast = (SKDUint8)flags;
		}
	}
}

// Generate into memory first. The targets that patch sizes and hashes go back over what they wrote,
// and stdout can't.
static SKDStatus generate(Host* host, SKDIRModule* module, SKDString target,
                          const SKDGenOptions* options, SKDStream* out)
{
	SKDBufferStream code;
	SKDString bytes;
	skd_buffer_stream_init(&code, SKD_NULLPTR, &host->heap);
	SKDStatus status = skd_gen(target, module, options, &code.stream, &host->context);
	if (status == SKD_STATUS_OK) {
		status = skd_buffer_stream_result(&code, &bytes);
	}
	if (status == SKD_STATUS_OK) {
		skd_stream_write(out, skd_slice_data(bytes), skd_string_length(bytes));
	}
	skd_buffer_stream_fini(&code);
	return status;
}

static int usage(void) {
	return host_print_usage(SKD_STRING("usage: bto-c [options] file.bento\n"
		"  -o PATH\n"
		"  -i DIR\n"
		"  --ast\n"
		"  --ir\n"
		"  --gen=TARGET\n"
		"  --entry=NAME\n"
		"  --opt\n"
		"  --math-flags=FLAGS\n"
		"  --image\n"
		"  --steps=N\n"
		"  --memory=MIB\n"
		"  --profile=PATH\n"));
}

int main(int argc, char** argv) {
	Host host;
	host_init(&host);

	HostImports imports;
	host_imports_init(&imports);

	const SKDString none = skd_string_make(SKD_NULLPTR, 0);
	SKDBool ast = false, ir = false, image = false, optimize = false, math = false;
	BTOSemaOptions limits = bto_sema_default_options();
	SKDUint32 flags = 0;
	SKDString target = none, entry = none, path = none, output = none, derived = none;
	for (int i = 1; i < argc; i++) {
		const SKDString arg = host_string(argv[i]);
		const SKDString value = skd_string_drop(arg, skd_string_index(arg, '=') + 1);
		SKDUint64 n = 0;
		if (skd_string_equal(arg, SKD_STRING("-o"))) {
			if (i + 1 == argc || skd_slice_data(output)) {
				return usage();
			}
			output = host_string(argv[++i]);
		} else if (skd_string_equal(arg, SKD_STRING("-i"))) {
			if (i + 1 == argc || !host_add_search_path(&imports, host_string(argv[++i]))) {
				return usage();
			}
		} else if (skd_string_equal(arg, SKD_STRING("--ast"))) {
			ast = true;
		} else if (skd_string_equal(arg, SKD_STRING("--ir"))) {
			ir = true;
		} else if (skd_string_equal(arg, SKD_STRING("--image"))) {
			image = true;
		} else if (skd_string_equal(arg, SKD_STRING("--opt"))) {
			optimize = true;
		} else if (skd_string_begins(arg, SKD_STRING("--gen="))) {
			target = value;
		} else if (skd_string_begins(arg, SKD_STRING("--entry="))) {
			entry = value;
		} else if (skd_string_begins(arg, SKD_STRING("--math-flags="))) {
			if (!host_parse_math(value, &flags)) {
				return usage();
			}
			math = true;
		} else if (skd_string_begins(arg, SKD_STRING("--steps="))) {
			if (!skd_const_parse_integer(value, SKD_CONST_RADIX_ANY, &n) || n == 0) {
				return usage();
			}
			limits.eval.steps = n;
		} else if (skd_string_begins(arg, SKD_STRING("--memory="))) {
			if (!skd_const_parse_integer(value, SKD_CONST_RADIX_ANY, &n) || n == 0 || n > 0xffffffffull) {
				return usage();
			}
			limits.eval.memory = n << 20;
		} else if (host_parse_profile(&host, arg)) {
			continue;
		} else if (skd_string_begins(arg, SKD_STRING("--")) || skd_slice_data(path)) {
			return usage();
		} else {
			path = arg;
		}
	}
	if (!skd_slice_data(path)) {
		return usage();
	}
	host.file = host_display_name(path);
	// When bytecode is written to stdout, the AST, IR, and generated code cannot be printed there as
	// well.
	if (skd_slice_data(output) && host_is_stdio(output) && (ast || ir || skd_slice_data(target))) {
		return usage();
	} else if (!skd_slice_data(output)
	        && !host_alloc_output_name(path, SKD_STRING(".bento"), SKD_STRING(".sbc"), &derived))
	{
		skd_raise(&host.context, SKD_STATUS_OOM);
		return 1;
	}
	const SKDAllocator* const heap = host.system.allocator;
	SKDContext* const ctx = &host.context;
	SKDIRModule built;
	SKDIRModule copy;
	skd_ir_module_init(&built, ctx);
	skd_ir_module_init(&copy, ctx);
	BTOAST tree;
	SKDString source;
	bto_ast_init(&tree, ctx);
	SKDStatus status = skd_file_load(SKD_NULLPTR, &host.filesystem, path, heap, &source);
	status = status == SKD_STATUS_OK
		? host_compile(&host, &imports, &tree, source, &built, &limits)
		: host_report(&host, host.file, status);
	if (status == SKD_STATUS_OK && ast) {
		bto_ast_print(host_stdout(), &tree);
	}
	bto_ast_fini(&tree);
	skd_free(heap, (void*)skd_slice_data(source), skd_string_length(source), 1);
	if (status == SKD_STATUS_OK && math) {
		override_math_flags(&built, flags);
	}
	if (status == SKD_STATUS_OK && optimize) {
		SKDOptStats stats;
		status = skd_opt(&built, SKD_OPT_ALL, &stats, ctx);
	}
	if (status == SKD_STATUS_OK && image) {
		status = bytecode_copy(&copy, &built, ctx);
	}
	SKDIRModule* const module = image ? &copy : &built;
	if (status == SKD_STATUS_OK) {
		status = bytecode_write(&host, module, skd_slice_data(output) ? output : derived);
	}
	if (status == SKD_STATUS_OK) {
		SKDStream* const out = host_stdout();
		if (ir) {
			skd_ir_print(out, module);
		}
		if (skd_slice_data(target)) {
			SKDGenOptions options = skd_gen_default_options();
			options.entry = entry;
			options.opt = optimize ? SKD_OPT_ALL : 0;
			status = generate(&host, module, target, &options, out);
		}
		if (status == SKD_STATUS_OK) {
			status = skd_stream_status(out);
		}
	}

	skd_ir_module_fini(&copy);
	skd_ir_module_fini(&built);
	host_imports_fini(&imports);
	host_free_string(derived);
	return host_exit(&host, status);
}

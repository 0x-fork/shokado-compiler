#include "bto_host.h"
#include "skd_stream.h"
#include "bto_parse.h"
#include "bto_sema.h"
#include "skd_ir.h"
#include "skd_ir_image.h"
#include "skd_opt.h"
#include "skd_gen.h"
#include "skd_const.h"

static SKDStatus source_parse(Host* host, SKDString path, BTOAST* ast, SKDString* source) {
	BTOParser parser;
	bto_ast_init(ast, &host->context);
	const SKDStatus status = host_load(&host->system, path, host->system.allocator, source);
	if (status != SKD_STATUS_OK) {
		*source = skd_string_make(SKD_NULLPTR, 0);
		return host_report(host, host->file, status);
	}
	bto_parse_init(&parser, ast);
	return bto_parse(&parser, host->file, *source, &host->context);
}

static SKDStatus round_trip(Host* host, SKDIRModule* module) {
	SKDBufferStream buffer;
	SKDString bytes;
	SKDStream* const stream = skd_acquire_scratch_stream(&host->context, &buffer);
	SKDStatus status = skd_ir_image_write(module, stream, &host->context);
	if (status == SKD_STATUS_OK) {
		status = skd_buffer_stream_result(&buffer, &bytes);
	}
	skd_ir_module_fini(module);
	skd_ir_module_init(module, &host->context);
	if (status == SKD_STATUS_OK) {
		status = bytecode_read_memory(module, bytes, &host->context);
	}
	skd_release_scratch_stream(&host->context, &buffer);
	return status;
}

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
	SKDIRModule module;
	skd_ir_module_init(&module, ctx);
	BTOAST tree;
	SKDString source;
	const SKDStatus parsed = source_parse(&host, path, &tree, &source);
	SKDStatus status = tree.root ? host_read_imports(&host, &imports, &tree) : parsed;
	if (status == SKD_STATUS_OK) {
		const SKDIRModules given = { imports.given, imports.n_modules };
		status = bto_sema(&tree, given, &module, &limits, ctx);
		status = parsed != SKD_STATUS_OK ? parsed : status;
	}
	if (status == SKD_STATUS_OK && ast) {
		bto_ast_print(host_stdout(), &tree);
	}
	bto_ast_fini(&tree);
	skd_free(heap, (void*)skd_slice_data(source), skd_string_length(source), 1);
	if (status == SKD_STATUS_OK && math) {
		override_math_flags(&module, flags);
	}
	if (status == SKD_STATUS_OK && optimize) {
		SKDOptStats stats;
		status = skd_opt(&module, SKD_OPT_ALL, &stats, ctx);
	}
	if (status == SKD_STATUS_OK && image) {
		status = round_trip(&host, &module);
	}
	if (status == SKD_STATUS_OK) {
		status = bytecode_write(&host, &module, skd_slice_data(output) ? output : derived);
	}
	if (status == SKD_STATUS_OK) {
		SKDStream* const out = host_stdout();
		if (ir) {
			skd_ir_print(out, &module);
		}
		if (skd_slice_data(target)) {
			SKDGenOptions options = skd_gen_default_options();
			options.entry = entry;
			options.opt = optimize ? SKD_OPT_ALL : 0;
			status = generate(&host, &module, target, &options, out);
		}
		if (status == SKD_STATUS_OK) {
			status = skd_stream_status(out);
		}
	}

	skd_ir_module_fini(&module);
	host_imports_fini(&imports);
	const SKDStatus profiled = host_write_profile(&host);
	host_fini(&host);
	host_free_output_name(derived);
	return status == SKD_STATUS_OK && profiled == SKD_STATUS_OK ? 0 : 1;
}

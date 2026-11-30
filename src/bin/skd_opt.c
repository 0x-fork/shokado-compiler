#include "skd_host.h"
#include "skd_ir_verify.h"
#include "skd_opt.h"

static int usage(void) {
	return host_print_usage(SKD_STRING("usage: skd-opt [options] file.sbc\n"
		"  -o PATH\n"
		"  --profile=PATH\n"));
}

static void print_stat(SKDString name, SKDUint64 count) {
	SKDStream* const err = host_stderr();
	skd_stream_print(err, name);
	skd_stream_print_repeat(err, ' ', skd_string_length(name) < 8 ? 8 - skd_string_length(name) : 0);
	skd_fmt(err, " {}\n", count);
}

int main(int argc, char** argv) {
	Host host;
	SKDString path;
	SKDString output;
	host_init(&host);
	if (!host_parse_arguments(&host, argc, argv, &path, &output)) {
		host_fini(&host);
		return usage();
	}
	SKDIRModule module;
	SKDOptStats stats;
	SKDStatus status = bytecode_read(&host, path, &module);
	// The module is verified going in, as passes depend on what the verifier guarantees. Builds with
	// BENTO_DEBUG verify it coming out as well.
	if (status == SKD_STATUS_OK) {
		status = skd_ir_verify(&module, &host.context);
	}
	if (status == SKD_STATUS_OK) {
		status = skd_opt(&module, SKD_OPT_ALL, &stats, &host.context);
	}
#if defined(BENTO_DEBUG)
	if (status == SKD_STATUS_OK) {
		status = skd_ir_verify(&module, &host.context);
	}
#endif
	if (status == SKD_STATUS_OK) {
		status = bytecode_write(&host, &module, skd_slice_data(output) ? output : path);
	}
	if (status == SKD_STATUS_OK) {
		const SKDLength counts[SKD_OPT_PASSES] = {
			stats.dce, stats.dse, stats.rle, stats.cse, stats.mem2reg, stats.fold, stats.algebra,
			stats.inlined, stats.sroa, stats.narrow, stats.ifconv, stats.invert, stats.bits
		};
		SKDUint64 total = 0;
		for (SKDUint32 i = 0; i < SKD_OPT_PASSES; i++) {
			print_stat(skd_opt_name(i), counts[i]);
			total += counts[i];
		}
		print_stat(SKD_STRING("total"), total);
	}
	skd_ir_module_fini(&module);
	host_fini(&host);
	return status == SKD_STATUS_OK ? 0 : 1;
}

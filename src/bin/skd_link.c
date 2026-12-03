#include "skd_host.h"
#include "skd_ir_verify.h"
#include "skd_link.h"

static int usage(void) {
	return host_print_usage(SKD_STRING("usage: skd-link [options] file.sbc...\n"
		"  -o PATH\n"
		"  --profile=PATH\n"));
}

int main(int argc, char** argv) {
	Host host;
	SKDIRModule modules[HOST_LIMIT];
	const SKDIRModule* given[HOST_LIMIT];
	SKDString paths[HOST_LIMIT];
	SKDString output = skd_string_make(SKD_NULLPTR, 0);
	SKDLength count = 0;
	host_init(&host);
	for (int i = 1; i < argc; i++) {
		const SKDString arg = host_string(argv[i]);
		const SKDBool opt = skd_string_equal(arg, SKD_STRING("-o"));
		if (host_parse_profile(&host, arg)) {
			continue;
		}
		const SKDBool wrong = opt
			? i + 1 == argc || skd_slice_data(output)
			: (skd_string_at(arg, 0) == '-' && skd_string_length(arg) > 1) || count == HOST_LIMIT;
		if (wrong) {
			return usage();
		} else if (opt) {
			output = host_string(argv[++i]);
		} else {
			paths[count++] = arg;
		}
	}
	if (count == 0) {
		return usage();
	}
	SKDIRModule linked;
	const SKDEvalOptions eval = skd_eval_default_options();
	SKDStatus status = SKD_STATUS_OK;
	SKDLength read = 0;
	skd_ir_module_init(&linked, &host.context);
	while (read < count) {
		SKDIRModule* const module = &modules[read];
		given[read] = module;
		if ((status = bytecode_read(&host, paths[read++], module)) != SKD_STATUS_OK
		 || (status = skd_ir_verify(module, &host.context)) != SKD_STATUS_OK)
		{
			goto cleanup;
		}
	}
	host.file = skd_string_make(SKD_NULLPTR, 0);
	status = skd_link(&linked, given, count, &eval, &host.context);
	if (status == SKD_STATUS_OK) {
		status = skd_ir_verify(&linked, &host.context);
	}
	if (status == SKD_STATUS_OK) {
		status = bytecode_write(&host, &linked, skd_slice_data(output) ? output : paths[0]);
	}
cleanup:
	skd_ir_module_fini(&linked);
	for (SKDLength i = 0; i < read; i++) {
		skd_ir_module_fini(&modules[i]);
	}
	const SKDStatus profiled = host_write_profile(&host);
	host_fini(&host);
	return status == SKD_STATUS_OK && profiled == SKD_STATUS_OK ? 0 : 1;
}

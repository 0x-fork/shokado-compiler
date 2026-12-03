#include "skd_host.h"
#include "skd_ir_verify.h"

static int usage(void) {
	return host_print_usage(SKD_STRING("usage: skd-strip [options] file.sbc\n"
		"  -o PATH\n"
		"  --profile=PATH\n"));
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
	SKDStatus status = bytecode_read(&host, path, &module);
	if (status == SKD_STATUS_OK) {
		status = skd_ir_verify(&module, &host.context);
	}
	if (status == SKD_STATUS_OK) {
		skd_ir_strip(&module);
		status = bytecode_write(&host, &module, skd_slice_data(output) ? output : path);
	}
	skd_ir_module_fini(&module);
	const SKDStatus profiled = host_write_profile(&host);
	host_fini(&host);
	return status == SKD_STATUS_OK && profiled == SKD_STATUS_OK ? 0 : 1;
}

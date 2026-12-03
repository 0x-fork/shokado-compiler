#include "skd_host.h"
#include "skd_ir_verify.h"

static int usage(void) {
	return host_print_usage(SKD_STRING("usage: skd-dis [options] file.sbc\n"
		"  -o PATH\n"
		"  --profile=PATH\n"));
}

int main(int argc, char** argv) {
	Host host;
	SKDString path;
	SKDString output;
	SKDString derived = skd_string_make(SKD_NULLPTR, 0);
	host_init(&host);
	if (!host_parse_arguments(&host, argc, argv, &path, &output)) {
		host_fini(&host);
		return usage();
	}
	if (!skd_slice_data(output)
	 && !host_alloc_output_name(path, SKD_STRING(".sbc"), SKD_STRING(".sll"), &derived))
	{
		skd_raise(&host.context, SKD_STATUS_OOM);
		return 1;
	}
	output = skd_slice_data(output) ? output : derived;
	SKDIRModule module;
	HostOutput out;
	SKDStatus status = bytecode_read(&host, path, &module);
	// The module is not printed until it has been verified.
	if (status == SKD_STATUS_OK) {
		status = skd_ir_verify(&module, &host.context);
	}
	if (status == SKD_STATUS_OK) {
		status = host_open(&host, output, &out);
	}
	if (status == SKD_STATUS_OK) {
		skd_ir_print(out.stream, &module);
		status = host_close(&host, output, &out);
	}
	skd_ir_module_fini(&module);
	host_free_output_name(derived);
	const SKDStatus profiled = host_write_profile(&host);
	host_fini(&host);
	return status == SKD_STATUS_OK && profiled == SKD_STATUS_OK ? 0 : 1;
}

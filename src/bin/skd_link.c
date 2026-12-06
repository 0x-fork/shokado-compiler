#include "skd_host.h"
#include "skd_ir_verify.h"
#include "skd_link.h"

int main(int argc, char** argv) {
	Host host;
	SKDIRModule modules[HOST_LIMIT];
	const SKDIRModule* given[HOST_LIMIT];
	host_init(&host);
	const HostOption opts[] = {
		HOST_OPTION_OUTPUT(&host),
		HOST_OPTION_PROFILE(&host)
	};
	const HostCLI cli = {
		SKD_STRING("skd-link"), SKD_STRING("file.sbc..."), opts, SKD_COUNTOF(opts), 1, HOST_LIMIT,
		host.paths, &host.n_paths
	};
	if (!host_parse_options(&cli, argc, argv)) {
		host_fini(&host);
		return 2;
	}
	const SKDLength count = host.n_paths;
	const SKDString output = skd_slice_data(host.output) ? host.output : host.paths[0];
	SKDIRModule linked;
	const SKDEvalOptions eval = skd_eval_default_options();
	SKDStatus status = SKD_STATUS_OK;
	SKDLength read = 0;
	skd_ir_module_init(&linked, &host.context);
	for (; status == SKD_STATUS_OK && read < count; read++) {
		given[read] = &modules[read];
		status = bytecode_read(&host, host.paths[read], &modules[read]);
	}
	if (status == SKD_STATUS_OK) {
		host.file = skd_string_make(SKD_NULLPTR, 0);
		status = skd_link(&linked, given, count, &eval, &host.context);
	}
	if (status == SKD_STATUS_OK) {
		status = skd_ir_verify(&linked, &host.context);
	}
	if (status == SKD_STATUS_OK) {
		status = bytecode_write(&host, &linked, output);
	}
	skd_ir_module_fini(&linked);
	for (SKDLength i = 0; i < read; i++) {
		skd_ir_module_fini(&modules[i]);
	}
	return host_exit(&host, status);
}

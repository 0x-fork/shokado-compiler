#include "skd_host.h"
#include "skd_ir_verify.h"

static int usage(void) {
	return host_print_usage(SKD_STRING("usage: skd-val file.sbc...\n"));
}

int main(int argc, char** argv) {
	Host host;
	SKDBool valid = true;
	SKDBool standard = false;
	if (argc < 2) {
		return usage();
	}
	for (int n = argc, i = 1; i < n; i++) {
		const SKDString arg = host_string(argv[i]);
		// Stdin can only be read once.
		if ((skd_string_at(arg, 0) == '-' && skd_string_length(arg) > 1)
		 || (host_is_stdio(arg) && standard))
		{
			return usage();
		}
		standard = standard || host_is_stdio(arg);
	}
	host_init(&host);
	for (int n = argc, i = 1; i < n; i++) {
		SKDIRModule module;
		valid = bytecode_read(&host, host_string(argv[i]), &module) == SKD_STATUS_OK
		     && skd_ir_verify(&module, &host.context) == SKD_STATUS_OK && valid;
		skd_ir_module_fini(&module);
	}
	host_fini(&host);
	return valid ? 0 : 1;
}

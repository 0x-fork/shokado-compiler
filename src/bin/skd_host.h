#ifndef SKD_HOST_H
#define SKD_HOST_H

#include "skd_system.h"
#include "skd_context.h"
#include "skd_stream.h"
#include "skd_ir.h"

SKD_EXTERN_C_BEGIN

// Host glue between the Shokado system interfaces and the C standard library, shared by every
// program in src/bin. Only skd_host.c touches the C library. Paths are strings, and "-" means stdin
// for an input and stdout for an output.

#define HOST_LIMIT 64

typedef struct Host Host;

typedef SKDStatus (*HostAction)(Host* host, SKDIRModule* module);

struct Host {
	SKDAllocator  heap;
	SKDFilesystem filesystem;
	SKDClock      clock;
	SKDSystem     system;   // wired to heap and filesystem, and to clock with a profile
	SKDReporter   reporter; // diagnostics printed to stderr
	SKDContext    context;  // built on system and reporter
	SKDString     file;     // file shown for a diagnostic without one, or empty
	SKDString     profile;  // where the stages timed are written, or empty
	SKDString     output;   // given with -o, or empty
	SKDString     paths[HOST_LIMIT];
	SKDLength     n_paths;
};

void* host_alloc(void* udata, SKDLength size, SKDLength alignment);
void* host_realloc(void* udata, void* data, SKDLength old_size, SKDLength new_size,
                   SKDLength alignment);
void host_free(void* udata, void* data, SKDLength size, SKDLength alignment);
SKDAllocator host_heap(void);

SKDStream* host_stdin(void);
SKDStream* host_stdout(void);
SKDStream* host_stderr(void);
SKDStatus host_discard(SKDStream* stream, SKDOffset offset, const void* data, SKDUint64 length);
SKDBool host_flush(void);
int host_print_usage(SKDString text);

SKDString host_string(const char* text);
void host_free_string(SKDString string);
SKDBool host_is_stdio(SKDString path);
SKDString host_display_name(SKDString path);
SKDBool host_parse_profile(Host* host, SKDString arg);
SKDBool host_parse_math(SKDString list, SKDUint32* flags);
SKDBool host_parse_argument(Host* host, int argc, char** argv, int* i, SKDLength limit);
SKDBool host_parse_arguments(Host* host, int argc, char** argv, SKDLength limit);
SKDBool host_alloc_output_name(SKDString input, SKDString from, SKDString to, SKDString* name);
SKDBool host_alloc_program_directory(SKDString* directory);

void host_init(Host* host);
void host_fini(Host* host);
int host_exit(Host* host, SKDStatus status);
int host_main(int argc, char** argv, SKDString name, HostAction action);
void host_print_diagnostic(SKDStream* out, SKDString file, const SKDDiagnostic* diagnostic);
void host_display(void* udata, const SKDDiagnostic* diagnostic);
SKDStatus host_report(Host* host, SKDString path, SKDStatus status);
SKDStatus host_open(Host* host, SKDString path, SKDFileStream* output);
SKDStatus host_close(const Host* host, SKDString path, SKDFileStream* output);

SKDStatus bytecode_write(Host* host, const SKDIRModule* module, SKDString path);
SKDStatus bytecode_read(Host* host, SKDString path, SKDIRModule* module);
SKDStatus bytecode_read_memory(SKDIRModule* module, SKDString bytes, SKDContext* ctx);
SKDStatus bytecode_copy(SKDIRModule* to, const SKDIRModule* from, SKDContext* ctx);

SKD_EXTERN_C_END

#endif

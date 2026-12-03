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

typedef struct Host       Host;
typedef struct HostOutput HostOutput;

struct Host {
	SKDAllocator  heap;
	SKDFilesystem filesystem;
	SKDClock      clock;
	SKDSystem     system;   // wired to heap and filesystem, and to clock with a profile
	SKDReporter   reporter; // diagnostics printed to stderr
	SKDContext    context;  // built on system and reporter
	SKDString     file;     // file shown for a diagnostic without one, or empty
	SKDString     profile;  // where the stages timed are written, or empty
};

struct HostOutput {
	SKDFileStream file;
	SKDStream*    stream; // the file stream or stdout
	SKDFile*      handle; // or none for stdout
};

void* host_alloc(void* udata, SKDLength size, SKDLength alignment);
void* host_realloc(void* udata, void* data, SKDLength old_size, SKDLength new_size,
                   SKDLength alignment);
void host_free(void* udata, void* data, SKDLength size, SKDLength alignment);
SKDAllocator host_heap(void);

SKDStream* host_stdin(void);
SKDStream* host_stdout(void);
SKDStream* host_stderr(void);
SKDBool host_flush(void);
int host_print_usage(SKDString text);

SKDString host_string(const char* text);
SKDBool host_is_stdio(SKDString path);
SKDString host_display_name(SKDString path);
SKDBool host_parse_profile(Host* host, SKDString arg);
SKDBool host_parse_math(SKDString list, SKDUint32* flags);
SKDBool host_parse_arguments(Host* host, int argc, char** argv, SKDString* path, SKDString* output);
SKDBool host_alloc_output_name(SKDString input, SKDString from, SKDString to, SKDString* name);
void host_free_output_name(SKDString name);
SKDBool host_alloc_program_directory(SKDString* directory);
void host_free_program_directory(SKDString directory);

void host_init(Host* host);
void host_fini(Host* host);
SKDStatus host_write_profile(Host* host);
void host_display(void* udata, const SKDDiagnostic* diagnostic);
SKDStatus host_report(Host* host, SKDString path, SKDStatus status);
SKDStatus host_load(const SKDSystem* system, SKDString path, const SKDAllocator* heap,
                    SKDString* bytes);
SKDStatus host_open(Host* host, SKDString path, HostOutput* output);
SKDStatus host_close(const Host* host, SKDString path, HostOutput* output);

SKDStatus bytecode_write(Host* host, const SKDIRModule* module, SKDString path);
SKDStatus bytecode_read(Host* host, SKDString path, SKDIRModule* module);
SKDStatus bytecode_read_memory(SKDIRModule* module, SKDString bytes, SKDContext* ctx);

SKD_EXTERN_C_END

#endif

#if !defined(_WIN32) && !defined(_XOPEN_SOURCE)
#define _XOPEN_SOURCE 700
#endif
#if defined(_WIN32) && !defined(_CRT_RAND_S)
#define _CRT_RAND_S
#endif

#include <errno.h>
#include <limits.h>
#include <sys/stat.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#if defined(_WIN32)
#include <fcntl.h>
#include <io.h>
#elif defined(__APPLE__)
#include <mach-o/dyld.h>
#else
#include <unistd.h>
#endif

#include "skd_host.h"
#include "skd_ir_image.h"
#include "skd_ir_verify.h"

void* host_alloc(void* udata, SKDLength size, SKDLength alignment) {
	(void)udata;
	alignment = SKD_MAX(alignment, sizeof(void*));
	const SKDLength extra = alignment + sizeof(void*);
	unsigned char* const raw = size > SKD_LENGTH_MAX - extra
		? SKD_NULLPTR
		: (unsigned char*)malloc(size + extra);
	if (!raw) {
		return SKD_NULLPTR;
	}
	unsigned char* const start = raw + sizeof(void*);
	void** const data = (void**)SKD_ALIGN((SKDAddress)start, alignment);
	// The pointer from malloc is stored just below the aligned block. It is read back from there when
	// the block is freed.
	data[-1] = raw;
	return data;
}

void host_free(void* udata, void* data, SKDLength size, SKDLength alignment) {
	(void)udata;
	(void)size;
	(void)alignment;
	free(((void**)data)[-1]);
}

void* host_realloc(void* udata, void* data, SKDLength old_size, SKDLength new_size,
                   SKDLength alignment)
{
	(void)udata;
	alignment = SKD_MAX(alignment, sizeof(void*));
	const SKDLength extra = alignment + sizeof(void*);
	unsigned char* const raw = (unsigned char*)((void**)data)[-1];
	const SKDLength offset = (SKDLength)((unsigned char*)data - raw);
	unsigned char* const moved = new_size > SKD_LENGTH_MAX - extra
		? SKD_NULLPTR
		: (unsigned char*)realloc(raw, new_size + extra);
	if (!moved) {
		return SKD_NULLPTR;
	}
	void** const fresh = (void**)SKD_ALIGN((SKDAddress)(moved + sizeof(void*)), alignment);
	if ((unsigned char*)fresh != moved + offset) {
		memmove(fresh, moved + offset, SKD_MIN(old_size, new_size));
	}
	fresh[-1] = moved;
	return fresh;
}

SKDAllocator host_heap(void) {
	const SKDAllocator heap = { host_alloc, host_realloc, host_free, SKD_NULLPTR };
	return heap;
}

static void host_prepare_stdio(void) {
#if defined(_WIN32)
	static SKDBool binary = false;
	if (!binary) {
		_setmode(_fileno(stdin), _O_BINARY);
		_setmode(_fileno(stdout), _O_BINARY);
		binary = true;
	}
#endif
}

static SKDStatus host_stdin_read(SKDStream* stream, SKDOffset offset, void* data, SKDUint64 length,
                                 SKDUint64* transferred)
{
	(void)stream;
	(void)offset;
	*transferred = fread(data, 1, (size_t)length, stdin);
	return *transferred == length || !ferror(stdin) ? SKD_STATUS_OK : SKD_STATUS_IO;
}

// Stdout can't go back, so a write anywhere but at the end of what was written fails.
static SKDOffset host_stdout_end = 0;

static SKDStatus host_stdout_write(SKDStream* stream, SKDOffset offset, const void* data,
                                   SKDUint64 length)
{
	(void)stream;
	if (offset != host_stdout_end) {
		return SKD_STATUS_IO;
	}
	host_stdout_end += length;
	return fwrite(data, 1, (size_t)length, stdout) == length ? SKD_STATUS_OK : SKD_STATUS_IO;
}

static SKDStatus host_stderr_write(SKDStream* stream, SKDOffset offset, const void* data,
                                   SKDUint64 length)
{
	(void)stream;
	(void)offset;
	return fwrite(data, 1, (size_t)length, stderr) == length ? SKD_STATUS_OK : SKD_STATUS_IO;
}

static SKDStream host_in = {
	host_stdin_read, SKD_NULLPTR, skd_stream_display, SKD_STATUS_OK, 0
};
static SKDStream host_out = {
	SKD_NULLPTR, host_stdout_write, skd_stream_display, SKD_STATUS_OK, 0
};
static SKDStream host_err = {
	SKD_NULLPTR, host_stderr_write, skd_stream_display, SKD_STATUS_OK, 0
};

SKDStream* host_stdin(void) {
	host_prepare_stdio();
	return &host_in;
}

SKDStream* host_stdout(void) {
	host_prepare_stdio();
	return &host_out;
}

SKDStream* host_stderr(void) {
	return &host_err;
}

SKDBool host_flush(void) {
	return fflush(stdout) == 0;
}

int host_print_usage(SKDString text) {
	skd_stream_print(host_stderr(), text);
	return 2;
}

SKDString host_string(const char* text) {
	return skd_string_make((SKDUint8*)text, strlen(text));
}

SKDBool host_is_stdio(SKDString path) {
	return skd_string_equal(path, SKD_STRING("-"));
}

// Path as it appears in messages. Stdin is shown as <stdin> in place of -.
SKDString host_display_name(SKDString path) {
	return host_is_stdio(path) ? SKD_STRING("<stdin>") : path;
}

SKDBool host_parse_profile(Host* host, SKDString arg) {
	if (!skd_string_begins(arg, SKD_STRING("--profile=")) || skd_string_length(arg) == 10) {
		return false;
	}
	host->profile = skd_string_drop(arg, 10);
	host->system.clock = &host->clock;
	return true;
}

SKDBool host_parse_math(SKDString list, SKDUint32* flags) {
	*flags = 0;
	while (skd_string_length(list) != 0) {
		const SKDLength length = skd_string_index(list, ',');
		const SKDString name = skd_string_slice(list, 0, length);
		SKDUint32 i = 0;
		while (i < SKD_IR_FAST_COUNT && !skd_string_equal(skd_ir_fast_name((SKDIRFastBit)i), name)) {
			i++;
		}
		if (i == SKD_IR_FAST_COUNT && !skd_string_equal(name, SKD_STRING("all"))) {
			return false;
		}
		*flags |= i == SKD_IR_FAST_COUNT ? (1u << i) - 1 : 1u << i;
		list = skd_string_drop(list, length + 1);
	}
	return true;
}

SKDBool host_parse_arguments(Host* host, int argc, char** argv, SKDString* path, SKDString* output)
{
	*path = skd_string_make(SKD_NULLPTR, 0);
	*output = *path;
	for (int i = 1; i < argc; i++) {
		const SKDString arg = host_string(argv[i]);
		if (skd_string_equal(arg, SKD_STRING("-o")) && i + 1 < argc && !skd_slice_data(*output)) {
			*output = host_string(argv[++i]);
		} else if (host_parse_profile(host, arg)) {
			continue;
		} else if ((skd_string_at(arg, 0) == '-' && skd_string_length(arg) > 1)
		        || skd_slice_data(*path))
		{
			return false;
		} else {
			*path = arg;
		}
	}
	return skd_slice_data(*path);
}

// dir/file.sbc -> dir/file.sll for an input ending in 'from'. Otherwise 'to' is appended to the
// whole name. The stem for stdin is 'a'.
SKDBool host_alloc_output_name(SKDString input, SKDString from, SKDString to, SKDString* name) {
	const SKDAllocator heap = host_heap();
	const SKDString stem = host_is_stdio(input) ? SKD_STRING("a") : input;
	const SKDLength cut = skd_string_ends(stem, from)
	                   && skd_string_length(stem) > skd_string_length(from)
		? skd_string_length(from)
		: 0;
	const SKDLength keep = skd_string_length(stem) - cut;
	const SKDLength length = keep + skd_string_length(to);
	SKDUint8* const data = (SKDUint8*)skd_alloc(SKD_NULLPTR, &heap, length, 1, false);
	*name = skd_string_make(data, data ? length : 0);
	if (data) {
		skd_memory_copy(data, skd_slice_data(stem), keep);
		skd_memory_copy(data + keep, skd_slice_data(to), skd_string_length(to));
	}
	return data;
}

void host_free_output_name(SKDString name) {
	const SKDAllocator heap = host_heap();
	skd_free(&heap, skd_slice_data(name), skd_string_length(name), 1);
}

SKDBool host_alloc_program_directory(SKDString* directory) {
	const SKDAllocator heap = host_heap();
#if defined(_WIN32)
	char* program = SKD_NULLPTR;
	const SKDString found = host_string(_get_pgmptr(&program) == 0 && program ? program : "");
	const char slash = '\\';
#elif defined(__APPLE__)
	char program[PATH_MAX];
	uint32_t size = sizeof program;
	const SKDString found = host_string(_NSGetExecutablePath(program, &size) == 0 ? program : "");
	const char slash = '/';
#else
	char program[PATH_MAX];
	const ssize_t size = readlink("/proc/self/exe", program, sizeof program);
	const SKDLength known = size > 0 && (size_t)size < sizeof program ? (SKDLength)size : 0;
	const SKDString found = skd_string_make((SKDUint8*)program, known);
	const char slash = '/';
#endif
	SKDLength n = skd_string_length(found);
	while (n && skd_slice_load(found, n - 1) != slash) {
		n--;
	}
	*directory = skd_string_make(SKD_NULLPTR, 0);
	if (n < 2) {
		return false;
	}
	SKDUint8* const data = (SKDUint8*)skd_alloc(SKD_NULLPTR, &heap, n - 1, 1, false);
	for (SKDLength i = 0; data && i < n - 1; i++) {
		data[i] = skd_slice_load(found, i) == slash ? '/' : skd_slice_load(found, i);
	}
	*directory = skd_string_make(data, data ? n - 1 : 0);
	return data;
}

void host_free_program_directory(SKDString directory) {
	const SKDAllocator heap = host_heap();
	skd_free(&heap, skd_slice_data(directory), skd_string_length(directory), 1);
}

typedef struct HostFile HostFile;

struct HostFile {
	FILE*     handle;
	SKDOffset at;
};

static SKDStatus host_file_open(void* udata, SKDString path, SKDFileMode mode, SKDFile** file) {
	const SKDAllocator heap = host_heap();
	char* const name = (char*)skd_alloc(SKD_NULLPTR, &heap, skd_string_length(path) + 1, 1, true);
	HostFile* const opened = name ? SKD_ALLOC(SKD_NULLPTR, &heap, HostFile, true) : SKD_NULLPTR;
	(void)udata;
	*file = SKD_NULLPTR;
	if (!opened) {
		skd_free(&heap, name, skd_string_length(path) + 1, 1);
		return SKD_STATUS_OOM;
	}
	skd_memory_copy(name, skd_slice_data(path), skd_string_length(path));
	opened->handle = fopen(name, mode == SKD_FILE_MODE_READ ? "rb" : "wb");
	skd_free(&heap, name, skd_string_length(path) + 1, 1);
	if (!opened->handle) {
		skd_free(&heap, opened, sizeof *opened, SKD_ALIGNOF(HostFile));
		return SKD_STATUS_NOT_FOUND;
	}
	*file = (SKDFile*)opened;
	return SKD_STATUS_OK;
}

static SKDStatus host_file_close(void* udata, SKDFile* file) {
	const SKDAllocator heap = host_heap();
	HostFile* const closed = (HostFile*)file;
	(void)udata;
	const SKDBool flushed = fclose(closed->handle) == 0;
	skd_free(&heap, closed, sizeof *closed, SKD_ALIGNOF(HostFile));
	return flushed ? SKD_STATUS_OK : SKD_STATUS_IO;
}

static SKDBool host_file_query(void* udata, SKDFile* file, SKDUint64* length) {
	FILE* const handle = ((HostFile*)file)->handle;
	(void)udata;
#if defined(_WIN32)
	struct _stat64 info;
	const SKDBool known = _fstat64(_fileno(handle), &info) == 0 && (info.st_mode & _S_IFREG);
#elif defined(SKD_GLIBC_FSTAT)
	struct stat info;
	const SKDBool known = SKD_GLIBC_FSTAT(fileno(handle), &info) == 0 && S_ISREG(info.st_mode);
#else
	struct stat info;
	const SKDBool known = fstat(fileno(handle), &info) == 0 && S_ISREG(info.st_mode);
#endif
	*length = known ? (SKDUint64)info.st_size : 0;
	return known;
}

static SKDBool host_file_seek(HostFile* file, SKDOffset offset) {
	const SKDBool moved = file->at == offset
		|| (offset <= (SKDOffset)LONG_MAX && fseek(file->handle, (long)offset, SEEK_SET) == 0);
	file->at = moved ? offset : (SKDOffset)-1;
	return moved;
}

static SKDStatus host_file_read(void* udata, SKDFile* file, SKDOffset offset, void* data,
                                SKDUint64 length, SKDUint64* transferred)
{
	HostFile* const handle = (HostFile*)file;
	const SKDBool seek = host_file_seek(handle, offset);
	const size_t count = seek ? fread(data, 1, (size_t)length, handle->handle) : 0;
	const SKDBool ok = seek && (count == length || !ferror(handle->handle));
	(void)udata;
	handle->at = ok ? offset + count : (SKDOffset)-1;
	*transferred = ok ? count : 0;
	return ok ? SKD_STATUS_OK : SKD_STATUS_IO;
}

static SKDStatus host_file_write(void* udata, SKDFile* file, SKDOffset offset, const void* data,
                                 SKDUint64 length, SKDUint64* transferred)
{
	HostFile* const handle = (HostFile*)file;
	const SKDBool seek = host_file_seek(handle, offset);
	const size_t count = seek ? fwrite(data, 1, (size_t)length, handle->handle) : 0;
	const SKDBool ok = seek && count == length;
	(void)udata;
	handle->at = ok ? offset + count : (SKDOffset)-1;
	*transferred = ok ? count : 0;
	return ok ? SKD_STATUS_OK : SKD_STATUS_IO;
}

static SKDStatus host_file_abspath(void* udata, SKDString path, const SKDAllocator* allocator,
                                   SKDString* result)
{
	const SKDAllocator heap = host_heap();
	char* const name = (char*)skd_alloc(SKD_NULLPTR, &heap, skd_string_length(path) + 1, 1, true);
	(void)udata;
	*result = skd_string_make(SKD_NULLPTR, 0);
	if (!name) {
		return SKD_STATUS_OOM;
	}
	skd_memory_copy(name, skd_slice_data(path), skd_string_length(path));
#if defined(_WIN32)
	char* const full = _fullpath(SKD_NULLPTR, name, 0);
	const char slash = '\\';
#else
	char* const full = realpath(name, SKD_NULLPTR);
	const char slash = '/';
#endif
	skd_free(&heap, name, skd_string_length(path) + 1, 1);
	if (!full) {
		return errno == ENOMEM
			? SKD_STATUS_OOM
			: (errno == ENOENT || errno == ENOTDIR ? SKD_STATUS_NOT_FOUND : SKD_STATUS_IO);
	}
	const SKDString found = host_string(full);
	const SKDLength n = skd_string_length(found);
	SKDUint8* const data = (SKDUint8*)skd_alloc(SKD_NULLPTR, allocator, n, 1, false);
	for (SKDLength i = 0; data && i < n; i++) {
		data[i] = skd_slice_load(found, i) == slash ? '/' : skd_slice_load(found, i);
	}
	free(full);
	*result = skd_string_make(data, data ? n : 0);
	return data ? SKD_STATUS_OK : SKD_STATUS_OOM;
}

// Diagnostics are printed as "file:line:column: kind: message". Unknown parts are left out. Without
// a file, the diagnostic is attributed to the file at hand.
void host_display(void* udata, const SKDDiagnostic* diagnostic) {
	const Host* const host = (const Host*)udata;
	const SKDString file = skd_string_length(diagnostic->file) != 0 ? diagnostic->file : host->file;
	SKDStream* const err = host_stderr();
	if (skd_string_length(file) != 0) {
		skd_fmt(err, "{}:", file);
	}
	if (diagnostic->line != 0) {
		skd_fmt(err, "{}:{}:", diagnostic->line, diagnostic->column);
	}
	if (skd_string_length(file) != 0 || diagnostic->line != 0) {
		skd_stream_print_char(err, ' ');
	}
	skd_fmt(err, "{}: {}\n", skd_diagnostic_kind_name(diagnostic->kind), diagnostic->message);
}

static SKDUint64 host_now(void* udata) {
	struct timespec time;
	(void)udata;
#if defined(_WIN32)
	timespec_get(&time, TIME_UTC);
#else
	clock_gettime(CLOCK_MONOTONIC, &time);
#endif
	return (SKDUint64)time.tv_sec * 1000000000u + (SKDUint64)time.tv_nsec;
}

static SKDBool host_fill(void* udata, void* data, SKDLength size) {
	SKDUint8* const bytes = (SKDUint8*)data;
	(void)udata;
#if defined(_WIN32)
	for (SKDLength i = 0; i < size; i++) {
		unsigned int word = 0;
		if (rand_s(&word) != 0) {
			return false;
		}
		bytes[i] = (SKDUint8)word;
	}
	return true;
#else
	FILE* const file = fopen("/dev/urandom", "rb");
	const SKDBool read = file && fread(bytes, 1, size, file) == size;
	if (file) {
		fclose(file);
	}
	return read;
#endif
}

static const SKDRandom HOST_RANDOM = { host_fill, SKD_NULLPTR };

void host_init(Host* host) {
	const SKDFilesystem filesystem = {
		host_file_open, host_file_close, host_file_query, host_file_read, host_file_write,
		host_file_abspath, SKD_NULLPTR
	};
	skd_memory_fill(host, 0, sizeof *host);
	host->heap = host_heap();
	host->filesystem = filesystem;
	host->clock.now = host_now;
	host->system.filesystem = &host->filesystem;
	host->system.allocator = &host->heap;
	host->system.random = &HOST_RANDOM;
	host->reporter.display = host_display;
	host->reporter.udata = host;
	if (!skd_context_init(&host->context, &host->system, &host->reporter)) {
		fputs("bento: no exception handling or random bytes on this platform\n", stderr);
		exit(1);
	}
}

void host_fini(Host* host) {
	skd_context_fini(&host->context);
}

SKDStatus host_write_profile(Host* host) {
	HostOutput out;
	if (!skd_slice_data(host->profile)) {
		return SKD_STATUS_OK;
	}
	const SKDStatus status = host_open(host, host->profile, &out);
	if (status != SKD_STATUS_OK) {
		return status;
	}
	skd_profile_write(&host->context, out.stream);
	return host_close(host, host->profile, &out);
}

static SKDStatus host_print_failure(SKDString path, SKDStatus status) {
	skd_fmt(host_stderr(), "{}: {}\n", path, skd_status_string(status));
	return status;
}

SKDStatus host_report(Host* host, SKDString path, SKDStatus status) {
	return status != SKD_STATUS_OOM || skd_raise(&host->context, SKD_STATUS_OOM)
		? host_print_failure(path, status)
		: status;
}

// Whole contents of a file or of stdin, allocated from heap aligned to 16.
SKDStatus host_load(const SKDSystem* system, SKDString path, const SKDAllocator* heap,
                    SKDString* bytes)
{
	if (!host_is_stdio(path)) {
		return skd_file_load(SKD_NULLPTR, system->filesystem, path, heap, bytes);
	}
	// Whole contents of stdin, read until a read comes back empty. The buffer doubles each time it
	// fills and is shrunk to the length read, the size the caller frees it with.
	SKDStream* const in = host_stdin();
	SKDLength capacity = 4096;
	SKDLength length = 0;
	SKDUint64 got = 0;
	SKDUint8* data = (SKDUint8*)skd_alloc(SKD_NULLPTR, heap, capacity, 16, false);
	SKDUint8* grown = SKD_NULLPTR;
	*bytes = skd_string_make(SKD_NULLPTR, 0);
	if (!data) {
		return SKD_STATUS_OOM;
	}
	while ((got = skd_stream_read(in, data + length, capacity - length)) != 0) {
		length += (SKDLength)got;
		if (length == capacity) {
			if (!(grown = (SKDUint8*)skd_realloc(SKD_NULLPTR, heap, data, capacity, capacity * 2, 16))) {
				skd_free(heap, data, capacity, 16);
				return SKD_STATUS_OOM;
			}
			data = grown;
			capacity *= 2;
		}
	}
	const SKDStatus status = skd_stream_status(in);
	if (status != SKD_STATUS_OK || length == 0) {
		skd_free(heap, data, capacity, 16);
		return status;
	} else if (!(grown = (SKDUint8*)skd_realloc(SKD_NULLPTR, heap, data, capacity, length, 16))) {
		skd_free(heap, data, capacity, 16);
		return SKD_STATUS_OOM;
	}
	*bytes = skd_string_make(grown, length);
	return SKD_STATUS_OK;
}

SKDStatus host_open(Host* host, SKDString path, HostOutput* output) {
	output->handle = SKD_NULLPTR;
	if (host_is_stdio(path)) {
		output->stream = host_stdout();
		return SKD_STATUS_OK;
	}
	const SKDStatus status = skd_file_open(&host->filesystem, path, SKD_FILE_MODE_WRITE,
		&output->handle);
	if (status != SKD_STATUS_OK) {
		return host_report(host, path, status);
	}
	output->stream = skd_file_stream_init(&output->file, &host->filesystem, output->handle);
	return SKD_STATUS_OK;
}

SKDStatus host_close(const Host* host, SKDString path, HostOutput* output) {
	SKDStatus status = skd_stream_status(output->stream);
	if (output->handle) {
		const SKDStatus closed = skd_file_close(&host->filesystem, output->handle);
		status = status == SKD_STATUS_OK ? closed : status;
	} else if (!host_flush() && status == SKD_STATUS_OK) {
		status = SKD_STATUS_IO;
	}
	return status == SKD_STATUS_OK ? status : host_print_failure(host_display_name(path), status);
}

SKDStatus bytecode_write(Host* host, const SKDIRModule* module, SKDString path) {
	HostOutput output;
#if defined(BENTO_DEBUG)
	if (skd_ir_verify(module, &host->context) != SKD_STATUS_OK) {
		SKDDiagnostic note = skd_diagnostic_bare(SKD_STATUS_INVALID);
		note.kind = SKD_DIAGNOSTIC_NOTE;
		skd_report(&host->context, note, "internal error: module failed verification");
		return SKD_STATUS_INVALID;
	}
#endif
	const SKDStatus opened = host_open(host, path, &output);
	if (opened != SKD_STATUS_OK) {
		return opened;
	}
	const SKDStatus status = skd_ir_image_write(module, output.stream, &host->context);
	const SKDStatus closed = host_close(host, path, &output);
	return status != SKD_STATUS_OK ? host_report(host, path, status) : closed;
}

// The module is always initialized here. Callers fini it whether or not the read succeeds.
SKDStatus bytecode_read(Host* host, SKDString path, SKDIRModule* module) {
	SKDString bytes;
	host->file = host_display_name(path);
	skd_ir_module_init(module, &host->context);
	const SKDStatus status = host_load(&host->system, path, &module->arena.allocator, &bytes);
	return status != SKD_STATUS_OK
		? host_report(host, host->file, status)
		: skd_ir_image_read(module, bytes, &host->context);
}

SKDStatus bytecode_read_memory(SKDIRModule* module, SKDString bytes, SKDContext* ctx) {
	const SKDLength length = skd_string_length(bytes);
	SKDUint8* const clone = (SKDUint8*)skd_alloc(ctx, &module->arena.allocator, length, 16, false);
	if (!clone) {
		return SKD_STATUS_OOM;
	}
	skd_memory_copy(clone, skd_slice_data(bytes), length);
	return skd_ir_image_read(module, skd_string_make(clone, length), ctx);
}

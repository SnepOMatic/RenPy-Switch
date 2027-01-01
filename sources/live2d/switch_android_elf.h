/*
 * switch_android_elf.h — reads and links an Android arm64 shared library.
 *
 * From the Godot port (platform/switch/switch_android_elf.h), without its code fixes:
 * the library's code is used exactly as it is in the file.
 */

#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define ANDROID_ELF_PAGE 0x1000u
#define ANDROID_ELF_MAX_NEEDED 32

enum {
	ANDROID_ELF_R = 1,
	ANDROID_ELF_W = 2,
	ANDROID_ELF_X = 4,
};

typedef struct AndroidElf {
	char name[96];
	uint8_t *work; // Where the image is prepared (page-aligned, image_size bytes).
	uint64_t base; // Where it will run.
	size_t image_size; // The library's pages + thunk pages + the fake TLS page.
	size_t lib_size;
	size_t thunks_offset; // Also holds the entry stubs of switch_live2d.c.
	size_t thunks_size;
	size_t tls_offset;

	const uint8_t *phdrs; // In work.
	int phnum;
	uint64_t phdr_vaddr;

	const char *strtab;
	const uint8_t *symtab;
	uint32_t sym_count;
	uint64_t init, init_array, init_array_count;
	uint64_t needed[ANDROID_ELF_MAX_NEEDED]; // Offsets in strtab.
	int needed_count;

	size_t stubs_offset; // One of STUB_SIZE for each symbol.
	int missing; // Functions the Switch doesn't have (they only fail if called).
} AndroidElf;

// Pages the prepared image takes (0: not a usable library, r_error says why).
size_t android_elf_measure(const uint8_t *p_file, size_t p_size, char *r_error, size_t p_error_size);

// Copies the segments to p_work (zeroed, page-aligned) for running at p_base.
bool android_elf_load(AndroidElf *r_elf, const char *p_name, const uint8_t *p_file, size_t p_size, uint8_t *p_work, uint64_t p_base, char *r_error, size_t p_error_size);

const char *android_elf_needed(const AndroidElf *p_elf, int p_index);

// Address (at base) of an exported symbol, 0 if it doesn't have it.
uint64_t android_elf_symbol(const AndroidElf *p_elf, const char *p_name);

// The entry stub of an exported function (see android_elf_link), 0 if it doesn't have it.
uint64_t android_elf_stub(const AndroidElf *p_elf, const char *p_name);

typedef uint64_t (*AndroidElfResolve)(const char *p_name, void *p_user);
typedef void (*AndroidElfMissing)(const char *p_name, void *p_user);

// Room for p_size bytes of code after the library: its offset in the image, 0 if full.
size_t android_elf_add_code(AndroidElf *p_elf, const void *p_code, size_t p_size);

// Applies the relocations, and makes an entry stub for every exported function: it points
// tpidr_el0 at a page of ours, then jumps to the function. p_missing_handler: called (on the target) as
// int64_t f(const char *name) in place of a function nobody provides.
bool android_elf_link(AndroidElf *p_elf, AndroidElfResolve p_resolve, AndroidElfMissing p_report, void *p_user, uint64_t p_missing_handler, char *r_error, size_t p_error_size);

// Once the image is mapped at base, the work memory can't be read any more: use the image itself.
void android_elf_moved(AndroidElf *p_elf);

// ANDROID_ELF_R/W/X flags of a page of the image (0: unused).
int android_elf_page_flags(const AndroidElf *p_elf, size_t p_offset);

#ifdef __cplusplus
}
#endif

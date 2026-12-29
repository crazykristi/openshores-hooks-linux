// What the hooks use of Linux, for Windows: only as much as they need, under the names they know it by. The build puts this
// folder before the system's headers, so the hooks' own code is the same for both.
#pragma once
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <winsock2.h>
#include <windows.h>
#include <psapi.h>
#undef near
#undef small
#undef hyper
#undef far
#undef min
#undef max
#undef interface
#undef GetObject
#undef DrawText
#undef CreateDialog
#undef GetMessage
#undef SendMessage
#undef PlaySound
#undef ERROR
#undef IGNORE
#undef TRANSPARENT
#undef OPAQUE
#undef RGB
#include <direct.h>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <time.h>
#include <unistd.h>
#include <vector>
#include <unordered_map>

// ---- functions of libraries that are loaded already
#define RTLD_DEFAULT reinterpret_cast<void*>(0)
#define RTLD_NEXT reinterpret_cast<void*>(-1)
inline void* dlsym(void*, const char* name)
{
	HMODULE all[512];
	DWORD bytes = 0;
	if(!EnumProcessModules(GetCurrentProcess(), all, sizeof all, &bytes))
		return 0;
	for(DWORD i = 0; i < bytes / sizeof *all && i < 512; i++)
		if(FARPROC at = GetProcAddress(all[i], name))
			return reinterpret_cast<void*>(at);
	return 0;
}
struct Dl_info { const char* dli_fname; };
inline int dladdr(const void* at, Dl_info* info)
{
	static thread_local char name[4 * MAX_PATH];
	HMODULE m = 0;
	info->dli_fname = 0;
	if(!GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, static_cast<const char*>(at), &m) ||
			!GetModuleFileNameA(m, name, sizeof name))
		return 0;
	info->dli_fname = name;
	return 1;
}

// ---- memory
enum { PROT_READ = 1, PROT_WRITE = 2, PROT_EXEC = 4 };
#define _SC_PAGESIZE 30
inline long sysconf(int)
{
	SYSTEM_INFO i;
	GetSystemInfo(&i);
	return long(i.dwPageSize);
}
inline int mprotect(void* at, size_t length, int how)
{
	DWORD before;
	return VirtualProtect(at, length, how & PROT_WRITE ? PAGE_EXECUTE_READWRITE : how & PROT_EXEC ? PAGE_EXECUTE_READ : PAGE_READONLY, &before) ? 0 : -1;
}

// ---- files and folders
inline int mkdir(const char* folder, int) { return _mkdir(folder); }
// Only "/proc/self/exe": the program, without its ".exe" and with "/" between the folders.
inline ssize_t readlink(const char*, char* to, size_t size)
{
	char name[4 * MAX_PATH];
	size_t n = GetModuleFileNameA(0, name, sizeof name);
	if(n > 4 && !_stricmp(name + n - 4, ".exe"))
		n -= 4;
	if(n > size)
		n = size;
	for(size_t i = 0; i < n; i++)
		to[i] = name[i] == '\\' ? '/' : name[i];
	return ssize_t(n);
}
// The logs go to %LOCALAPPDATA%\openshores-...
inline const char* HookEnv(const char* name)
{
	if(const char* v = std::getenv(name))
		return v;
	if(!strcmp(name, "XDG_STATE_HOME"))
		return std::getenv("LOCALAPPDATA");
	if(!strcmp(name, "HOME"))
		return std::getenv("USERPROFILE") ? std::getenv("USERPROFILE") : ".";
	return 0;
}
#define getenv HookEnv
inline tm* LocalTime(const time_t* t, tm* to) { return localtime_s(to, t) ? 0 : to; }
#undef localtime_r
#define localtime_r LocalTime

// ---- the running client: where it is, which build, and its functions by name
// This client has no build id: the time and the checksum its linker wrote into it, and its size in memory.
inline const IMAGE_NT_HEADERS64* ClientHeader(uintptr_t base)
{
	return reinterpret_cast<const IMAGE_NT_HEADERS64*>(base + reinterpret_cast<const IMAGE_DOS_HEADER*>(base)->e_lfanew);
}
inline uintptr_t ClientBase(std::string& build)
{
	const uintptr_t base = uintptr_t(GetModuleHandleA(0));
	const IMAGE_NT_HEADERS64* h = ClientHeader(base);
	char text[64];
	snprintf(text, sizeof text, "%08lx-%08lx-%08lx", h->FileHeader.TimeDateStamp, h->OptionalHeader.CheckSum, h->OptionalHeader.SizeOfImage);
	build = text;
	return base;
}
inline uintptr_t ClientFunctionSize(uintptr_t at)
{
	DWORD64 base = 0;
	const RUNTIME_FUNCTION* f = RtlLookupFunctionEntry(at, &base, 0);
	return f && base + f->BeginAddress == at ? f->EndAddress - f->BeginAddress : 0;
}
// The names are in the program's file, not in memory.
inline const std::unordered_map<std::string, uintptr_t>& ClientSymbols(uintptr_t base)
{
	static std::unordered_map<std::string, uintptr_t> all;
	if(!all.empty())
		return all;
	wchar_t name[4 * MAX_PATH];
	GetModuleFileNameW(0, name, sizeof name / sizeof *name);
	FILE* f = _wfopen(name, L"rb");
	if(!f)
		return all;
	const IMAGE_NT_HEADERS64* h = ClientHeader(base);
	const IMAGE_SECTION_HEADER* sections = IMAGE_FIRST_SECTION(h);
	const size_t count = h->FileHeader.NumberOfSymbols;
	std::vector<char> table(count * 18), names;
	unsigned size = 0;
	if(count && !_fseeki64(f, h->FileHeader.PointerToSymbolTable, SEEK_SET) && fread(table.data(), 18, count, f) == count && fread(&size, 4, 1, f) == 1 &&
			size > 4 && size < 1u << 28)
	{
		names.resize(size_t(size) + 1);
		if(fread(names.data() + 4, 1, size - 4, f) != size - 4)
			names.clear();
	}
	fclose(f);
	if(names.empty())
		return all;
	for(size_t i = 0; i < count; i++)
	{
		const char* s = &table[i * 18];
		unsigned zeros, offset, value;
		short section;
		memcpy(&zeros, s, 4);
		memcpy(&offset, s + 4, 4);
		memcpy(&value, s + 8, 4);
		memcpy(&section, s + 12, 2);
		const unsigned char kind = s[16];
		if(section > 0 && section <= h->FileHeader.NumberOfSections && kind == IMAGE_SYM_CLASS_EXTERNAL)
		{
			const std::string n = zeros ? std::string(s, strnlen(s, 8)) : offset < size ? std::string(&names[offset]) : std::string();
			all[n] = base + sections[section - 1].VirtualAddress + value;
		}
		i += (unsigned char)(s[17]);
	}
	return all;
}

// Where the client keeps the address of a function of another library; 0 if it uses none of that name.
inline void** ClientImport(const char* name)
{
	const uintptr_t base = uintptr_t(GetModuleHandleA(0));
	const IMAGE_DATA_DIRECTORY& d = ClientHeader(base)->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
	for(const IMAGE_IMPORT_DESCRIPTOR* i = reinterpret_cast<const IMAGE_IMPORT_DESCRIPTOR*>(base + d.VirtualAddress); d.Size && i->Name; i++)
	{
		if(!i->OriginalFirstThunk)
			continue;
		const IMAGE_THUNK_DATA64* names = reinterpret_cast<const IMAGE_THUNK_DATA64*>(base + i->OriginalFirstThunk);
		void** at = reinterpret_cast<void**>(base + i->FirstThunk);
		for(; names->u1.AddressOfData; names++, at++)
			if(!IMAGE_SNAP_BY_ORDINAL64(names->u1.Ordinal) && !strcmp(reinterpret_cast<const IMAGE_IMPORT_BY_NAME*>(base + names->u1.AddressOfData)->Name, name))
				return at;
	}
	return 0;
}
// The client's calls to it: to 'with' from now on. False if it has none.
inline bool ReplaceImport(const char* name, void* with)
{
	void** const at = ClientImport(name);
	DWORD before;
	if(!at || !VirtualProtect(at, sizeof *at, PAGE_READWRITE, &before))
		return false;
	*at = with;
	VirtualProtect(at, sizeof *at, before, &before);
	return true;
}

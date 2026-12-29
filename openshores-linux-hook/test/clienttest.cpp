// The hook tested inside the client's own program, without opening the game:
// preloaded after the hook, it runs this in place of the client's main. Each
// blueprint is loaded and prepared for Preview by the client's own code, and its
// hull volume counted with the hook and the game's way.
#include <QCoreApplication>
#include <QSettings>
#include <QString>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <dlfcn.h>
#include <elf.h>
#include <fcntl.h>
#include <link.h>
#include <string>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

extern "C" {
void openshores_hook_enable(int);
int openshores_hook_enabled();
void openshores_hook_test_fail_at(int);
unsigned long long openshores_hook_fast_counts();
unsigned long long openshores_hook_fallbacks();
const void* openshores_hook_last_parts();
}
#pragma weak openshores_hook_enable
#pragma weak openshores_hook_enabled
#pragma weak openshores_hook_test_fail_at
#pragma weak openshores_hook_fast_counts
#pragma weak openshores_hook_fallbacks
#pragma weak openshores_hook_last_parts

#ifdef _WIN32
static uintptr_t Symbol(const char* name)
{
	const std::unordered_map<std::string, uintptr_t>& all = ClientSymbols(uintptr_t(GetModuleHandleA(0)));
	const auto i = all.find(name);
	if(i != all.end())
		return i->second;
	printf("the client has no %s\n", name);
	_exit(3);
}
#else
static uintptr_t Symbol(const char* name)
{
	static uintptr_t base = 0;
	dl_iterate_phdr([](dl_phdr_info* i, size_t, void*) { base = i->dlpi_addr; return 1; }, 0);
	static const char* file = 0;
	if(!file)
	{
		const int fd = open("/proc/self/exe", O_RDONLY);
		struct stat st;
		fstat(fd, &st);
		file = static_cast<const char*>(mmap(0, st.st_size, PROT_READ, MAP_PRIVATE, fd, 0));
	}
	const Elf64_Ehdr* eh = reinterpret_cast<const Elf64_Ehdr*>(file);
	const Elf64_Shdr* sh = reinterpret_cast<const Elf64_Shdr*>(file + eh->e_shoff);
	for(int i = 0; i < eh->e_shnum; i++)
		if(sh[i].sh_type == SHT_SYMTAB)
		{
			const Elf64_Sym* s = reinterpret_cast<const Elf64_Sym*>(file + sh[i].sh_offset);
			for(size_t k = 0; k < sh[i].sh_size / sizeof *s; k++)
				if(s[k].st_value && !strcmp(file + sh[sh[i].sh_link].sh_offset + s[k].st_name, name))
					return base + s[k].st_value;
		}
	printf("the client has no %s\n", name);
	exit(3);
}
#endif

static double Seconds()
{
	timespec t;
	clock_gettime(CLOCK_MONOTONIC, &t);
	return t.tv_sec + t.tv_nsec / 1e9;
}

static long PeakMB()
{
	FILE* f = fopen("/proc/self/status", "r");
	char line[200];
	long kb = 0;
	while(f && fgets(line, sizeof line, f))
		if(sscanf(line, "VmHWM: %ld", &kb) == 1)
			break;
	if(f)
		fclose(f);
	return kb / 1024;
}

static int TestMain(int argc, char** argv, char**)
{
#ifndef _WIN32
	setvbuf(stdout, 0, _IOLBF, 0);
	static int one = 1;
	QCoreApplication app(one, argv);
#endif
	if(!openshores_hook_enabled || !openshores_hook_enabled())
	{
		printf("the hook is off; see hook.log\n");
		_exit(2);
	}
	// The global objects the design code asks for, in the client's own sizes or more.
	void* data = calloc(1, 32 << 20);
	void* global = calloc(1, 32 << 20);
	reinterpret_cast<void (*)(void*)>(Symbol("_ZN6DgDataC1Ev"))(data);
	reinterpret_cast<void (*)(void*, const QString&, const QString&, int, void*, void*, int)>(
			Symbol("_ZN8AuGlobalC1ERK7QStringS2_NS_4MODEEP6DgDataP7AuEtherN9QSettings6FormatE"))
			(global, "HookTest", "HookTest", 9 /* WebCGI */, data, 0, int(QSettings::IniFormat));
	*reinterpret_cast<void**>(Symbol("gp_AuGlobal")) = global;
	auto load = reinterpret_cast<void* (*)(const QString&, quint8)>(Symbol("_ZN8AuDesign12LoadFromFileERK7QStringh"));
	auto finalize = reinterpret_cast<void (*)(void*)>(Symbol("_ZN10AuScDesign15FinalizePreviewEv"));
	auto volume = reinterpret_cast<quint32 (*)(const void*)>(Symbol("_ZNK9AuScParts10HullVolumeEv"));
	const bool fastOnly = getenv("HOOKTEST_FAST_ONLY") != 0;
	int bad = 0, tested = 0;
	for(int i = 1; i < argc; i++)
	{
		const char* name = strrchr(argv[i], '/') ? strrchr(argv[i], '/') + 1 : argv[i];
		void* design = load(QString::fromUtf8(argv[i]), 0x24 /* SOH_FILE_TYPE */);
		if(!design)
		{
			printf("SKIP  %s: the client cannot load it\n", name);
			continue;
		}
		const unsigned long long fast = openshores_hook_fast_counts(), back = openshores_hook_fallbacks();
		double t = Seconds();
		finalize(design);
		const double preview = Seconds() - t;
		const void* parts = openshores_hook_last_parts();
		t = Seconds();
		const quint32 a = volume(parts);
		const double ta = Seconds() - t;
		const bool used = openshores_hook_fast_counts() > fast && openshores_hook_fallbacks() == back;
		++tested;
		if(fastOnly)
		{
			printf("%s  %s: %u m3; preview step %.2f s, count %.2f s, peak %ld MB\n", used ? "fast" : "BAD ", name, a, preview, ta, PeakMB());
			bad += !used;
			continue;
		}
		openshores_hook_enable(0);
		t = Seconds();
		const quint32 b = volume(parts);
		const double tb = Seconds() - t;
		openshores_hook_enable(1);
		// The check made to fail at the first hull part and at the second: the
		// count then goes on the game's way, to the same result.
		bool fallbackOk = true;
		for(int part = 1; part <= 2 && tb < 2; part++)
		{
			openshores_hook_test_fail_at(part);
			fallbackOk = fallbackOk && volume(parts) == b;
			openshores_hook_test_fail_at(0);
			openshores_hook_enable(1);
		}
		const bool ok = a == b && used && fallbackOk;
		bad += !ok;
		printf("%s  %s: %u m3 with the hook, %u the game's way; %.3f s against %.3f s%s\n", ok ? "same" : "BAD ", name, a, b, ta, tb,
				fallbackOk ? "" : "; the fallback's count differs");
	}
	printf("%d tested, %d bad\n", tested, bad);
	fflush(stdout);
	_exit(bad || !tested ? 1 : 0);
}

#ifdef _WIN32
#include "testmain.h"
#else
// The client's start calls this with its main; ours goes in instead, after the
// client's own global objects are made.
extern "C" __attribute__((visibility("default"))) int __libc_start_main(int (*)(int, char**, char**), int argc, char** argv,
		void (*init)(void), void (*fini)(void), void (*rtld)(void), void* stack)
{
	typedef int (*Start)(int (*)(int, char**, char**), int, char**, void (*)(void), void (*)(void), void (*)(void), void*);
	return reinterpret_cast<Start>(dlsym(RTLD_NEXT, "__libc_start_main"))(TestMain, argc, argv, init, fini, rtld, stack);
}
#endif

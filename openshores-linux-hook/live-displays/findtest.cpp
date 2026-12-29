// Lists the live displays of blueprints, loaded by the client's own code, without
// opening the game: preloaded, it runs this in place of the client's main.
#include "audesign.h"
#include "displays.h"
#include <QCoreApplication>
#include <QSettings>
#include <clocale>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <dlfcn.h>
#include <elf.h>
#include <fcntl.h>
#include <link.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

static uintptr_t Symbol(const char* name)
{
	static uintptr_t base = 0;
	static const char* file = 0;
	if(!file)
	{
		dl_iterate_phdr([](dl_phdr_info* i, size_t, void*) { base = i->dlpi_addr; return 1; }, 0);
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
	_exit(3);
}

static void Print(const char* what, const AuPoint& p)
{
	printf("  %s %.3f %.3f %.3f", what, p.x, p.y, p.z);
}

static int TestMain(int argc, char** argv, char**)
{
	static int one = 1;
	QCoreApplication app(one, argv);
	setlocale(LC_NUMERIC, "C");		// Decimal points, whatever the system uses.
	void* data = calloc(1, 32 << 20);
	void* global = calloc(1, 32 << 20);
	reinterpret_cast<void (*)(void*)>(Symbol("_ZN6DgDataC1Ev"))(data);
	reinterpret_cast<void (*)(void*, const QString&, const QString&, int, void*, void*, int)>(
			Symbol("_ZN8AuGlobalC1ERK7QStringS2_NS_4MODEEP6DgDataP7AuEtherN9QSettings6FormatE"))
			(global, "HookTest", "HookTest", 9 /* WebCGI */, data, 0, int(QSettings::IniFormat));
	*reinterpret_cast<void**>(Symbol("gp_AuGlobal")) = global;
	auto load = reinterpret_cast<AuDesign* (*)(const QString&, quint8)>(Symbol("_ZN8AuDesign12LoadFromFileERK7QStringh"));
	live::FaceListFns fns;
	fns.construct = reinterpret_cast<void (*)(void*)>(Symbol("_ZN12AuScFaceListC1Ev"));
	fns.clear = reinterpret_cast<void (*)(void*)>(Symbol("_ZN12AuScFaceList5ClearEv"));
	int failed = 0;
	for(int i = 1; i < argc; i++)
	{
		const AuDesign* design = load(QString::fromUtf8(argv[i]), 0x24 /* SOH_FILE_TYPE */);
		if(!design)
		{
			printf("%s: the client cannot load it\n", argv[i]);
			++failed;
			continue;
		}
		const AuScParts& parts = design->Parts();
		const QList<live::Display> found = live::Find(parts, fns);
		int turrets = 0;
		for(auto p = parts.constBegin(); p != parts.constEnd(); ++p)
			turrets += p.value()->Type() == AuScPart::Part_Turret;
		printf("%s: %d parts, %d displays, %d real turrets\n", argv[i], parts.size(), found.size(), turrets);
		for(const live::Display& d : found)
		{
			printf("part %u  %s  v%d  %.3f x %.3f ft  [%s]%s%s\n", unsigned(d.part), qPrintable(d.kind), d.version, d.width, d.height,
					qPrintable(d.name), d.problem.isEmpty() ? "" : "  LEFT ALONE: ", qPrintable(d.problem));
			if(d.width > 0)
			{
				Print("ll", d.ll); Print("lr", d.lr); Print("ur", d.ur); Print("ul", d.ul); Print("n", d.normal);
				printf("\n");
			}
		}
	}
	fflush(stdout);
	_exit(failed || argc < 2 ? 1 : 0);
}

extern "C" __attribute__((visibility("default"))) int __libc_start_main(int (*)(int, char**, char**), int argc, char** argv,
		void (*init)(void), void (*fini)(void), void (*rtld)(void), void* stack)
{
	typedef int (*Start)(int (*)(int, char**, char**), int, char**, void (*)(void), void (*)(void), void (*)(void), void*);
	return reinterpret_cast<Start>(dlsym(RTLD_NEXT, "__libc_start_main"))(TestMain, argc, argv, init, fini, rtld, stack);
}

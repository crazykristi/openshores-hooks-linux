// Runs a test inside the Windows client: TestMain(argc, argv, 0) of the file that includes this, instead of the client's exec.
//   HOOKTEST       the arguments, with ";" between them
//   HOOKTEST_OUT   a file for what is printed
#pragma once
#include <QByteArray>
#include <QList>

// A crash: who called whom, with the client's names.
static DWORD s_testThread = 0;
static LONG CALLBACK OnCrash(EXCEPTION_POINTERS* e)
{
	if(e->ExceptionRecord->ExceptionCode != EXCEPTION_ACCESS_VIOLATION)
		return EXCEPTION_CONTINUE_SEARCH;
	static LONG once = 0;
	if(InterlockedExchange(&once, 1))
		return EXCEPTION_CONTINUE_SEARCH;
	printf("BAD   a crash, in %s\n", GetCurrentThreadId() == s_testThread ? "the test's own thread" : "another thread");
	CONTEXT c = *e->ContextRecord;
	const uintptr_t base = uintptr_t(GetModuleHandleA(0));
	for(int i = 0; i < 40 && c.Rip; i++)
	{
		Dl_info m;
		const bool known = dladdr(reinterpret_cast<void*>(c.Rip), &m) != 0;
		HMODULE at = known ? GetModuleHandleA(m.dli_fname) : 0;
		std::string name;
		if(uintptr_t(at) == base)
		{
			uintptr_t best = 0;
			for(const auto& s : ClientSymbols(base))
				if(s.second <= c.Rip && s.second > best)
				{
					best = s.second;
					name = s.first;
				}
		}
		printf("      %s + 0x%llx %s\n", known ? strrchr(m.dli_fname, '\\') + 1 : "?", c.Rip - uintptr_t(at), name.c_str());
		DWORD64 image = 0, frame = 0;
		void* data = 0;
		if(PRUNTIME_FUNCTION f = RtlLookupFunctionEntry(c.Rip, &image, 0))
			RtlVirtualUnwind(UNW_FLAG_NHANDLER, image, c.Rip, f, &c, &data, &frame, 0);
		else
		{
			c.Rip = *reinterpret_cast<DWORD64*>(c.Rsp);
			c.Rsp += 8;
		}
	}
	_exit(9);
}

static int TestExec()
{
	static QList<QByteArray> what = QByteArray(qgetenv("HOOKTEST")).split(';');
	static std::vector<char*> argv(1, const_cast<char*>("OpenShores"));
	if(what.size() == 1 && what[0].isEmpty())
		what.clear();
	for(QByteArray& w : what)
		argv.push_back(w.data());
	argv.push_back(0);
	if(!freopen(qgetenv("HOOKTEST_OUT").constData(), "w", stdout))
		return 1;
	s_testThread = GetCurrentThreadId();
	ClientSymbols(uintptr_t(GetModuleHandleA(0)));
	AddVectoredExceptionHandler(1, OnCrash);
	setvbuf(stdout, 0, _IONBF, 0);
	const int result = TestMain(int(argv.size()) - 1, argv.data(), 0);
	_exit(result);
}
// The client's own threads stay out: they would use the objects that the test puts in the place of the client's.
static void NoThread(void*, int) {}
static const bool s_ours = ReplaceImport("_ZN12QApplication4execEv", reinterpret_cast<void*>(&TestExec)) &
		ReplaceImport("_ZN7QThread5startENS_8PriorityE", reinterpret_cast<void*>(&NoThread));
extern "C" __declspec(dllexport) int hook_test_ours() { return s_ours; }

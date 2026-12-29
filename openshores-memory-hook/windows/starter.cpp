// "OpenShores Hook Launcher.exe": looks whether everything is there, says what isn't, and starts the launcher (app\launcher.exe).
// The launcher and the hooks use the libraries of the game itself, so nothing else has to be installed. This program needs
// none of them (it is linked statically): without them Windows would only name the first that is missing, or none.
//   --check           only looks, and shows what it found
//   --check FILE      the same, into a file; its exit code is the number of things missing
//   anything else     goes on to the launcher
#include <windows.h>
#include <commdlg.h>
#include <cstdio>
#include <cstring>
#include <map>
#include <set>
#include <string>
#include <vector>

typedef std::wstring Str;

struct Known { const wchar_t* file; const wchar_t* what; };
const Known kWhat[] = {
	{ L"Qt5Core.dll", L"Qt 5, the base of the game's windows" }, { L"Qt5Gui.dll", L"Qt 5, drawing" }, { L"Qt5Widgets.dll", L"Qt 5, buttons and windows" },
	{ L"platforms\\qwindows.dll", L"Qt 5's connection to Windows" }, { L"libstdc++-6.dll", L"the C++ library" }, { L"libgcc_s_seh-1.dll", L"the compiler's own library" },
	{ L"libwinpthread-1.dll", L"threads" }, { L"OpenAL32.dll", L"sound: announcer, music, listening to voices" },
};
const char kBuild[] = "6b2b0b16-038cbfda-030a7000";		// OpenShores 2.0.9.1 (Windows), as in the hooks.

Str Env(const wchar_t* name)
{
	wchar_t v[32767];
	const DWORD n = GetEnvironmentVariableW(name, v, 32767);
	return n && n < 32767 ? Str(v, n) : Str();
}
bool IsFile(const Str& p)
{
	const DWORD a = GetFileAttributesW(p.c_str());
	return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY);
}
Str Folder(const Str& p) { return p.substr(0, p.find_last_of(L"\\/")); }
Str Name(const Str& p) { return p.substr(p.find_last_of(L"\\/") + 1); }
Str Lower(Str s) { CharLowerBuffW(&s[0], DWORD(s.size())); return s; }
Str Wide(const std::string& s)
{
	Str w(s.size() + 1, 0);
	w.resize(MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), &w[0], int(w.size())));
	return w;
}
std::string Narrow(const Str& s)
{
	std::string n(s.size() * 3 + 1, 0);
	n.resize(WideCharToMultiByte(CP_UTF8, 0, s.data(), int(s.size()), &n[0], int(n.size()), 0, 0));
	return n;
}
std::string Read(const Str& p, size_t most = size_t(-1))
{
	std::string all;
	FILE* f = _wfopen(p.c_str(), L"rb");
	if(!f)
		return all;
	char part[65536];
	for(size_t n; all.size() < most && (n = fread(part, 1, sizeof part, f)) > 0; )
		all.append(part, n);
	fclose(f);
	return all;
}

// What of a program file matters here. No file, or not a program: machine is 0.
struct Program
{
	WORD machine = 0;
	std::string build;
	std::vector<Str> needs;
};
Program Look(const Str& path, bool needs)
{
	Program r;
	const std::string d = Read(path, needs ? size_t(-1) : 4096);
	const auto in = [&](size_t at, size_t n) { return at <= d.size() && n <= d.size() - at; };
	if(!in(0, sizeof(IMAGE_DOS_HEADER)) || d.compare(0, 2, "MZ"))
		return r;
	const size_t at = reinterpret_cast<const IMAGE_DOS_HEADER*>(d.data())->e_lfanew;
	if(!in(at, sizeof(IMAGE_NT_HEADERS64)) || memcmp(&d[at], "PE\0", 4))
		return r;
	const IMAGE_NT_HEADERS64* h = reinterpret_cast<const IMAGE_NT_HEADERS64*>(&d[at]);
	r.machine = h->FileHeader.Machine;
	if(r.machine != IMAGE_FILE_MACHINE_AMD64)
		return r;
	char build[64];
	snprintf(build, sizeof build, "%08lx-%08lx-%08lx", h->FileHeader.TimeDateStamp, h->OptionalHeader.CheckSum, h->OptionalHeader.SizeOfImage);
	r.build = build;
	const IMAGE_SECTION_HEADER* s = IMAGE_FIRST_SECTION(h);
	const auto offset = [&](DWORD rva) -> size_t {
		for(int i = 0; i < h->FileHeader.NumberOfSections; i++)
			if(rva >= s[i].VirtualAddress && rva - s[i].VirtualAddress < s[i].SizeOfRawData)
				return rva - s[i].VirtualAddress + s[i].PointerToRawData;
		return size_t(-1); };
	if(!needs || !h->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT].VirtualAddress)
		return r;
	for(size_t i = offset(h->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT].VirtualAddress); in(i, sizeof(IMAGE_IMPORT_DESCRIPTOR)); i += sizeof(IMAGE_IMPORT_DESCRIPTOR))
	{
		const IMAGE_IMPORT_DESCRIPTOR* one = reinterpret_cast<const IMAGE_IMPORT_DESCRIPTOR*>(&d[i]);
		const size_t name = one->Name ? offset(one->Name) : size_t(-1);
		if(!in(name, 1))
			break;
		r.needs.push_back(Wide(d.c_str() + name));
	}
	return r;
}

Str Here()
{
	wchar_t p[32767];
	return Folder(Str(p, GetModuleFileNameW(0, p, 32767)));
}
Str Data() { return Env(L"LOCALAPPDATA"); }
Str Settings() { return Data() + L"\\openshores-hook-launcher\\settings.ini"; }

// A text from a JSON file or an INI file, as far as needed here: one line, with \\ for \ and \xNNNN or \uNNNN for a letter.
Str Text(const std::string& from, const std::string& after)
{
	const size_t at = from.find(after);
	if(at == std::string::npos)
		return Str();
	Str out;
	const Str s = Wide(from.substr(at + after.size(), 4000));
	const bool quoted = !s.empty() && s[0] == '"';
	for(size_t i = quoted; i < s.size() && s[i] != '"' && s[i] != '\r' && s[i] != '\n'; i++)
	{
		if(s[i] == '\\' && i + 1 < s.size())
		{
			i++;
			if(s[i] == 'x' || s[i] == 'u')
			{
				unsigned v = 0;
				int n = 0;
				for(; n < 4 && i + 1 < s.size() && iswxdigit(s[i + 1]); n++)
					v = v * 16 + (s[++i] <= '9' ? s[i] - '0' : (s[i] | 32) - 'a' + 10);
				out += wchar_t(v);
				continue;
			}
		}
		out += s[i];
	}
	return out;
}

// OpenShores.exe: as chosen in the launcher, then where the game's own launcher put it, then its usual place.
Str FindGame()
{
	std::vector<Str> places;
	places.push_back(Text("\n" + Read(Settings()), "\ngame="));
	for(const Str& root : { Data(), Env(L"APPDATA") })
	{
		const std::string json = Read(root + L"\\OpenShores-Launcher\\config.json");
		Str p = Text(json, "\"installPath\": ");
		places.push_back(p.empty() ? Text(json, "\"installPath\":") : p);
	}
	places.push_back(Data() + L"\\OpenShores");
	for(Str& p : places)
	{
		for(wchar_t& c : p)
			if(c == '/')
				c = '\\';
		if(p.empty())
			continue;
		if(IsFile(p) && Lower(Name(p)) == L"openshores.exe")
			return p;
		if(IsFile(p + L"\\OpenShores.exe"))
			return p + L"\\OpenShores.exe";
	}
	return Str();
}

bool OfWindows(const Str& file)
{
	wchar_t system[MAX_PATH];
	GetSystemDirectoryW(system, MAX_PATH);
	return IsFile(Str(system) + L"\\" + file) || Lower(file).compare(0, 11, L"api-ms-win-") == 0;
}

struct Report
{
	std::vector<Str> missing, notes;
	Str game;
};

Report Check()
{
	Report r;
	const Str app = Here() + L"\\app";
	// Our own files: a zip that was opened, but not unpacked, gives only this program.
	std::vector<Str> ours = { app + L"\\launcher.exe", app + L"\\plugins\\generic\\openshoreshooks.dll" };
	for(const wchar_t* hook : { L"civilian-traffic", L"hull-volume", L"ingame-settings", L"live-displays" })
	{
		ours.push_back(app + L"\\hooks\\" + hook + L"\\" + hook + L".dll");
		ours.push_back(app + L"\\hooks\\" + hook + L"\\hook.json");
	}
	for(const Str& f : ours)
		if(!IsFile(f))
			r.missing.push_back(L"app" + f.substr(app.size()) + L"\n    A part of this launcher.\n    Unpack the whole zip into a folder, and start it from there.");
	r.game = FindGame();
	if(r.game.empty())
	{
		r.missing.push_back(L"OpenShores.exe\n    The game itself, client 2.0.9.1 for Windows. The libraries that the launcher needs (Qt 5, OpenAL, the C++ library) come with it.\n"
				L"    Install it with OpenShores' own launcher. If it is in another folder, you can point to it after this message.");
	}
	else
	{
		const Str folder = Folder(r.game);
		const Program game = Look(r.game, false);
		if(game.machine != IMAGE_FILE_MACHINE_AMD64)
			r.missing.push_back(L"OpenShores.exe, 64 bits\n    " + r.game + L" is no 64-bit program for Windows.\n    Install the game again with its own launcher.");
		else if(game.build != kBuild)
			r.notes.push_back(L"This isn't the build of the game that the hooks know (OpenShores 2.0.9.1). They stay off in it; look for a newer version of this launcher. (Found: "
					+ Wide(game.build) + L")");
		// All that is needed, by what the files themselves say, and what those need in turn.
		std::set<Str> seen;
		std::map<Str, Str> by;
		std::vector<Str> todo;
		const auto want = [&](const Str& file, const Str& who) {
			if(seen.insert(Lower(file)).second)
			{
				todo.push_back(file);
				by[file] = who;
			} };
		for(const Str& f : ours)
			if(IsFile(f) && f.size() > 4 && Lower(f.substr(f.size() - 4)) != L"json")
				for(const Str& n : Look(f, true).needs)
					want(n, Name(f));
		want(L"platforms\\qwindows.dll", L"launcher.exe");
		want(L"OpenAL32.dll", L"live-displays.dll");
		for(size_t i = 0; i < todo.size(); i++)
		{
			const Str file = todo[i];
			const Str at = folder + L"\\" + file;
			if(!IsFile(at))
			{
				if(OfWindows(file))
					continue;
				Str what = L"a library that " + by[file] + L" needs";
				for(const Known& k : kWhat)
					if(Lower(k.file) == Lower(file))
						what = k.what;
				r.missing.push_back(file + L"\n    " + what + L".\n    It belongs in the game's folder, " + folder + L". Let the game's own launcher repair or reinstall the game.");
				continue;
			}
			const Program p = Look(at, true);
			if(p.machine != IMAGE_FILE_MACHINE_AMD64)
				r.missing.push_back(file + L", 64 bits\n    The one in " + folder + L" is damaged, or no 64-bit library.\n    Let the game's own launcher repair or reinstall the game.");
			for(const Str& n : p.needs)
				want(n, file);
		}
		if(IsFile(folder + L"\\Qt5Core.dll") && Read(folder + L"\\Qt5Core.dll").find("Qt 5.15.") == std::string::npos)
			r.missing.push_back(L"Qt 5.15\n    The Qt5Core.dll in " + folder + L" is another version.\n    Let the game's own launcher repair or reinstall the game.");
	}
	wchar_t found[MAX_PATH];
	if(!IsFile(Here() + L"\\ffmpeg.exe") && !IsFile(Env(L"LOCALAPPDATA") + L"\\openshores-hook-launcher\\ffmpeg.exe") && !SearchPathW(0, L"ffmpeg.exe", 0, MAX_PATH, found, 0))
		r.notes.push_back(L"ffmpeg.exe isn't here. Only needed for videos on buildings; pictures and GIFs work without it. The launcher offers to download it when there are videos.");
	return r;
}

Str Tell(const Report& r)
{
	Str t;
	if(!r.missing.empty())
	{
		t = r.missing.size() == 1 ? L"This is missing:\n" : L"These " + std::to_wstring(r.missing.size()) + L" things are missing:\n";
		for(const Str& m : r.missing)
			t += L"\n\x2022 " + m + L"\n";
	}
	else
		t = L"Everything that is needed is there.\nThe game: " + r.game + L"\n";
	for(const Str& n : r.notes)
		t += L"\nNote: " + n + L"\n";
	return t;
}

void Log(const Str& text)
{
	const Str dir = Data() + L"\\openshores-hook-launcher";
	CreateDirectoryW(dir.c_str(), 0);
	if(FILE* f = _wfopen((dir + L"\\starter.log").c_str(), L"ab"))
	{
		SYSTEMTIME t;
		GetLocalTime(&t);
		fprintf(f, "%04d-%02d-%02d %02d:%02d:%02d %s\r\n", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond, Narrow(text).c_str());
		fclose(f);
	}
}

int WINAPI wWinMain(HINSTANCE, HINSTANCE, wchar_t*, int)
{
	const wchar_t* const title = L"OpenShores Hook Launcher";
	int argc = 0;
	wchar_t** argv = CommandLineToArgvW(GetCommandLineW(), &argc);
	Report r = Check();
	if(argc > 1 && !wcscmp(argv[1], L"--check"))
	{
		if(argc > 2)
		{
			if(FILE* f = _wfopen(argv[2], L"wb"))
			{
				fputs(Narrow(Tell(r)).c_str(), f);
				fclose(f);
			}
			return int(r.missing.size());
		}
		MessageBoxW(0, Tell(r).c_str(), title, r.missing.empty() ? MB_ICONINFORMATION : MB_ICONWARNING);
		return int(r.missing.size());
	}
	if(!r.missing.empty())
	{
		Log(Tell(r));
		MessageBoxW(0, (L"The launcher can't start yet.\n\n" + Tell(r) + L"\nThis list is also in " + Data() + L"\\openshores-hook-launcher\\starter.log").c_str(), title, MB_ICONWARNING);
		if(!r.game.empty())
			return 1;
		wchar_t file[32767] = L"";
		OPENFILENAMEW o = {};
		o.lStructSize = sizeof o;
		o.lpstrFilter = L"OpenShores.exe\0OpenShores.exe\0";
		o.lpstrFile = file;
		o.nMaxFile = 32767;
		o.lpstrTitle = L"Where is OpenShores.exe?";
		o.Flags = OFN_FILEMUSTEXIST | OFN_HIDEREADONLY | OFN_NOCHANGEDIR;
		if(!GetOpenFileNameW(&o))
			return 1;
		Str chosen = file;
		for(wchar_t& c : chosen)
			if(c == '\\')
				c = '/';		// As Qt writes it.
		CreateDirectoryW((Data() + L"\\openshores-hook-launcher").c_str(), 0);
		WritePrivateProfileStringW(L"General", L"game", chosen.c_str(), Settings().c_str());
		r = Check();
		if(!r.missing.empty())
		{
			Log(Tell(r));
			MessageBoxW(0, (L"The launcher can't start yet.\n\n" + Tell(r)).c_str(), title, MB_ICONWARNING);
			return 1;
		}
	}
	wchar_t me[32767];
	GetModuleFileNameW(0, me, 32767);
	const Str game = Folder(r.game), app = Here() + L"\\app";
	SetEnvironmentVariableW(L"OPENSHORES_HOOK_STARTER", me);
	SetEnvironmentVariableW(L"PATH", (game + L";" + Here() + L";" + Env(L"PATH")).c_str());
	SetEnvironmentVariableW(L"QT_PLUGIN_PATH", game.c_str());
	Str command = L"\"" + app + L"\\launcher.exe\"";
	for(int i = 1; i < argc; i++)
		command += L" \"" + Str(argv[i]) + L"\"";
	STARTUPINFOW s = {};
	s.cb = sizeof s;
	PROCESS_INFORMATION p = {};
	if(!CreateProcessW((app + L"\\launcher.exe").c_str(), &command[0], 0, 0, FALSE, 0, 0, app.c_str(), &s, &p))
	{
		const Str why = L"Windows couldn't start app\\launcher.exe (error " + std::to_wstring(GetLastError()) + L"). A virus scanner may have blocked it.";
		Log(why);
		MessageBoxW(0, why.c_str(), title, MB_ICONERROR);
		return 1;
	}
	// Ended by Windows itself: a library that doesn't fit, for one.
	DWORD code = 0;
	if(WaitForSingleObject(p.hProcess, 4000) == WAIT_OBJECT_0 && GetExitCodeProcess(p.hProcess, &code) && code >= 0xC0000000)
	{
		wchar_t number[32];
		swprintf(number, 32, L"0x%08lX", code);
		const Str why = L"The launcher stopped right away (" + Str(number) + L").\n" + (code == 0xC0000135 || code == 0xC0000139 ?
				Str(L"A library is missing, or another version than it needs. Let the game's own launcher repair the game.") : Str(L"")) + L"\n\n" + Tell(r);
		Log(why);
		MessageBoxW(0, why.c_str(), title, MB_ICONERROR);
		return 1;
	}
	return 0;
}

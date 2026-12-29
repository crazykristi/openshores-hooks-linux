// OpenShores Linux hook: the hull volume counted fast, inside the stock client.
//
// Loaded with LD_PRELOAD. Changes two things in the running client's memory and
// nothing on disk (see README.md):
//   1. AuScHull's virtual table entry for HullVolumeVoxels points to CountHull.
//   2. The one call of AuScSilhouette3d::Volume in the game's HullVolumeVoxels
//      goes through CaptureVolume, which keeps a copy of the final silhouette.
//
// The counting method and the class layouts come from the Shores of Hazeron
// source, (c) Hazeron Freehold LLC, under the Shores of Hazeron License
// (LICENSE-Shores-of-Hazeron.txt).

#include "game/aumatrix4x4.h"
#include "game/aupoint.h"
#include <QImage>
#include <QMap>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <elf.h>
#include <fcntl.h>
#include <link.h>
#include <memory>
#include <string>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>
#include <unordered_map>
#include <vector>

#define d_FeetPerMeter (3.28083989501312)
#define EXPORT extern "C" __attribute__((visibility("default")))

namespace {

// ------------------------------------------------------------ the known client

// Client builds this hook was tested on (the ELF build id). On any other it does
// nothing: run test/run.sh on a new build before adding it here.
struct KnownBuild { const char* id; const char* name; };
const KnownBuild kKnown[] = {
	{ "f8266591c6b08ebd974ebab40949342381c9b7f2", "OpenShores 2.0.9.1 (Linux)" },
	{ "6b2b0b16-038cbfda-030a7000", "OpenShores 2.0.9.1 (Windows)" },
};

typedef QMap<AuPoint, bool> VoxelMap;

// The game's AuScSilhouette3d (src/lib/math/auscsilhouette.h), member for member.
struct Silhouette
{
	float margin;
	double xyMax, xyMin;
	QImage xy;
	double xzMax, xzMin;
	QImage xz;
	double yzMax, yzMin;
	QImage yz;

	AuPoint Center() const { return AuPoint((yzMin + yzMax)/2, (xzMin + xzMax)/2, (xyMin + xyMax)/2); }
	bool IsValid() const { return !xy.isNull() && !xz.isNull() && !yz.isNull(); }
};

typedef quint32 (*HullVolumeVoxelsFn)(const void* hull, quint16 partId, const void* parts, VoxelMap& voxels, double voxelSize);
typedef double (*VolumeFn)(const Silhouette*);
typedef bool (*IsInsideFn)(const Silhouette*, const AuPoint&);
typedef bool (*HullExtentsFn)(const void* hull, AuPoint& mn, AuPoint& mx);

HullVolumeVoxelsFn g_original = 0;
VolumeFn g_volume = 0;
IsInsideFn g_isInside = 0;
HullExtentsFn g_hullExtents = 0;
volatile bool g_enabled = false;
volatile unsigned long long g_fastCounts = 0, g_fallbacks = 0;
const void* volatile g_lastParts = 0;
int g_testFailAt = 0, g_testParts = 0;		// The test makes the check fail at this part (0: never).

// --------------------------------------------------------------------- the log

void Log(const char* format, ...)
{
	const char* state = getenv("XDG_STATE_HOME");
	const char* home = getenv("HOME");
	std::string dir = state && *state ? state : std::string(home ? home : "/tmp") + "/.local/state";
	mkdir(dir.c_str(), 0700);
	dir += "/openshores-linux-hook";
	mkdir(dir.c_str(), 0700);
	FILE* f = fopen((dir + "/hook.log").c_str(), "a");
	if(!f)
		return;
	char when[32];
	time_t now = time(0);
	struct tm t;
	localtime_r(&now, &t);
	strftime(when, sizeof when, "%Y-%m-%d %H:%M:%S", &t);
	fprintf(f, "%s [%d] ", when, int(getpid()));
	va_list a;
	va_start(a, format);
	vfprintf(f, format, a);
	va_end(a);
	fputc('\n', f);
	fclose(f);
}

double Seconds()
{
	timespec t;
	clock_gettime(CLOCK_MONOTONIC, &t);
	return t.tv_sec + t.tv_nsec / 1e9;
}

// ------------------------------------------------------------------- the cubes

// The cubes counted so far, over all hull parts: bits in columns along z. Each
// coordinate value gets a number by its exact value, so two cubes are the same
// just when the game's map would have them equal.
class VoxelSet
{
public:
	int Index(int axis, double v)
	{
		v += 0.0;		// -0 as 0
		quint64 bits;
		memcpy(&bits, &v, sizeof bits);
		auto r = m_index[axis].emplace(bits, int(m_values[axis].size()));
		if(r.second)
			m_values[axis].push_back(v);
		return r.first->second;
	}
	std::vector<quint64>& Column(int x, int y) { return m_columns[quint64(quint32(x)) << 32 | quint32(y)]; }
	void Add(std::vector<quint64>& column, int z)
	{
		if(size_t(z >> 6) >= column.size())
			column.resize((z >> 6) + 1, 0);
		const quint64 bit = quint64(1) << (z & 63);
		if(!(column[z >> 6] & bit))
		{
			column[z >> 6] |= bit;
			++m_count;
		}
	}
	// A row of cubes along z: bit i is the cube at number zi[i]; 'inOrder' when
	// those numbers follow each other.
	void AddRow(std::vector<quint64>& column, const std::vector<quint64>& row, const std::vector<int>& zi, bool inOrder)
	{
		if(!inOrder)
		{
			for(size_t w = 0; w < row.size(); w++)
				for(quint64 v = row[w]; v; v &= v - 1)
					Add(column, zi[(w << 6) + __builtin_ctzll(v)]);
			return;
		}
		const size_t need = (size_t(zi[0]) + zi.size() + 63) >> 6;
		if(column.size() < need)
			column.resize(need, 0);
		for(size_t w = 0; w < row.size(); w++)
		{
			if(!row[w])
				continue;
			const size_t at = zi[0] + (w << 6);
			const int shift = at & 63;
			Or(column[at >> 6], row[w] << shift);
			if(shift && row[w] >> (64 - shift))
				Or(column[(at >> 6) + 1], row[w] >> (64 - shift));
		}
	}
	quint64 Count() const { return m_count; }
	// The cubes as the game keeps them, to go on the game's way.
	void CopyTo(VoxelMap& map) const
	{
		for(auto c = m_columns.begin(); c != m_columns.end(); ++c)
			for(size_t w = 0; w < c->second.size(); w++)
				for(quint64 v = c->second[w]; v; v &= v - 1)
					map.insert(AuPoint(m_values[0][c->first >> 32], m_values[1][quint32(c->first)],
							m_values[2][(w << 6) + __builtin_ctzll(v)]), true);
	}

private:
	void Or(quint64& word, quint64 bits)
	{
		m_count += __builtin_popcountll(bits & ~word);
		word |= bits;
	}
	std::unordered_map<quint64, int> m_index[3];
	std::vector<double> m_values[3];
	std::unordered_map<quint64, std::vector<quint64> > m_columns;
	quint64 m_count = 0;
};

// --------------------------------------------------- the silhouettes, by views

AuMatrix4x4 Projection(const QImage& img, const AuMatrix4x4& model)
{
	AuMatrix4x4 proj;
	proj.Translate(img.width()/2, img.height()/2, 0);
	proj.Scale(2/d_FeetPerMeter, 2/d_FeetPerMeter, 1);
	proj *= model;
	return proj;
}

// A pixel of a view for a point, as IsPointInSilhouette works it out.
void Pixel(const AuPoint& loc, const AuMatrix4x4& proj, int& x, int& y)
{
	const AuPoint p(proj.Project(loc).Rounded());
	x = int(p.x);
	y = int(p.y);
}

bool IsWhite(const QImage& img, int x, int y)
{
	return x >= 0 && x < img.width() && y >= 0 && y < img.height() && img.pixel(x, y) == qRgb(255,255,255);
}

// 0 outside, 1 inside, 2 not certain: each view's pixel depends on two of the
// point's coordinates; the third comes in only by the rounding of a turn of
// pi/2. When both ends of the third coordinate's range (a, b) give one pixel, so
// does all between them. Otherwise the game is asked about each cube.
quint8 Look(const QImage& img, const AuMatrix4x4& proj, const AuPoint& a, const AuPoint& b)
{
	int ax, ay, bx, by;
	Pixel(a, proj, ax, ay);
	Pixel(b, proj, bx, by);
	return ax != bx || ay != by ? 2 : IsWhite(img, ax, ay) ? 1 : 0;
}

void SetBit(std::vector<quint64>& row, size_t start, int i)
{
	row[start + (i >> 6)] |= quint64(1) << (i & 63);
}

// Counts one hull part's cubes into 'set'. False when a check against the
// game's own test fails; 'set' may then hold some of the part's cubes.
bool CountCubes(const Silhouette& s, const AuPoint& mymin, int nx, int ny, int nz, double size, VoxelSet& set)
{
	AuMatrix4x4 tXY, tXZ, tYZ;
	tXY.Translate(-s.Center());
	tXZ.RotateX(-PI/2);
	tXZ.Translate(-s.Center());
	tYZ.RotateZ(-PI/2);
	tYZ.RotateY(-PI/2);
	tYZ.Translate(-s.Center());
	const AuMatrix4x4 xy = Projection(s.xy, tXY), xz = Projection(s.xz, tXZ), yz = Projection(s.yz, tYZ);
	for(const AuMatrix4x4* m : { &xy, &xz, &yz })
	{
		const double* c = m->GLMatrix();
		if(c[3] != 0 || c[7] != 0 || c[11] != 0 || c[15] != 1)
			return false;		// It would divide by w; Look's reasoning needs that it does not.
	}

	std::vector<double> xs(nx), ys(ny), zs(nz);
	std::vector<int> xi(nx), yi(ny), zi(nz);
	for(int i = 0; i < nx; i++)
		xi[i] = set.Index(0, xs[i] = (mymin + AuPoint(i, 0, 0) * size).x);
	for(int i = 0; i < ny; i++)
		yi[i] = set.Index(1, ys[i] = (mymin + AuPoint(0, i, 0) * size).y);
	for(int i = 0; i < nz; i++)
		zi[i] = set.Index(2, zs[i] = (mymin + AuPoint(0, 0, i) * size).z);
	bool inOrder = true;
	for(int i = 0; i < nz; i++)
		inOrder = inOrder && zi[i] == zi[0] + i;

	// The views: the top's pixel for each x and y, the side's and front's rows
	// along z for each x and each y.
	const size_t words = (nz + 63) / 64;
	std::vector<quint8> top(size_t(nx) * ny, 0);
	std::vector<quint64> sideIn(nx * words, 0), sideAsk(nx * words, 0), frontIn(ny * words, 0), frontAsk(ny * words, 0);
	const auto xOut = [&](int i) { return xs[i] <= s.yzMin || xs[i] >= s.yzMax; };
	const auto yOut = [&](int i) { return ys[i] <= s.xzMin || ys[i] >= s.xzMax; };
	const auto zOut = [&](int i) { return zs[i] <= s.xyMin || zs[i] >= s.xyMax; };
	for(int ix = 0; ix < nx; ix++)
	{
		if(xOut(ix))
			continue;
		for(int iy = 0; iy < ny; iy++)
			if(!yOut(iy))
				top[size_t(ix) * ny + iy] = Look(s.xy, xy, AuPoint(xs[ix], ys[iy], zs.front()), AuPoint(xs[ix], ys[iy], zs.back()));
		for(int iz = 0; iz < nz; iz++)
			if(!zOut(iz))
			{
				const quint8 v = Look(s.xz, xz, AuPoint(xs[ix], ys.front(), zs[iz]), AuPoint(xs[ix], ys.back(), zs[iz]));
				if(v)
					SetBit(v == 1 ? sideIn : sideAsk, ix * words, iz);
			}
	}
	for(int iy = 0; iy < ny; iy++)
	{
		if(yOut(iy))
			continue;
		for(int iz = 0; iz < nz; iz++)
			if(!zOut(iz))
			{
				const quint8 v = Look(s.yz, yz, AuPoint(xs.front(), ys[iy], zs[iz]), AuPoint(xs.back(), ys[iy], zs[iz]));
				if(v)
					SetBit(v == 1 ? frontIn : frontAsk, iy * words, iz);
			}
	}

	const auto cube = [&](int ix, int iy, int iz) { return mymin + AuPoint(ix, iy, iz) * size; };
	// The three views against the game's own answer, on cubes spread over the box.
	quint64 state = 88172645463325252ULL;
	for(int n = 0; n < 4000; n++)
	{
		state ^= state << 13;
		state ^= state >> 7;
		state ^= state << 17;
		const int ix = state % nx, iy = (state >> 20) % ny, iz = (state >> 40) % nz;
		const quint8 t = top[size_t(ix) * ny + iy];
		const quint64 bit = quint64(1) << (iz & 63);
		const size_t a = ix * words + (iz >> 6), b = iy * words + (iz >> 6);
		if(t == 2 || (sideAsk[a] & bit) || (frontAsk[b] & bit))
			continue;		// The game is asked about these anyway.
		if((t == 1 && (sideIn[a] & bit) && (frontIn[b] & bit)) != g_isInside(&s, cube(ix, iy, iz)))
			return false;
	}

	std::vector<quint64> in(words), ask(words);
	for(int ix = 0; ix < nx; ix++)
		for(int iy = 0; iy < ny; iy++)
		{
			const quint8 t = top[size_t(ix) * ny + iy];
			if(!t)
				continue;
			quint64 anyIn = 0, anyAsk = 0;
			for(size_t w = 0; w < words; w++)
			{
				const quint64 si = sideIn[ix * words + w], sa = sideAsk[ix * words + w];
				const quint64 fi = frontIn[iy * words + w], fa = frontAsk[iy * words + w];
				const quint64 maybe = (si | sa) & (fi | fa);
				in[w] = t == 1 ? si & fi : 0;
				ask[w] = maybe & ~in[w];
				anyIn |= in[w];
				anyAsk |= ask[w];
			}
			if(!anyIn && !anyAsk)
				continue;
			std::vector<quint64>& column = set.Column(xi[ix], yi[iy]);
			if(anyIn)
				set.AddRow(column, in, zi, inOrder);
			for(size_t w = 0; anyAsk && w < words; w++)
				for(quint64 v = ask[w]; v; v &= v - 1)
				{
					const int iz = int(w << 6) + __builtin_ctzll(v);
					if(g_isInside(&s, cube(ix, iy, iz)))
						set.Add(column, zi[iz]);
				}
		}
	return true;
}

// ------------------------------------------------------------------- the hooks

// One count of a ship: the game calls HullVolumeVoxels for each hull part with
// the same map, which starts out empty.
struct Session
{
	const VoxelMap* map = 0;
	std::unique_ptr<VoxelSet> set;
	bool gameWay = false;				// The rest of this count is the game's.
	double started = 0;
};
thread_local Session t_session;
thread_local Silhouette* t_capture = 0;		// Where CaptureVolume puts its copy, when wanted.
thread_local bool t_captured = false;

#ifdef _WIN32
// There, Volume is built into its caller. What it measures is what the last Build made, the one without a margin.
typedef void (*BuildFn)(Silhouette*, const void* faces, float margin);
BuildFn g_build = 0;

void CaptureBuild(Silhouette* s, const void* faces, float margin)
{
	g_build(s, faces, margin);
	if(t_capture && margin == 0)
	{
		*t_capture = *s;		// The images are shared, not copied.
		t_captured = true;
	}
}
#else
double CaptureVolume(const Silhouette* s)
{
	if(t_capture)
	{
		*t_capture = *s;		// The images are shared, not copied.
		t_captured = true;
	}
	return g_volume(s);
}
#endif

// The game reads only the map's size, so the map holds one cube and the count.
void ShowCount(VoxelMap& map, quint64 count)
{
	if(!count)
		return;
	if(map.isEmpty())
		map.insert(AuPoint(), true);
	(*reinterpret_cast<QMapDataBase**>(&map))->size = int(quint32(count));		// Past 2^31 it wraps, as the game's own does.
}

quint32 GameWay(const void* hull, quint16 partId, const void* parts, VoxelMap& voxels, double size, const VoxelSet& before,
		const char* why)
{
	Log("hull volume: part %u counted the game's way (%s)", unsigned(partId), why);
	g_fallbacks++;
	voxels.clear();
	before.CopyTo(voxels);
	t_session.gameWay = true;
	t_session.set.reset();
	return g_original(hull, partId, parts, voxels, size);
}

quint32 CountHull(const void* hull, quint16 partId, const void* parts, VoxelMap& voxels, double size)
{
	g_lastParts = parts;
	Session& session = t_session;
	if(voxels.isEmpty())
	{
		session.map = &voxels;
		session.set.reset(new VoxelSet);
		session.gameWay = !g_enabled;
	}
	if(session.gameWay || session.map != &voxels || !session.set)
		return g_original(hull, partId, parts, voxels, size);

	// The game's own code gathers the faces and makes the silhouettes. With
	// cubes this big the whole ship is one cube, so its slow loop does not run.
	Silhouette silhouette;
	VoxelMap oneCube;
	t_captured = false;
	t_capture = &silhouette;
	const quint32 volume = g_original(hull, partId, parts, oneCube, 1e9);
	t_capture = 0;
	if(!t_captured)
	{
		if(oneCube.isEmpty())
			return volume;		// No faces: no cubes either.
		return GameWay(hull, partId, parts, voxels, size, *session.set, "no silhouette seen");
	}

	AuPoint mn, mx;
	if(!g_hullExtents(hull, mn, mx))
		return GameWay(hull, partId, parts, voxels, size, *session.set, "no faces of its own");
	mn.Round(size);
	mx.Round(size);
	VoxelSet& set = *session.set;
	if(mn == mx)
	{
		const int x = set.Index(0, mn.x), y = set.Index(1, mn.y), z = set.Index(2, mn.z);
		set.Add(set.Column(x, y), z);
		ShowCount(voxels, set.Count());
		return volume;
	}
	if(!silhouette.IsValid())
		return volume;			// The game finds no cube inside.
	int n[3];
	const double len[3] = { mx.x - mn.x, mx.y - mn.y, mx.z - mn.z };
	for(int a = 0; a < 3; a++)
		n[a] = (size == 1 ? int(round(len[a])) : int(round(len[a] / size))) + 1;
	if(!(size > 0) || n[0] < 1 || n[1] < 1 || n[2] < 1 || double(n[0]) * n[1] * n[2] > 4e10)
		return GameWay(hull, partId, parts, voxels, size, set, "a box out of range");
	const double start = Seconds();
	std::unique_ptr<VoxelSet> before;
	if(set.Count())
		before.reset(new VoxelSet(set));
	const bool counted = CountCubes(silhouette, mn, n[0], n[1], n[2], size, set);
	if(!counted || (g_testFailAt && ++g_testParts == g_testFailAt))
	{
		g_enabled = false;		// Not the code this was made for: leave the game alone from here on.
		return GameWay(hull, partId, parts, voxels, size, before ? *before : VoxelSet(), "a check failed; the hook is now off");
	}
	ShowCount(voxels, set.Count());
	g_fastCounts++;
	if(double(n[0]) * n[1] * n[2] > 2e7)
		Log("hull volume: part %u, %d x %d x %d cubes counted in %.2f s; %llu inside so far", unsigned(partId), n[0], n[1], n[2],
				Seconds() - start, (unsigned long long)set.Count());
	return volume;
}

// ----------------------------------------------------------------- installation

struct Client
{
	uintptr_t base = 0;
	std::string buildId;
	uintptr_t original = 0, originalSize = 0, volume = 0, isInside = 0, extents = 0, vtable = 0, vtableSize = 0;
};

#ifdef _WIN32
void ThisClient(Client& c) { c.base = ClientBase(c.buildId); }

bool FindSymbols(Client& c)
{
	const std::unordered_map<std::string, uintptr_t>& all = ClientSymbols(c.base);
	const auto at = [&](const char* name) { const auto i = all.find(name); return i == all.end() ? uintptr_t(0) : i->second; };
	c.original = at("_ZNK8AuScHull16HullVolumeVoxelsEtRK9AuScPartsR4QMapI7AuPointbEd");
	c.volume = at("_ZN16AuScSilhouette3d5BuildERK12AuScFaceListf");		// The function whose calls are changed.
	c.isInside = at("_ZNK16AuScSilhouette3d8IsInsideERK7AuPoint");
	c.extents = at("_ZNK8AuScHull11HullExtentsER7AuPointS1_");
	c.vtable = at("_ZTV8AuScHull");
	c.originalSize = c.original ? ClientFunctionSize(c.original) : 0;
	uintptr_t next = c.vtable + 0x4000;		// The table ends where the next thing begins.
	for(const auto& s : all)
		if(s.second > c.vtable && s.second < next)
			next = s.second;
	c.vtableSize = next - c.vtable;
	return c.original && c.originalSize && c.volume && c.isInside && c.extents && c.vtable;
}
#else
int FindMain(dl_phdr_info* info, size_t, void* data)
{
	Client& c = *static_cast<Client*>(data);
	c.base = info->dlpi_addr;		// The program itself comes first.
	for(int i = 0; i < info->dlpi_phnum; i++)
		if(info->dlpi_phdr[i].p_type == PT_NOTE)
		{
			const char* p = reinterpret_cast<const char*>(info->dlpi_addr + info->dlpi_phdr[i].p_vaddr);
			const char* end = p + info->dlpi_phdr[i].p_memsz;
			while(p + sizeof(ElfW(Nhdr)) <= end)
			{
				const ElfW(Nhdr)* note = reinterpret_cast<const ElfW(Nhdr)*>(p);
				const char* name = p + sizeof *note;
				const unsigned char* desc = reinterpret_cast<const unsigned char*>(name + ((note->n_namesz + 3) & ~3u));
				if(note->n_type == NT_GNU_BUILD_ID && note->n_namesz == 4 && !memcmp(name, "GNU", 4))
					for(unsigned k = 0; k < note->n_descsz; k++)
					{
						char hex[3];
						snprintf(hex, sizeof hex, "%02x", desc[k]);
						c.buildId += hex;
					}
				p = reinterpret_cast<const char*>(desc) + ((note->n_descsz + 3) & ~3u);
			}
		}
	return 1;
}

// The addresses from the program file's own symbol table.
bool FindSymbols(Client& c)
{
	const int fd = open("/proc/self/exe", O_RDONLY | O_CLOEXEC);
	struct stat st;
	if(fd < 0 || fstat(fd, &st) != 0)
		return false;
	void* map = mmap(0, st.st_size, PROT_READ, MAP_PRIVATE, fd, 0);
	close(fd);
	if(map == MAP_FAILED)
		return false;
	const char* file = static_cast<const char*>(map);
	const Elf64_Ehdr* eh = reinterpret_cast<const Elf64_Ehdr*>(file);
	const Elf64_Shdr* sh = reinterpret_cast<const Elf64_Shdr*>(file + eh->e_shoff);
	for(int i = 0; i < eh->e_shnum; i++)
	{
		if(sh[i].sh_type != SHT_SYMTAB)
			continue;
		const Elf64_Sym* sym = reinterpret_cast<const Elf64_Sym*>(file + sh[i].sh_offset);
		const char* names = file + sh[sh[i].sh_link].sh_offset;
		for(size_t k = 0; k < sh[i].sh_size / sizeof(Elf64_Sym); k++)
		{
			const char* n = names + sym[k].st_name;
			const uintptr_t at = c.base + sym[k].st_value;
			if(!strcmp(n, "_ZNK8AuScHull16HullVolumeVoxelsEtRK9AuScPartsR4QMapI7AuPointbEd"))
			{
				c.original = at;
				c.originalSize = sym[k].st_size;
			}
			else if(!strcmp(n, "_ZNK16AuScSilhouette3d6VolumeEv"))
				c.volume = at;
			else if(!strcmp(n, "_ZNK16AuScSilhouette3d8IsInsideERK7AuPoint"))
				c.isInside = at;
			else if(!strcmp(n, "_ZNK8AuScHull11HullExtentsER7AuPointS1_"))
				c.extents = at;
			else if(!strcmp(n, "_ZTV8AuScHull"))
			{
				c.vtable = at;
				c.vtableSize = sym[k].st_size;
			}
		}
	}
	munmap(map, st.st_size);
	return c.original && c.originalSize && c.volume && c.isInside && c.extents && c.vtable && c.vtableSize;
}

void ThisClient(Client& c) { dl_iterate_phdr(FindMain, &c); }
#endif

bool WriteMemory(void* at, const void* data, size_t size, int after)
{
	const uintptr_t page = sysconf(_SC_PAGESIZE), from = uintptr_t(at) & ~(page - 1);
	const size_t len = uintptr_t(at) + size - from;
	if(mprotect(reinterpret_cast<void*>(from), len, PROT_READ | PROT_WRITE) != 0)
		return false;
	memcpy(at, data, size);
	return mprotect(reinterpret_cast<void*>(from), len, after) == 0;
}

// A jump to 'target' within reach of a call at 'site'.
void* MakeJump(uintptr_t site, void* target)
{
	const uintptr_t page = sysconf(_SC_PAGESIZE);
	for(uintptr_t away = 0x10000000; away < 0x70000000; away += 0x1000000)
		for(int way = -1; way <= 1; way += 2)
		{
			void* want = reinterpret_cast<void*>((site + way * intptr_t(away)) & ~(page - 1));
#ifdef _WIN32
			// Windows gives out memory in steps of 64 kB.
			void* got = VirtualAlloc(reinterpret_cast<void*>(uintptr_t(want) & ~uintptr_t(0xffff)), page, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
			if(!got)
				continue;
			unsigned char code[14] = { 0xff, 0x25, 0, 0, 0, 0 };
			memcpy(code + 6, &target, 8);
			memcpy(got, code, sizeof code);
			DWORD before;
			return VirtualProtect(got, page, PAGE_EXECUTE_READ, &before) ? got : 0;
#else
			void* got = mmap(want, page, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0);
			if(got == MAP_FAILED)
				continue;
			if(got != want)
			{
				munmap(got, page);
				continue;
			}
			unsigned char code[14] = { 0xff, 0x25, 0, 0, 0, 0 };		// jmp *(%rip), then the address.
			memcpy(code + 6, &target, 8);
			memcpy(got, code, sizeof code);
			if(mprotect(got, page, PROT_READ | PROT_EXEC) == 0)
				return got;
			munmap(got, page);
			return 0;
#endif
		}
	return 0;
}

void Install()
{
	Client c;
	ThisClient(c);
	const char* known = 0;
	for(const KnownBuild& k : kKnown)
		if(c.buildId == k.id)
			known = k.name;
	const bool any = getenv("OPENSHORES_HOOK_TEST_ANY_BUILD") != 0;		// For test/run.sh only.
	if(!known && !any)
	{
		Log("off: this client build is not known (build id %s)", c.buildId.c_str());
		return;
	}
	if(!FindSymbols(c))
	{
		Log("off: the client's symbols were not found");
		return;
	}
	// The one table entry that holds the function.
	uintptr_t* slot = 0;
	int entries = 0;
	for(uintptr_t a = c.vtable; a + 8 <= c.vtable + c.vtableSize; a += 8)
		if(*reinterpret_cast<uintptr_t*>(a) == c.original)
		{
			slot = reinterpret_cast<uintptr_t*>(a);
			++entries;
		}
	// The one call (e8 rel32) of Volume in it; on Windows the two of Build.
#ifdef _WIN32
	const int wantCalls = 2;
	void* const capture = reinterpret_cast<void*>(&CaptureBuild);
	g_build = reinterpret_cast<BuildFn>(c.volume);
#else
	const int wantCalls = 1;
	void* const capture = reinterpret_cast<void*>(&CaptureVolume);
	g_volume = reinterpret_cast<VolumeFn>(c.volume);
#endif
	std::vector<uintptr_t> calls;
	for(uintptr_t a = c.original; a + 5 <= c.original + c.originalSize; a++)
	{
		qint32 rel;
		memcpy(&rel, reinterpret_cast<void*>(a + 1), 4);
		if(*reinterpret_cast<unsigned char*>(a) == 0xe8 && a + 5 + rel == c.volume)
			calls.push_back(a);
	}
	if(entries != 1 || int(calls.size()) != wantCalls)
	{
		Log("off: the client's code is not as expected (%d table entries, %d calls)", entries, int(calls.size()));
		return;
	}
	void* jump = MakeJump(calls[0], capture);
	if(!jump)
	{
		Log("off: no room for the jump");
		return;
	}
	g_original = reinterpret_cast<HullVolumeVoxelsFn>(c.original);
	g_isInside = reinterpret_cast<IsInsideFn>(c.isInside);
	g_hullExtents = reinterpret_cast<HullExtentsFn>(c.extents);
	for(uintptr_t call : calls)
	{
		const qint32 rel = qint32(intptr_t(jump) - intptr_t(call + 5));
		if(!WriteMemory(reinterpret_cast<void*>(call + 1), &rel, 4, PROT_READ | PROT_EXEC))
		{
			Log("off: the client's code could not be changed");
			return;
		}
	}
	const uintptr_t mine = reinterpret_cast<uintptr_t>(&CountHull);
	if(!WriteMemory(slot, &mine, 8, PROT_READ))
	{
		Log("off: the client's table could not be changed");
		return;
	}
	g_enabled = true;
	Log("on: hull volume fix, %s", known ? known : ("untested build " + c.buildId).c_str());
}

__attribute__((constructor)) void Start()
{
	char exe[4096];
	const ssize_t n = readlink("/proc/self/exe", exe, sizeof exe - 1);
	exe[n > 0 ? n : 0] = 0;
	const char* name = strrchr(exe, '/');
	if(!name || strcmp(name + 1, "OpenShores") != 0)
		return;				// Another program of the launch (env, sh, the launcher).
	Install();
}

} // namespace

// For the test (test/clienttest.cpp).
EXPORT void openshores_hook_enable(int on) { g_enabled = on != 0 && g_original; }
EXPORT void openshores_hook_test_fail_at(int part) { g_testFailAt = part; g_testParts = 0; }
EXPORT int openshores_hook_enabled() { return g_enabled; }
EXPORT unsigned long long openshores_hook_fast_counts() { return g_fastCounts; }
EXPORT unsigned long long openshores_hook_fallbacks() { return g_fallbacks; }
EXPORT const void* openshores_hook_last_parts() { return const_cast<const void*>(g_lastParts); }

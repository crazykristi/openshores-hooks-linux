// The hook tested inside the client's own program, without opening the game:
//   the ship's values read from a ship object the client made, and a blueprint's
//   panels drawn with the client's own shader into a picture.
#include <sstream>
#include <QtWidgets>
#include "audesign.h"
#include "auscdesign.h"
#define private public
#define protected public
#include "daperson.h"
#include "dpconsolenav.h"
#include "dasc.h"
#include "damissile.h"
#include "daatomlist.h"
#include "aueffect.h"
#include "aushipsystem.h"
#include "dpconsolesensor.h"
#undef private
#undef protected
#include "austarmapdata.h"
#include "auglsl.h"
#include "ausound.h"
#include "displays.h"
#include "starmap.h"
#include "panel.h"
#include <QOffscreenSurface>
#include <QOpenGLFramebufferObject>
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

extern "C" {
#define SHOWN __attribute__((visibility("default")))
SHOWN int live_test_on();
SHOWN int live_test_view(void*, const void*, const double*, int, bool, int*);
SHOWN int live_test_media(void*, void*, const void*, const double*, const double*, double, bool);
SHOWN int live_test_hidden(const QString*, QString*);
SHOWN void live_test_read(const void*, live::State*);
SHOWN int live_test_draw(void*, void*, const void*, const live::State*, const double*);
SHOWN int live_test_map(void*, const void*, const void*, const double*, const void*, const void*, const double*, double);
SHOWN int live_test_sensors(void*, const void*, const void*, const void*, const double*, double);
SHOWN int live_test_fight(void*, const void*, const void*, const void*, const void*, const void*, const double*, double, bool, QStringList*);
SHOWN int live_test_damage(void*, void*, const void*, const void*, const void*, const void*, const double*, const double*, double, const double*, live::Damage*, double*);
SHOWN int live_test_reach(double, double, int);
SHOWN void live_test_scale(double);
SHOWN int live_test_scan(const void*, const void*);
SHOWN void live_test_gunners(bool (*)(const void*));
}
#pragma weak live_test_fight
#pragma weak live_test_reach
#pragma weak live_test_scale
#pragma weak live_test_damage
#pragma weak live_test_scan
#pragma weak live_test_gunners
#pragma weak live_test_on
#pragma weak live_test_view
#pragma weak live_test_hidden
#pragma weak live_test_media
#pragma weak live_test_read
#pragma weak live_test_draw
#pragma weak live_test_map
extern "C" SHOWN int live_test_galaxy(int);
#pragma weak live_test_galaxy
#pragma weak live_test_sensors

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
#endif

// The same numbers on every system: which stars are in sight depends on them.
static int Rand()
{
	static quint32 state = 2026;
	state = state * 1103515245u + 12345u;
	return int(state >> 1);
}
#undef RAND_MAX
#define RAND_MAX 0x7fffffff
#define rand Rand

static int Fail(const char* what)
{
	printf("BAD   %s\n", what);
	fflush(stdout);
	_exit(1);
}

static AuPoint Unit(const AuPoint& p) { return p * (1 / std::sqrt(p.Dot(p))); }

// The projection and view of someone at 'eye' looking at 'middle'.
static void Camera(const AuPoint& eye, const AuPoint& middle, const AuPoint& up, double pmv[16])
{
	const AuPoint back = Unit(eye - middle), x = Unit(up.Cross(back)), y = back.Cross(x);
	const double n = .1, f = 100, t = 1.6, w = t * 640 / 900;
	const double view[16] = { x.x, y.x, back.x, 0, x.y, y.y, back.y, 0, x.z, y.z, back.z, 0, -x.Dot(eye), -y.Dot(eye), -back.Dot(eye), 1 };
	const double lens[16] = { w, 0, 0, 0, 0, t, 0, 0, 0, 0, -(f + n) / (f - n), -1, 0, 0, -2 * f * n / (f - n), 0 };
	for(int c = 0; c < 4; c++)
		for(int r = 0; r < 4; r++)
		{
			pmv[c * 4 + r] = 0;
			for(int k = 0; k < 4; k++)
				pmv[c * 4 + r] += lens[k * 4 + r] * view[c * 4 + k];
		}
}

// The viewscreens: the outside behind them on the screen, only there, and the OpenGL state left as it was.
static int TestViews(AuOpenGLFunctions& gl, QOpenGLFramebufferObject& target, const QString& folder, const AuDesign* design, live::FaceListFns& fns)
{
	int bad = 0;
	for(const live::Display& d : live::Find(design->Parts(), fns))
	{
		if(d.kind != live::ViewKind())
			continue;
		const AuPoint middle = (d.ll + d.ur) * .5, up = Unit(d.ul - d.ll);
		for(int turn = 0; turn < 4; turn++)		// 0 full, 1 half size, 2 without the extra picture, 3 looking away from it.
		{
			const double away = qMax(d.width, d.height) * .9;
			const AuPoint eye = middle + d.normal * (turn == 3 ? 500. : away), at = turn == 3 ? eye + d.normal * 10 : middle;
			double pmv[16];
			Camera(eye, at, up, pmv);
			target.bind();
			gl.glViewport(0, 0, 900, 640);
			gl.glClearColor(.25f, .26f, .28f, 1);
			gl.glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
			while(gl.glGetError() != GL_NO_ERROR) {}
			int seen = -1, count = 0;
			for(int again = 0; again < 3; again++)
				count = live_test_view(&gl, &design->Parts(), pmv, turn == 2, turn == 1, &seen);
			GLint bound = 0, window[4];
			gl.glGetIntegerv(GL_FRAMEBUFFER_BINDING, &bound);
			gl.glGetIntegerv(GL_VIEWPORT, window);
			const GLenum error = gl.glGetError();
			const QImage image = target.toImage();
			image.save(QString("%1/view-%2-%3.png").arg(folder).arg(d.part).arg(turn));
			const QRgb plain = image.pixel(2, 2);
			const QRgb colours[4] = { qRgb(0, 255, 128), qRgb(255, 255, 128), qRgb(0, 0, 128), qRgb(255, 0, 128) };		// From the top left.
			int right = 0;
			for(int i = 0; i < 4; i++)
			{
				const QRgb p = image.pixel(450 + (i % 2 ? 20 : -20), 320 + (i / 2 ? 20 : -20));
				const QRgb want = turn < 2 ? colours[i] : plain;
				right += qAbs(qRed(p) - qRed(want)) + qAbs(qGreen(p) - qGreen(want)) + qAbs(qBlue(p) - qBlue(want)) < 6;
			}
			const bool ok = right == 4 && error == GL_NO_ERROR && bound == GLint(target.handle()) && window[2] == 900 && window[3] == 640 && count
					&& (turn == 3 || seen == 1);
			bad += !ok;
			static const char* const names[4] = { "shows what is behind it", "the same from a picture of half the size", "keeps its own picture without the extra one", "nothing when looking away" };
			printf("%s  viewscreen %u, %.1f x %.1f ft: %s (%d of 4 right, OpenGL error 0x%x, in sight %d)\n", ok ? "ok  " : "BAD ", d.part, d.width, d.height, names[turn], right, error, seen);
		}
	}
	return bad;
}

// The star map, from a map and a nav station that the client's own functions filled.
static int TestMap(AuOpenGLFunctions& gl, QOpenGLFramebufferObject& target, const QString& folder)
{
	int bad = 0;
	// The client's global object: only its map and the lock of it, where the hook looks for them.
	char* fake = static_cast<char*>(calloc(1, 1 << 16));
	*reinterpret_cast<uintptr_t*>(fake) = Symbol("_ZTV14AuClientGlobal") + 16;
	new(fake + 0x690) AuStarMapData;
	new(fake + 0x6d0) QReadWriteLock;
	void** global = reinterpret_cast<void**>(Symbol("gp_AuGlobal"));
	void* const before = *global;
	*global = fake;
	const auto addSector = reinterpret_cast<void (*)(void*, const AuId&, const AuStarMapSector&)>(Symbol("_ZN14AuClientGlobal16StarMapAddSectorERK4AuIdRK15AuStarMapSector"));
	static const char* const names[] = { "Aldane", "Brisk", "Corvane", "Delmar", "Estuary", "Farrow", "Gallant", "Hollin", "Iskra", "Juniper", "Kestrel", "Lumen" };
	quint32 next = 1000;
	srand(7);
	const auto random = [] { return rand() / double(RAND_MAX) * 10 - 5; };
	AuId selected, second, third;
	for(int x = -1; x <= 1; x++)
		for(int y = -1; y <= 1; y++)
			for(int z = -1; z <= 1; z++)
			{
				AuStarMapSector sector;
				sector.m_Loc = AuPoint(40 + x * 10, -20 + y * 10, z * 10);
				sector.m_Name = "Example Sector";
				for(int i = 0; i < 14; i++)
				{
					AuStarMapSystem system;
					system.m_Loc = AuPoint(random(), random(), random());
					if(!x && !y && !z && i % 3 == 0 && i && i < 10)		// The chosen ones: near each other, so in sight.
						system.m_Loc = i == 3 ? AuPoint(2.2, 1.4, 1.5) : i == 6 ? AuPoint(.5, .3, .4) : AuPoint(-1.6, 2, -.8);
					system.m_Name = i % 2 ? QString("Q%1B'WX%2'KZ'b").arg(next % 9).arg(i) : QString("%1 %2").arg(names[(next + i) % 12]).arg(next % 90 + 10);
					if(rand() % 5 < 2)
						system.m_InfoBits = AuStarMapSystem::Explored;
					if(system.IsExplored() && rand() % 2)
						system.m_Wormholes << AuStarMapWormhole(rand() % 3, 1, AuPoint(random() * .8, random() * .8, random() * .5));
					const AuId id(++next);
					if(!x && !y && !z)
						(i == 3 ? selected : i == 6 ? second : i == 9 ? third : *new AuId) = id;
					sector.m_Systems.insert(std::make_pair(id, system));
				}
				addSector(fake, AuId(100 + (x + 1) * 9 + (y + 1) * 3 + z + 1), sector);
			}
	const AuId home(100 + 13);
	// Farther sectors, as if asked for in the star map's window.
	for(int i = 0; i < 60; i++)
	{
		AuStarMapSector sector;
		const double a = i * .7, far = 20 + i * .9;
		sector.m_Loc = AuPoint(40 + 10 * std::floor(far * std::cos(a) / 10 + .5), -20 + 10 * std::floor(far * std::sin(a) / 10 + .5), 10 * (i % 3 + 2) * (i % 2 ? 1 : -1));
		for(int k = 0; k < 14; k++)
		{
			AuStarMapSystem system;
			system.m_Loc = AuPoint(random(), random(), random());
			system.m_Name = QString("%1 %2").arg(names[(next + k) % 12]).arg(next % 900 + 100);
			if(rand() % 6 == 0)
				system.m_InfoBits = AuStarMapSystem::Explored;
			sector.m_Systems.insert(std::make_pair(AuId(++next), system));
		}
		addSector(fake, AuId(500 + i), sector);
	}
	const bool empty = reinterpret_cast<bool (*)(const void*)>(Symbol("_ZNK14AuClientGlobal14StarMapIsEmptyEv"))(fake);
	bad += empty;
	printf("%s  the client's own function put 87 sectors where the hook reads\n", empty ? "BAD " : "ok  ");

	// The client's nav station, filled through the headers; the client's own writing of it must have the same values.
	alignas(16) static char station[sizeof(DpConsoleNav) + 4096];
	reinterpret_cast<void (*)(void*)>(Symbol("_ZN12DpConsoleNavC1Ev"))(station);
	DpStationNav* nav = reinterpret_cast<DpStationNav*>(station);
	nav->m_bWormholesVisible = true;
	nav->m_iNamesVisible = 1;
	nav->m_eSelection = DpStationNav::SEL_SectorAtom;
	nav->m_eWaypoints = DpStationNav::WP_WaypointsAndRoutes;
	nav->m_fRot = AuPoint(.5, 0, .75);
	nav->m_idSystem = second;
	nav->m_idSelected = selected;
	nav->m_Zoom = DpStationNav::Z_Sector1;
	static_cast<QVector<DeWaypoint>&>(nav->m_Waypoints) << DeWaypoint(second, second) << DeWaypoint(third, third) << DeWaypoint(selected, selected);
	QByteArray written, wanted;
	{
		QDataStream out(&written, QIODevice::WriteOnly), own(&wanted, QIODevice::WriteOnly);
		out.setVersion(QDataStream::Qt_4_1);
		own.setVersion(QDataStream::Qt_4_1);
		reinterpret_cast<void (*)(const void*, QDataStream&)>(Symbol("_ZNK12DpStationNav2TxER11QDataStream"))(station, out);
		own << quint8(nav->m_eSelection) << quint8(nav->m_eWaypoints) << 0.f << 0.f << 0.f << .5f << 0.f << .75f;
		own << quint32(selected.GetID()) << quint32(second.GetID()) << quint8(nav->m_lSelectedWaypoint) << quint8(DpStationNav::Z_Sector1);
	}
	const bool same = written.contains(wanted);
	bad += !same;
	printf("%s  the nav station's values lie where the hook reads them\n", same ? "ok  " : "BAD ");
	if(!same)
		printf("      %s\n      %s\n", written.toHex().constData(), wanted.toHex().constData());

	char* person = static_cast<char*>(calloc(1, sizeof(DaPerson)));
	DaPerson* who = reinterpret_cast<DaPerson*>(person);
	new(&who->m_ConsoleLock) QReadWriteLock;
	who->m_Console = nav;

	live::Display d;
	d.kind = "navmap";
	d.ll = AuPoint(-2, -2, 0);				// As its reader sees them: up is fore, +y.
	d.lr = AuPoint(2, -2, 0);
	d.ur = AuPoint(2, 2, 0);
	d.ul = AuPoint(-2, 2, 0);
	d.normal = AuPoint(0, 0, 1);
	d.width = d.height = 4;
	const double ship[3] = { .6, -.4, .8 };
	struct { const char* name; bool seated; int style; bool holo; AuPoint eye; double seconds; bool bound; int stars; bool light; double lift; double size; AuPoint look; } const views[] = {
		{ "map-centred-on-ship", false, -1, false, AuPoint(-1, -4, 3.7), 12.3, true, 5 }, { "map-at-the-station", true, -1, false, AuPoint(-1, -4, 3.7), 12.3, false, 5 },
		{ "map-from-above", true, -1, false, AuPoint(0, -.05, 7.1), 12.3, false, 5 }, { "map-lcars", true, 4, false, AuPoint(2.3, -3.3, 3.6), 12.3, false, 5 },
		{ "map-zooming-out", false, -1, false, AuPoint(-1, -4, 3.7), 23, true, 300 }, { "map-whole", false, -1, false, AuPoint(-1, -4, 3.7), 28, true, 900 },
		{ "map-light-room", false, 4, true, AuPoint(-1, -5, 4.5), 12.3, true, 5, true }, { "map-floating", false, 4, true, AuPoint(-1.5, -7.5, 5), 12.3, true, 5, true, 5 },
		{ "hall-outside", false, 4, true, AuPoint(-3, -16.5, 5.5), 12.3, true, 5, false, 0, 30, AuPoint(0, 0, 12) },
		{ "hall-inside", false, 4, true, AuPoint(-3, -7, 5.5), 12.3, true, 5, false, 0, 30, AuPoint(0, 3, 13) },
		{ "hall-middle", false, 4, true, AuPoint(.5, .5, 5.5), 12.3, true, 5, false, 0, 30, AuPoint(4, 14, 11) },
		{ "hall-whole", false, 4, true, AuPoint(-3, -7, 5.5), 28, true, 900, false, 0, 30, AuPoint(0, 3, 13) },
		{ "map-high", false, 4, true, AuPoint(-2, -14, 5.5), 12.3, true, 5, true, 16, 4, AuPoint(0, 0, 13) } };
	for(const auto& v : views)
	{
		double pmv[16];
		const double half = v.size > 0 ? v.size / 2 : 2;
		d.ll = AuPoint(-half, -half, 0);
		d.lr = AuPoint(half, -half, 0);
		d.ur = AuPoint(half, half, 0);
		d.ul = AuPoint(-half, half, 0);
		d.width = d.height = half * 2;
		Camera(v.eye, v.size > 0 ? v.look : AuPoint(0, 0, v.lift ? 3.6 : v.eye.z > 7 ? 2.05 : 1.75), AuPoint(0, v.eye.z > 7 ? 1 : 0, v.eye.z > 7 ? 0 : 1), pmv);
		target.bind();
		gl.glViewport(0, 0, 900, 640);
		if(v.light)
			gl.glClearColor(.39f, .88f, .79f, 1);		// The wall in the first screenshot.
		else
			gl.glClearColor(.07f, .075f, .1f, 1);
		d.lift = v.lift;
		gl.glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
		while(gl.glGetError() != GL_NO_ERROR) {}
		d.style = v.style;
		d.holo = v.holo;
		const auto draw = [&] { return live_test_map(&gl, &d, &home, ship, v.seated ? who : 0, v.bound ? &selected : 0, pmv, v.seconds); };
		const int first = draw();
		const QImage seen = target.toImage();
		seen.save(folder + "/" + v.name + ".png");
		gl.glFinish();
		QElapsedTimer timer;
		timer.start();
		for(int i = 0; i < 20; i++)
			draw();
		gl.glFinish();
		const double ms = timer.nsecsElapsed() / 2e7;
		const GLenum error = gl.glGetError();
		const bool ok = !error && (first & 1) && (first >> 8 & 0xfff) >= v.stars && (first & 2) && (first >> 20) == (v.seated ? 4 : 2);
		bad += !ok;
		printf("%s  %s: %d stars, selection %d, route of %d, OpenGL error 0x%x, %.2f ms a frame\n", ok ? "ok  " : "BAD ", v.name, first >> 8 & 0xfff,
				!!(first & 2), first >> 20, error, ms);
	}
	// The galaxy: its points follow the game's picture, and a map that reaches far shows all of it, around its core.
	{
		// The game makes its pictures known at its start.
		if(void (*known)(void*) = reinterpret_cast<void (*)(void*)>(dlsym(RTLD_DEFAULT, "_ZN9AuAtomResC1Ev")))
			known(calloc(1, 4096));
		QImage picture(":data/ShoresOfHazeron.png");
		if(picture.isNull())
		{
			printf("BAD  no picture of the galaxy\n");
			return 1;
		}
		const double all = reinterpret_cast<double (*)(int)>(Symbol("_ZN8DaGalaxy6RadiusEN5AuDef6GALAXYE"))(ShoresOfHazeron);
		const double core = reinterpret_cast<double (*)(int)>(Symbol("_ZN8DaGalaxy10CoreRadiusEN5AuDef6GALAXYE"))(ShoresOfHazeron);
		QElapsedTimer took;
		took.start();
		const QVector<live::Dust> dust = live::Galaxy(picture, all, core);
		const double ms = took.nsecsElapsed() / 1e6;
		double right = 0, turned = 0, highest = 0, mean = 0;
		for(const live::Dust& p : dust)
		{
			const auto bright = [&](double x, double y) { return QColor(picture.pixel(qBound(0, int(picture.width() * (.5 + x / all / 2)), picture.width() - 1),
					qBound(0, int(picture.height() * (.5 - y / all / 2)), picture.height() - 1))).valueF(); };
			right += bright(p.at.x(), p.at.y()) / dust.size();
			turned += (bright(p.at.x(), -p.at.y()) + bright(-p.at.x(), p.at.y())) / 2 / dust.size();
			highest = qMax(highest, std::fabs(double(p.at.z())));
		}
		for(int y = 0; y < picture.height(); y += 5)
			for(int x = 0; x < picture.width(); x += 5)
				mean += QColor(picture.pixel(x, y)).valueF() / ((picture.height() + 4) / 5) / ((picture.width() + 4) / 5);
		for(int i = 0; i < 200 && !live_test_galaxy(ShoresOfHazeron); i++)
			usleep(20000);
		const bool ok = dust.size() > 2500 && right > mean * 1.3 && right > turned * 1.05 && highest <= core && highest > core * .2 && live_test_galaxy(ShoresOfHazeron) == dust.size()
				&& !live_test_galaxy(GALAXY_Count) && !live_test_galaxy(-1) && live::Galaxy(QImage(), all, core).isEmpty();
		bad += !ok;
		printf("%s  the galaxy: %d points, brightness of the picture there %.2f, mirrored %.2f, everywhere %.2f; radius %.0f, core %.0f, highest %.0f pc; made in %.0f ms\n",
				ok ? "ok  " : "BAD ", dust.size(), right, turned, mean, all, core, highest, ms);
		// Every galaxy has one.
		int galaxies = 0;
		for(int g = 0; g < GALAXY_Count; g++)
			for(int i = 0; i < 100; i++)
			{
				if(live_test_galaxy(g) > 2500)
				{
					galaxies++;
					break;
				}
				usleep(20000);
			}
		// The view goes out from the ship, wherever that is, and ends around the core.
		live::Map m;
		m.whole = m.galaxy = m.hasShip = true;
		m.ship = QVector3D(.6f, -.5f, .01f);
		live::Star beside;
		beside.at = m.ship + QVector3D(.001f, 0, 0);
		m.stars << beside;
		m.dust << live::Dust{ QVector3D(), Qt::white, .1f, 1 };
		const live::Map start = live::Closer(m, 170, m.ship), end = live::Closer(m, 1, QVector3D());
		const bool goes = start.ship.length() < .001f && start.stars.size() == 1 && std::fabs(start.stars[0].at.x() - .17f) < .01f && start.dust.isEmpty() && end.ship == m.ship
				&& end.dust.size() == 1;
		bad += galaxies != GALAXY_Count || !goes;
		printf("%s  %d of %d galaxies have a picture; the view goes out from the ship\n", galaxies == GALAXY_Count && goes ? "ok  " : "BAD ", galaxies, int(GALAXY_Count));
		for(int i = 0; i < 400; i++)
		{
			AuStarMapSector sector;
			const double a = i * 2.4, far = all * std::sqrt((i + 1) / 420.);
			sector.m_Loc = AuPoint(10 * std::floor(far * std::cos(a) / 10), 10 * std::floor(far * std::sin(a) / 10), 0);
			for(int k = 0; k < 4; k++)
			{
				AuStarMapSystem system;
				system.m_Loc = AuPoint(random(), random(), random());
				sector.m_Systems.insert(std::make_pair(AuId(++next), system));
			}
			addSector(fake, AuId(2000 + i), sector);
		}
		struct { const char* name; double seconds; AuPoint eye; double size; bool light; AuPoint look; int style; } const far[] = {
			{ "galaxy", 28, AuPoint(-1, -4, 3.7), 4, false, AuPoint(0, 0, 1.75), -1 }, { "galaxy-above", 28, AuPoint(0, -1.5, 7), 4, false, AuPoint(0, 0, 2), -1 },
			{ "galaxy-light", 28, AuPoint(-1, -5, 4.5), 4, true, AuPoint(0, 0, 1.75), 4 }, { "galaxy-hall", 28, AuPoint(-3, -16.5, 5.5), 30, false, AuPoint(0, 0, 12), 4 },
			{ "galaxy-half-way", 23.4, AuPoint(-1, -4, 3.7), 4, false, AuPoint(0, 0, 1.75), -1 }, { "galaxy-near", 12.3, AuPoint(-1, -4, 3.7), 4, false, AuPoint(0, 0, 1.75), -1 } };
		for(const auto& v : far)
		{
			double pmv[16];
			const double half = v.size / 2;
			d.ll = AuPoint(-half, -half, 0);
			d.lr = AuPoint(half, -half, 0);
			d.ur = AuPoint(half, half, 0);
			d.ul = AuPoint(-half, half, 0);
			d.width = d.height = v.size;
			d.lift = 0;
			d.style = v.style;
			d.holo = v.style >= 0;
			Camera(v.eye, v.look, AuPoint(0, 0, 1), pmv);
			target.bind();
			gl.glViewport(0, 0, 900, 640);
			v.light ? gl.glClearColor(.39f, .88f, .79f, 1) : gl.glClearColor(.07f, .075f, .1f, 1);
			gl.glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
			const int shown = live_test_map(&gl, &d, &home, ship, 0, &selected, pmv, v.seconds);
			target.toImage().save(folder + "/" + v.name + ".png");
			gl.glFinish();
			QElapsedTimer timer;
			timer.start();
			for(int i = 0; i < 20; i++)
				live_test_map(&gl, &d, &home, ship, 0, &selected, pmv, v.seconds);
			gl.glFinish();
			const double each = timer.nsecsElapsed() / 2e7;
			const GLenum error = gl.glGetError();
			const bool good = !error && (shown & 1) && (shown & 2) && (shown >> 8 & 0xfff) > 4;
			bad += !good;
			printf("%s  %s: %d stars, OpenGL error 0x%x, %.2f ms a frame\n", good ? "ok  " : "BAD ", v.name, shown >> 8 & 0xfff, error, each);
		}
	}
	{
		// Two pads of one kind in a frame: each has to show.
		double pmv[16];
		Camera(AuPoint(0, -9, 6), AuPoint(0, 0, 1.75), AuPoint(0, 0, 1), pmv);
		target.bind();
		gl.glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
		d.lift = 0;
		d.width = d.height = 4;
		int lit[2] = {};
		for(int i = 0; i < 2; i++)
		{
			const double x = i ? 3 : -3;
			d.ll = AuPoint(x - 2, -2, 0);
			d.lr = AuPoint(x + 2, -2, 0);
			d.ur = AuPoint(x + 2, 2, 0);
			d.ul = AuPoint(x - 2, 2, 0);
			live_test_map(&gl, &d, &home, ship, 0, &selected, pmv, 12.3);
		}
		const QImage seen = target.toImage();
		for(int y = 0; y < seen.height(); y += 2)
			for(int x = 0; x < seen.width(); x += 2)
				lit[x >= seen.width() / 2] += seen.pixel(x, y) != seen.pixel(2, 2);
		seen.save(folder + "/two-pads.png");
		const bool ok = lit[0] > 1500 && lit[1] > 1500 && gl.glGetError() == GL_NO_ERROR;
		bad += !ok;
		printf("%s  two pads of one kind in a frame: %d and %d points lit\n", ok ? "ok  " : "BAD ", lit[0], lit[1]);
		d.ll = AuPoint(-2, -2, 0);
		d.lr = AuPoint(2, -2, 0);
		d.ur = AuPoint(2, 2, 0);
		d.ul = AuPoint(-2, 2, 0);
	}
	*global = before;

	// The client's sensor station and contacts, made by its own functions.
	alignas(16) static char sensorStation[sizeof(DpConsoleSensor) + 4096];
	reinterpret_cast<void (*)(void*)>(Symbol("_ZN15DpConsoleSensorC1Ev"))(sensorStation);
	DpStationSensor* sensors = reinterpret_cast<DpStationSensor*>(sensorStation);
	const double reach = 400000;
	sensors->m_fRot = AuPoint(.25, 0, 0);
	sensors->m_fScale = float(reach);
	sensors->m_SensorRange = float(reach * .8);
	sensors->m_idLockedBlip = AuId(7002);
	QByteArray sent, expected;
	{
		QDataStream out(&sent, QIODevice::WriteOnly), own(&expected, QIODevice::WriteOnly);
		out.setVersion(QDataStream::Qt_4_1);
		own.setVersion(QDataStream::Qt_4_1);
		reinterpret_cast<void (*)(const void*, QDataStream&)>(Symbol("_ZNK15DpStationSensor2TxER11QDataStream"))(sensorStation, out);
		own << .25f << 0.f << 0.f << float(reach) << float(reach * .8) << quint32(7002);
	}
	const bool lies = sent.contains(expected);
	bad += !lies;
	printf("%s  the sensor station's values lie where the hook reads them\n", lies ? "ok  " : "BAD ");
	const auto create = reinterpret_cast<AuSensorBlip* (*)(int)>(Symbol("_ZN12AuSensorBlip6CreateENS_4TYPEE"));
	const struct { int type; double x, y, z; } blips[] = { { AuSensorBlip::Planet, .55, .35, 0 }, { AuSensorBlip::Moon, .42, .5, .05 }, { AuSensorBlip::Starship, -.3, .4, .25 },
			{ AuSensorBlip::StarshipShielded, -.45, .2, -.15 }, { AuSensorBlip::Spaceship, .15, -.5, .3 }, { AuSensorBlip::Station, .5, .2, .12 },
			{ AuSensorBlip::Missile, -.2, .15, .1 }, { AuSensorBlip::Starship, 0, 0, 0 }, { AuSensorBlip::Starship, 3, 0, 0 }, { AuSensorBlip::SpacecraftHiding, .1, .1, 0 } };
	quint32 blipId = 7000;
	for(const auto& b : blips)
	{
		AuSensorBlip* blip = create(b.type);
		blip->m_AtomId = AuId(blipId++);
		blip->m_SysLoc = AuPoint(b.x, b.y, b.z) * reach;
		blip->SetPoliticalStance(blipId % 3 == 0 ? POL_Enemy : blipId % 3 == 1 ? POL_Empire : POL_Friend);
		static_cast<std::list<AuSensorBlip*>&>(sensors->m_SensorBlips).push_back(blip);
		if(blipId == 7004)
			sensors->m_SelBlip = blip;
	}
	const AuId own(7007);
	double pmv[16];
	Camera(AuPoint(-1, -4, 3.7), AuPoint(0, 0, 1.75), AuPoint(0, 0, 1), pmv);
	target.bind();
	gl.glClearColor(.07f, .075f, .1f, 1);
	gl.glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
	d.kind = "sensmap";
	d.lift = 0;
	d.style = -1;
	d.holo = false;
	const int shown = live_test_sensors(&gl, &d, sensorStation, &own, pmv, 12.3);
	const GLenum error = gl.glGetError();
	target.toImage().save(folder + "/sensors.png");
	// Not the own ship, not the one out of range, not the hiding one.
	const bool right = !error && shown == (7 | 0x1000);
	bad += !right;
	printf("%s  sensors: %d of 10 contacts shown (7 expected), selection %d, OpenGL error 0x%x\n", right ? "ok  " : "BAD ", shown & 0xfff, shown >> 12, error);
	return bad;
}

// A ship among others, shot at and shooting: ships, missiles, a gunner and effects made by the client.
static int TestFight(AuOpenGLFunctions& gl, QOpenGLFramebufferObject& target, const QString& folder)
{
	int bad = 0;
	const auto check = [&](bool ok, const char* what, int got) { bad += !ok; printf("%s  %s (0x%x)\n", ok ? "ok  " : "BAD ", what, got); };
	const auto make = [](const char* constructor, quint32 id, const AuPoint& at) {
		DaAtom* a = static_cast<DaAtom*>(calloc(1, 64 << 10));
		reinterpret_cast<void (*)(void*)>(Symbol(constructor))(a);
		a->m_Id = AuId(id);
		a->m_EnvTransform = AuMatrix4x4();
		a->m_EnvTransform.Translate(at);
		a->m_EnvTransformValid = true;
		return a; };
	const double far = 32000 / .3048;
	const AuPoint here(5e6, -3e6, 2e5);
	const auto place = [&](DaAtom* a, const AuPoint& p) { a->m_EnvTransform = AuMatrix4x4(); a->m_EnvTransform.Translate(here + p); };
	DaAtom* ship = make("_ZN4DaScC1Ev", 100, here);
	DaAtom* plain = make("_ZN4DaScC1Ev", 101, here + AuPoint(-.4, .5, .2) * far);
	DaAtom* cloaker = make("_ZN4DaScC1Ev", 102, here + AuPoint(.4, .5, .2) * far);
	{
		static char system[sizeof(AuShipSystem)];
		reinterpret_cast<void (*)(void*, SYSTEM, quint16, COMMODITYID, quint8, unsigned int, int)>(Symbol("_ZN12AuShipSystemC1E6SYSTEMt11COMMODITYIDhji"))
				(system, SYS_Shield, 0, CID_CloakingShieldModule, 100, 10, 0);
		reinterpret_cast<QList<void*>&>(static_cast<DaSc*>(cloaker)->m_ssaShipSystems).append(system);		// As QList keeps large things.
	}
	DaAtom* comes = make("_ZN9DaMissileC1Ev", 200, here);
	DaAtom* passes = make("_ZN9DaMissileC1Ev", 201, here);
	DaAtom* ours = make("_ZN9DaMissileC1Ev", 202, here);
	static_cast<DaMissile*>(ours)->m_OwnerId = AuId(100);
	DaAtom* gunner = make("_ZN8DaPersonC1Ev", 300, here + AuPoint(0, 30, 10));
	live_test_gunners([](const void*) { return true; });
	DaAtomList aboard, around;
	aboard.append(gunner);
	for(DaAtom* a : { ship, plain, cloaker, comes, passes, ours })
		around.append(a);

	// The game's own scan, called as the hook does.
	const AuId own(100);
	const int found = live_test_scan(plain, &own), self = live_test_scan(ship, &own);
	check(found == 1 && self == 0, "the game's own scan gives another ship, not the own one", found << 4 | self);

	const auto create = reinterpret_cast<AuSensorBlip* (*)(int)>(Symbol("_ZN12AuSensorBlip6CreateENS_4TYPEE"));
	std::list<AuSensorBlip*> blips;
	const struct { int type; quint32 id; AuPoint at; } seen[] = { { AuSensorBlip::Starship, 101, AuPoint(-.4, .5, .2) }, { AuSensorBlip::Starship, 102, AuPoint(.4, .5, .2) },
			{ AuSensorBlip::Starship, 103, AuPoint(.2, .2, .2) }, { AuSensorBlip::Starship, 100, AuPoint() }, { AuSensorBlip::Missile, 200, AuPoint(.5, 0, .2) },
			{ AuSensorBlip::Planet, 400, AuPoint(300, 200, 20) }, { AuSensorBlip::SpacecraftHiding, 101, AuPoint(.1, .1, 0) } };
	for(const auto& b : seen)
	{
		AuSensorBlip* blip = create(b.type);
		blip->m_AtomId = AuId(b.id);
		blip->m_SysLoc = here + b.at * far;
		blip->SetPoliticalStance(b.id == 101 ? POL_Enemy : POL_Neutral);
		blips.push_back(blip);
	}
	live::Display d;
	d.kind = "sensmap";
	d.ll = AuPoint(-2, -2, 0); d.lr = AuPoint(2, -2, 0); d.ur = AuPoint(2, 2, 0); d.ul = AuPoint(-2, 2, 0);
	d.normal = AuPoint(0, 0, 1);
	d.width = d.height = 4;
	double pmv[16];
	Camera(AuPoint(-1, -4, 3.7), AuPoint(0, 0, 1.75), AuPoint(0, 0, 1), pmv);
	target.bind();
	gl.glViewport(0, 0, 900, 640);
	QStringList lines;
	const auto step = [&](double now, bool draw, const char* name = 0) {
		place(comes, AuPoint(.7 - .08 * now, .1 - .08 * now / 7, .25 - .08 * now * .25 / .7) * far);
		place(passes, AuPoint(-.6 + .1 * now, -.5, .3) * far);
		place(ours, AuPoint(0, .1 + .1 * now, 0) * far);
		gl.glClearColor(.07f, .075f, .1f, 1);
		if(draw)
			gl.glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
		while(gl.glGetError() != GL_NO_ERROR) {}
		lines.clear();
		const int got = live_test_fight(&gl, &d, ship, &aboard, &around, &blips, pmv, now, draw, &lines);
		if(draw && gl.glGetError() != GL_NO_ERROR)
			++bad;
		if(name)
			target.toImage().save(folder + "/" + name + ".png");
		return got; };
	// Its weapons: bay 1 on, 2 without power, 3 a harvester; two turrets, one on.
	const auto fit = [&](SYSTEM system, quint16 which, COMMODITYID module, bool power) {
		char* one = new char[sizeof(AuShipSystem)];
		reinterpret_cast<void (*)(void*, SYSTEM, quint16, COMMODITYID, quint8, unsigned int, int)>(Symbol("_ZN12AuShipSystemC1E6SYSTEMt11COMMODITYIDhji"))
				(one, system, which, module, 100, 10, 0);
		*reinterpret_cast<quint32*>(one + 16) = power ? 10 : 0;		// m_PowerConsumption
		reinterpret_cast<QList<void*>&>(static_cast<DaSc*>(ship)->m_ssaShipSystems).append(one); };
	QHash<quint16, AuScReportSysVol>& bays = const_cast<AuScReportSysVolHash&>(static_cast<DaSc*>(ship)->m_Design.WeaponBays());
	for(quint16 i = 0; i < 3; i++)
		bays.insert(i, AuScReportSysVol(i == 2 ? CID_SiphonBayModule : CID_EnergyWeaponBayModule, 100, 500));
	fit(SYS_Weapon, 0, CID_EnergyWeaponBayModule, true);
	fit(SYS_Weapon, 1, CID_EnergyWeaponBayModule, false);
	fit(SYS_Weapon, 2, CID_SiphonBayModule, true);
	int got = 0;
	for(double t = 0; t < 1.05; t += .1)
		got = step(t, false);
	got = step(1.1, true, "short-range");
	check((got & 0xff) == 2, "shown: the plain ship and the planet; not the one with a cloak, the unknown, the own, the hiding", got & 0xff);
	check((got >> 8 & 15) == 3 && (got >> 12 & 15) == 1, "three missiles, only the one on its way here is incoming", got >> 8 & 0xff);
	check(!(got >> 24), "no alarm without a shot", got >> 24);
	printf("      %s\n", qPrintable(lines.join("; ")));
	check(lines.size() == 2 && lines[0].startsWith("WEAPON BAY 1 ") && lines[1].startsWith("WEAPON BAY 2 "), "a line for both weapon bays, none for the harvester",
			lines.size());

	const auto effect = [&](DaAtom* on, const AuPoint& from, const AuPoint& to, VISUAL_EFFECT what, int sound, bool shield) {
		alignas(16) static char memory[sizeof(AuEffect)];
		reinterpret_cast<void (*)(void*, const AuPoint&, const AuPoint&, const AuPoint&, int, float, float, VISUAL_EFFECT)>
				(Symbol("_ZN8AuEffectC1ERK7AuPointS2_S2_iff13VISUAL_EFFECT"))(memory, from, AuPoint(), AuPoint(), sound, 1, 1, what);
		AuEffect& e = *reinterpret_cast<AuEffect*>(memory);
		e.m_TargetLoc = to;
		e.m_ShieldHit = shield;
		if(!on->m_Effects)
			on->m_Effects = reinterpret_cast<AuEffectArray*>(new QList<void*>);
		char* copy = new char[sizeof(AuEffect)];
		memcpy(copy, memory, sizeof(AuEffect));
		const qint64 start = QDateTime::currentMSecsSinceEpoch();
		memcpy(copy + 0x70, &start, sizeof start);
		reinterpret_cast<QList<void*>*>(on->m_Effects)->append(copy); };
	effect(ship, AuPoint(0, 60, 0), AuPoint(0, 9000, 0), VISUAL_FireEnergyBeam, SOUND_Harvest, false);
	got = step(1.2, false);
	check(!(got >> 24), "a harvester's beam is no weapon", got >> 24);
	effect(ship, AuPoint(0, 60, 0), AuPoint(-.4, .5, .2) * far, VISUAL_FireEnergyBeam, 0, false);
	got = step(1.3, false);
	check(got >> 24 == 1 && (got >> 16 & 15) == 1, "the ship fires: WEAPONS ACTIVE, one shot", got >> 16);
	effect(gunner, AuPoint(0, 2, 3), AuPoint(9000, 0, 3000), VISUAL_FireMachineGun, 0, false);
	got = step(1.4, false);
	check(got >> 24 == 3 && (got >> 16 & 15) == 2, "a gunner fires: PDC'S ACTIVE too", got >> 16);
	// As in the arena: a beam of another ship that ends here, and a hit that doesn't tell where it came from.
	effect(plain, AuPoint(0, 0, 0), AuPoint(.4, -.5, -.2) * far, VISUAL_FireEnergyBeam, 30, false);
	effect(ship, AuPoint(20, 0, 0), AuPoint(), VISUAL_HitElectric, 129, false);
	got = step(1.5, false);
	check(got >> 24 == 7 && (got >> 20 & 15) == 1, "hit: INCOMING FIRE, from one side", got >> 20);
	got = step(1.8, true, "fight");
	check(got >> 24 == 7 && (got >> 20 & 15) == 1 && (got >> 16 & 15) == 3, "none of them counted twice", got >> 16);
	effect(plain, AuPoint(0, 0, 0), AuPoint(0, 0, 90000), VISUAL_FireEnergyBeam, 30, false);
	// Bay 1 fires, as the client keeps it: a new time for its last shot.
	static_cast<DaVessel*>(ship)->m_BayFired[0];
	step(1.9, false);
	check(lines.value(0) == "WEAPON BAY 1 ACTIVE" && lines.value(1) == "WEAPON BAY 2 OFF", qPrintable("the bay that fires is ACTIVE: " + lines.join("; ")), lines.size());
	got = step(8, false);
	check(!(got >> 16), "over after some seconds", got >> 16);
	check(lines.value(0) == "WEAPON BAY 1 STANDING BY", qPrintable("and then: " + lines.join("; ")), lines.size());
	effect(ship, AuPoint(-300, 500, 300), AuPoint(), VISUAL_HitElectric, 129, false);
	got = step(9, false);
	check(got >> 24 == 4 && (got >> 20 & 15) == 1, "a hit without a shot seen: INCOMING FIRE from where it struck", got >> 20);
	live_test_gunners([](const void*) { return false; });
	effect(gunner, AuPoint(0, 2, 3), AuPoint(), VISUAL_FirePistol, 0, false);
	effect(ship, AuPoint(3, 5, 3), AuPoint(), VISUAL_HitPierce, 0, false);
	got = step(16, false);
	check(!(got >> 24) && !(got >> 20 & 15), "a pistol fired aboard is no incoming fire", got >> 20);
	const int r[] = { live_test_reach(0, 0, 32000), live_test_reach(5500, 0, 32000), live_test_reach(90000, 0, 32000), live_test_reach(90000, 5500, 32000),
			live_test_reach(12000, 0, 4000), live_test_reach(90000, 624, 2000), live_test_reach(90000, 1500, 2000), live_test_reach(90000, 1200, 1000), live_test_reach(90000, 1400, 500) };
	printf("      reach: %d %d %d %d %d, close by %d %d %d %d m\n", r[0], r[1], r[2], r[3], r[4], r[5], r[6], r[7], r[8]);
	check(r[0] == 32000 && r[1] <= 4000 && r[2] == 32000 && r[3] == r[1] && r[4] == 8000 && r[5] == 500 && r[6] == 1000 && r[7] == 1000 && r[8] == 1000, "the plot reaches as far as it has to", r[1]);
	// Close by, as in the arena on 2026-12-29: the other one 624 ft away, a turret's shot at it.
	live_test_scale(500 / .3048);
	live_test_gunners([](const void*) { return true; });
	const AuPoint near(207, 555, 200);
	place(plain, near);
	blips.front()->m_SysLoc = here + near;
	effect(gunner, AuPoint(0, 5, 0), near - AuPoint(0, 30, 10), VISUAL_FireEnergyBeam, 30, false);
	got = step(24, true, "close-range");
	check(got >> 24 == 2 && (got >> 16 & 15) == 1, "close by: PDC'S ACTIVE and its shot, at 500 m", got >> 16);
	live_test_scale(0);
	QElapsedTimer timer;
	timer.start();
	for(int i = 0; i < 50; i++)
		step(26 + i * .001, true);
	gl.glFinish();
	printf("ok    %.2f ms a frame with everything looked at anew\n", timer.nsecsElapsed() / 5e7);
	return bad;
}

// A ship of this design, broken with the client's own functions: whole, damaged, and nearly lost.
static int TestDamage(AuOpenGLFunctions& gl, QOpenGLFramebufferObject& target, const QString& folder, const AuDesign* design, void* shader)
{
	int bad = 0;
	const auto check = [&](bool ok, const QString& what) { bad += !ok; printf("%s  %s\n", ok ? "ok  " : "BAD ", qPrintable(what)); };
	DaSc* ship = static_cast<DaSc*>(calloc(1, 64 << 10));
	reinterpret_cast<void (*)(void*)>(Symbol("_ZN4DaScC1Ev"))(ship);
	const AuScDesign* plan = static_cast<const AuScDesign*>(design);
	reinterpret_cast<void (*)(const void*, void*)>(Symbol("_ZNK10AuScDesign12ReportDesignER10AuScReport"))(plan, &ship->m_Design);
	QStringList rooms;
	for(const AuScPart* p : static_cast<const QHash<quint16, AuScPart*>&>(design->Parts()))
		if(p->Type() == AuScPart::Part_RoomVoid && !p->GroupName().isEmpty() && !rooms.contains(p->GroupName()))
			rooms << p->GroupName();
	rooms.sort();
	for(const QString& r : rooms)
		static_cast<QHash<QString, quint8>&>(ship->m_AirPressures).insert(r, 100);

	// Its weapon bays with their modules, as the game sends them.
	for(const quint16 b : ship->m_Design.WeaponBays().keys())
	{
		char* one = new char[sizeof(AuShipSystem)];
		reinterpret_cast<void (*)(void*, SYSTEM, quint16, COMMODITYID, quint8, unsigned int, int)>(Symbol("_ZN12AuShipSystemC1E6SYSTEMt11COMMODITYIDhji"))
				(one, SYS_Weapon, b, CID_EnergyWeaponBayModule, 100, 10, 0);
		reinterpret_cast<QList<void*>&>(ship->m_ssaShipSystems).append(one);
	}
	live::Display wall, pad;
	wall.kind = "damage";
	wall.ll = AuPoint(-2, 0, 0); wall.lr = AuPoint(2, 0, 0); wall.ur = AuPoint(2, 0, 8 / 3.); wall.ul = AuPoint(-2, 0, 8 / 3.);
	wall.normal = AuPoint(0, -1, 0);
	pad.kind = "damagemap";
	pad.ll = AuPoint(-2, -2, 0); pad.lr = AuPoint(2, -2, 0); pad.ur = AuPoint(2, 2, 0); pad.ul = AuPoint(-2, 2, 0);
	pad.normal = AuPoint(0, 0, 1);
	pad.width = pad.height = 4;
	double pmv[16], wallPmv[16];
	Camera(AuPoint(-2.6, -3.6, 3.6), AuPoint(0, 0, 1.9), AuPoint(0, 0, 1), pmv);
	Camera(AuPoint(0, -3.4, 4 / 3.), AuPoint(0, 0, 4 / 3.), AuPoint(0, 0, 1), wallPmv);
	live::Damage d;
	double longest = 0;
	const auto draw = [&](const char* name, const double* struck) {
		int lines = 0;
		for(int i = 0; i < 2; i++)
		{
			target.bind();
			gl.glViewport(0, 0, 900, 640);
			gl.glClearColor(.07f, .075f, .1f, 1);
			gl.glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
			while(gl.glGetError() != GL_NO_ERROR) {}
			double away[16];
			Camera(AuPoint(0, 5, 0), AuPoint(0, 10, 0), AuPoint(0, 0, 1), away);
			lines = live_test_damage(&gl, shader, i ? &wall : 0, &pad, ship, &design->Parts(), i ? away : pmv, wallPmv, 12.3, struck, &d, &longest);
			target.toImage().save(folder + "/" + (i ? "damage-wall-" : "damage-") + name + ".png");
			if(gl.glGetError() != GL_NO_ERROR)
				check(false, QString("OpenGL error in %1").arg(name));
		}
		return lines; };
	draw("none", 0);
	check(d.hull == 100 && d.hurt.isEmpty() && d.airless.isEmpty() && d.needs.isEmpty(), QString("undamaged: hull %1 %, %2 systems, %3 rooms with air").arg(d.hull).arg(d.systems).arg(rooms.size()));
	check(d.shape && d.shape->edges.size() > 11, QString("its plans: %1 lines, %2 systems with a place, %3 rooms; copied in steps of at most %4 ms")
			.arg(d.shape->edges.size()).arg(d.shape->places.size()).arg(d.shape->rooms.size()).arg(longest * 1000, 0, 'f', 1));

	const auto hits = reinterpret_cast<quint32 (*)(const void*, const AuSysId&)>(Symbol("_ZNK10AuScReport10SystemHitsERK7AuSysId"));
	const auto hurt = reinterpret_cast<void (*)(void*, const AuSysId&, unsigned)>(Symbol("_ZN8AuDamage13AddHitsDamageERK7AuSysIdj"));
	const auto part = reinterpret_cast<void (*)(void*, const AuSysId&, COMMODITYID, unsigned)>(Symbol("_ZN8AuDamage13AddPartDamageERK7AuSysId11COMMODITYIDj"));
	QList<AuSysId> systems;
	for(const SYSTEM s : { SYS_PowerPlant, SYS_LifeSupport, SYS_Sensor, SYS_ManeuverDrive })
		systems << AuSysId(s);
	QList<quint16> bays = ship->m_Design.WeaponBays().keys(), turrets = ship->m_Design.Turrets().keys(), ids = design->Parts().keys();
	std::sort(bays.begin(), bays.end());
	std::sort(turrets.begin(), turrets.end());
	std::sort(ids.begin(), ids.end());
	for(quint16 b : bays)
		systems << AuSysId(SYS_Weapon, b);
	for(quint16 t : turrets)
		systems << AuSysId(SYS_Turret, t);
	const auto systemOf = reinterpret_cast<AuSysId (*)(const void*, unsigned short)>(Symbol("_ZNK9AuScParts13SightedSystemEt"));
	for(quint16 id : ids)
	{
		const AuSysId s = systemOf(&design->Parts(), id);
		if((s.System() == SYS_FTLDrive || s.System() == SYS_CommandAndControl) && s.Which() && !systems.contains(s))
			systems << s;
	}
	// Only the outside is hit, every module works (arena, 2026-12-29: it said that nothing was damaged).
	int outside = 0;
	for(const SYSTEM o : { SYS_Hull, SYS_Fuel, SYS_Hold })
		if(hits(&ship->m_Design, AuSysId(o)))
		{
			hurt(&ship->m_Damage, AuSysId(o), 1);
			++outside;
		}
	draw("outside", 0);
	check(outside && d.hurt.size() == outside && d.hurt.first().percent == 1, QString("only the outside hit: %1 in the list").arg(d.hurt.size()));
	int expected = 0, i = 0, structural = 0;
	for(const AuSysId& s : systems)
	{
		const quint32 all = hits(&ship->m_Design, s);
		if(!all || i++ % 3 == 2)
			continue;
		hurt(&ship->m_Damage, s, qMax(1u, all * (i % 2 ? 7 : 3) / 10));
		++expected;
	}
	const AuSysId outer[] = { AuSysId(SYS_Hull), AuSysId(SYS_Fuel), AuSysId(SYS_Hold) };
	quint32 hull = 0;
	for(const AuSysId& s : outer)
		hull += hits(&ship->m_Design, s);
	const quint32 structure = reinterpret_cast<quint32 (*)(const void*)>(Symbol("_ZNK4DaSc20DesignHitsStructuralEv"))(ship);
	check(hull && hull <= structure, QString("plating %1, tanks %2, hold %3: %4 of the structure's %5 hits; hull %6 m3, frame %7 m3").arg(hits(&ship->m_Design, outer[0]))
			.arg(hits(&ship->m_Design, outer[1])).arg(hits(&ship->m_Design, outer[2])).arg(hull).arg(structure).arg(ship->m_Design.HullVolume()).arg(ship->m_Design.SkeletonVolume()));
	for(const AuSysId& s : outer)
		if(const quint32 n = hits(&ship->m_Design, s) * 3 / 10)
		{
			hurt(&ship->m_Damage, s, n);
			++structural;
		}
	part(&ship->m_Damage, AuSysId(SYS_PowerPlant), CID_EnergyWeaponBayModule, 3);
	if(!rooms.isEmpty())
		static_cast<QHash<QString, quint8>&>(ship->m_AirPressures)[rooms.first()] = 10;
	const QVector3D where = d.shape->high * .5f + d.shape->low * .5f + QVector3D(0, (d.shape->high.y() - d.shape->low.y()) * .3f, 0);
	const double struck[3] = { where.x(), where.y(), where.z() };
	draw("some", struck);
	QStringList told;
	int placed = 0;
	for(const live::Hurt& h : d.hurt)
	{
		told << QString("%1 -%2%3").arg(h.name).arg(h.percent).arg(h.placed ? "" : " (no place)");
		placed += h.placed;
	}
	check(placed == d.hurt.size() - structural, "each of them has a place in the ship");
	check(d.hurt.size() == expected + structural, QString("%1 systems hurt, %2 with a place: %3").arg(d.hurt.size()).arg(placed).arg(told.join(", ")));
	check(d.hull >= 65 && d.hull <= 71, QString("hull %1 %; needs %2; no air in %3").arg(d.hull).arg(d.needs, d.airless.join(", ")));
	check(d.airless.size() == (rooms.isEmpty() ? 0 : 1), "the room that lost its air");
	check(!d.fire, "no fire");
	for(const char* name : { "HULL PLATING", "FUEL CELL", "HOLD" })
		for(const live::Hurt& h : d.hurt)
			if(h.name == name)
				check(qAbs(h.percent - 30) <= 1, QString("%1 is in the list, -%2 %").arg(h.name).arg(h.percent));
	{
		live::State state;
		live_test_read(ship, &state);
		// The game's own figure is 0 here: this ship is not in its list of designs.
		int worst = 0;
		for(const live::Hurt& h : d.hurt)
			if(h.name == "HULL PLATING" || h.name == "FUEL CELL" || h.name == "HOLD")
				worst = qMax(worst, h.percent);
		check(state.worstDamage == worst, QString("worst damage %1 %, of the outside").arg(state.worstDamage));
	}
	// The plating shot away and more: the rest of the hull is still there.
	const int before = d.hull;
	const quint32 plating = hits(&ship->m_Design, outer[0]);
	hurt(&ship->m_Damage, outer[0], plating * 7 / 10 + 1 + qMin(plating, (structure - hull) / 4));
	const quint32 rest = hull - plating, restLeft = rest - (hits(&ship->m_Design, outer[1]) * 3 / 10 + hits(&ship->m_Design, outer[2]) * 3 / 10);
	const int due = restLeft ? qBound(1, int(100. * restLeft / hull), 99) : 0;
	void* fire = calloc(1, 4096);
	reinterpret_cast<void (*)(void*)>(Symbol("_ZN9AuConFireC1Ev"))(fire);
	ship->m_Conditions.append(static_cast<AuCondition*>(fire));
	draw("overkill", struck);
	check(d.hull <= before && qAbs(d.hull - due) <= 1 && d.structure > d.hull, QString("more shot from the plating than there was: hull %1 % (%2 % is due, frame %3 %)").arg(d.hull).arg(due).arg(d.structure));
	check(d.fire, "the ship is on fire");
	for(const AuSysId& s : systems)
		hurt(&ship->m_Damage, s, hits(&ship->m_Design, s));
	for(const AuSysId& s : outer)
		if(const quint32 n = hits(&ship->m_Design, s))
			hurt(&ship->m_Damage, s, n);
	draw("lost", struck);
	bool all = true;
	for(const live::Hurt& h : d.hurt)
		all = all && h.percent == 100;
	check(all && !d.hull, QString("all of them destroyed, hull %1 %").arg(d.hull));
	QElapsedTimer timer;
	timer.start();
	for(int k = 0; k < 30; k++)
		live_test_damage(&gl, shader, 0, &pad, ship, &design->Parts(), pmv, wallPmv, 13 + k * .01, 0, &d, &longest);
	gl.glFinish();
	const double hologram = timer.nsecsElapsed() / 3e7;
	timer.restart();
	for(int k = 0; k < 10; k++)
		live_test_damage(&gl, shader, &wall, &pad, ship, &design->Parts(), pmv, wallPmv, 13 + k * .01, 0, &d, &longest);
	gl.glFinish();
	printf("ok    the hologram and reading it anew %.2f ms, a new picture on the wall %.2f ms more\n", hologram, timer.nsecsElapsed() / 1e7 - hologram);
	return bad;
}

// Hides the names that are coordinates, or shows them, as the launcher does.
static void Hide(bool on)
{
	const QString folder = QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + "/openshores-hook-launcher";
	QDir().mkpath(folder);
	{
		QSettings settings(folder + "/settings.ini", QSettings::IniFormat);
		settings.setValue("options/live-displays/system-names", on ? "hide-unnamed" : "shown");
	}
	QString none, shown;
	for(int i = 0; i < 50 && live_test_hidden(&none, &shown) != on; i++)
		usleep(100000);
}

static int TestHiding()
{
	int bad = 0;
	const auto check = [&bad](bool ok, const QString& what) {
		bad += !ok;
		printf("%s  %s\n", ok ? "ok  " : "BAD ", qPrintable(what)); };
	const auto hidden = [](const QString& s) { QString shown; live_test_hidden(&s, &shown); return shown; };
	// The client makes the names itself.
	const auto code = reinterpret_cast<QString (*)(const AuPoint&)>(Symbol("_ZN13DaSolarSystem11CatalogNameERK7AuPoint"));
	int left = 0, worlds = 0;
	QString one;
	for(int i = 0; i < 20000; i++)
	{
		const double most = i % 3 ? 600 : i % 2 ? 6 : 20000;
		const auto random = [most] { return (double(rand()) / RAND_MAX * 2 - 1) * most; };
		const double x = random(), y = random(), z = random();
		one = code(i ? AuPoint(x, y, z) : AuPoint(0, 0, 0));
		left += one.count('\'') != 3 || !hidden(one).isEmpty();
		worlds += hidden(one + " Alpha IIb") != "UNNAMED Alpha IIb";
	}
	check(!left && !worlds, QString("20000 of the client's own names for unnamed systems: %1 left, %2 with their worlds").arg(left).arg(worlds));
	bool same = true;
	for(const char* n : { "Miller's Harbor", "O'Brien's Rest II", "SOL", "D'ni'a'b", "Port (closed)", "Bay 2 (3, 4)" })
		same = same && hidden(n) == n;
	check(same, "names that somebody gave stay");
	check(hidden("Example Sector (12.5, -3, 0)") == "Example Sector (-, -, -)", "the coordinates of a sector: " + hidden("Example Sector (12.5, -3, 0)"));
	Dl_info in, on;
#ifdef _WIN32
	void* at = *ClientImport("_ZN8QPainter8drawTextERK7QPointFRK7QString");
	void* rect = *ClientImport("_ZN8QPainter8drawTextERK5QRectiRK7QStringPS0_");
#else
	void* at = dlsym(RTLD_DEFAULT, "_ZN8QPainter8drawTextERK7QPointFRK7QString");
	void* rect = dlsym(RTLD_DEFAULT, "_ZN8QPainter8drawTextERK5QRectiRK7QStringPS0_");
#endif
	check(at && rect && dladdr(at, &in) && dladdr(rect, &on) && strstr(in.dli_fname, "live-displays") && strstr(on.dli_fname, "live-displays"), "what the client paints as text goes through the hook");
	const auto ink = [at, rect](const QString& text, bool box) {		// As the client calls them.
		QImage image(300, 60, QImage::Format_ARGB32);
		image.fill(Qt::black);
		QPainter p(&image);
		p.setPen(Qt::white);
		if(box)
			reinterpret_cast<void (*)(QPainter*, const QRect&, int, const QString&, QRect*)>(rect)(&p, QRect(0, 0, 300, 60), Qt::AlignCenter, text, 0);
		else
			reinterpret_cast<void (*)(QPainter*, const QPointF&, const QString&)>(at)(&p, QPointF(20, 40), text);
		p.end();
		int n = 0;
		for(int y = 0; y < 60; y++)
			for(int x = 0; x < 300; x++)
				n += qGray(image.pixel(x, y)) > 100;
		return n; };
	Hide(true);
	check(!ink(one, true) && !ink(one, false) && ink("Miller's Harbor", true) && ink("Miller's Harbor", false), "painted while hidden: only the given names");
	Hide(false);
	check(ink(one, true) && ink(one, false), "and all of them when shown");
	return bad;
}

// Pictures and videos on a building's screens; on a ship's displays where there are none. The list: MEDIA, a folder made by the launcher.
static int TestMedia(AuOpenGLFunctions& gl, QOpenGLFramebufferObject& target, const QString& folder, const AuDesign* design, void* shader)
{
	int bad = 0;
	const auto check = [&bad](bool ok, const QString& what) {
		bad += !ok;
		printf("%s  %s\n", ok ? "ok  " : "BAD ", qPrintable(what)); };
	check(live_test_media(0, 0, 0, 0, 0, 0, false), "buildings: their place in the client's table is as expected");
	const QString media = QString::fromLocal8Bit(qgetenv("MEDIA")), to = QStandardPaths::writableLocation(QStandardPaths::GenericCacheLocation) + "/openshores-hook-launcher";
	if(media.isEmpty())
		return bad;
	QDir().mkpath(to);
	QFile::link(media, to + "/media");
	live::FaceListFns fns;
	fns.construct = reinterpret_cast<void (*)(void*)>(Symbol("_ZN12AuScFaceListC1Ev"));
	fns.clear = reinterpret_cast<void (*)(void*)>(Symbol("_ZN12AuScFaceList5ClearEv"));
	QList<live::Display> screens;
	bool building = false;
	const QList<live::Display> found = live::Find(design->Parts(), fns);
	for(const live::Display& d : found)
		building = building || d.kind == live::MediaKind();
	for(const live::Display& d : found)
		if(building ? d.kind == live::MediaKind() : !live::Holograms().contains(d.kind))
		{
			if(!d.problem.isEmpty())
				check(false, d.name + ": " + d.problem);
			else
				screens << d;
		}
	target.bind();
	gl.glViewport(0, 0, target.width(), target.height());
	const double eye[16] = { 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1 };
	for(const live::Display& d : screens)
	{
		const AuPoint middle = (d.ll + d.ur) * .5, up = d.ul - d.ll;
		double pmv[16], view[16];
		Camera(middle + d.normal * (d.width + d.height) * .9, middle, up, pmv);
		// The hook wants to know where the eye is: the model holds it, the projection the rest.
		for(int i = 0; i < 16; i++)
			view[i] = eye[i];
		view[12] = -middle.x; view[13] = -middle.y; view[14] = -middle.z - (d.width + d.height);
		double lens[16];
		for(int c = 0; c < 4; c++)
			for(int r = 0; r < 4; r++)
				lens[c * 4 + r] = c < 3 ? pmv[c * 4 + r] : pmv[r] * -view[12] + pmv[4 + r] * -view[13] + pmv[8 + r] * -view[14] + pmv[12 + r];
		QSet<QByteArray> pictures;
		int drawn = 0;
		static double now = 1000;
		for(int k = 0; k < 90; k++)
		{
			now += .02;
			gl.glClearColor(.2f, .25f, .3f, 1);
			gl.glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
			drawn = live_test_media(&gl, shader, &design->Parts(), lens, view, now, !building);
			usleep(8000);
			if(k % 15 == 14)
			{
				const QImage image = target.toImage();
				pictures.insert(QCryptographicHash::hash(QByteArray::fromRawData(reinterpret_cast<const char*>(image.constBits()), int(image.sizeInBytes())), QCryptographicHash::Md5));
				if(k > 80 && qEnvironmentVariableIsSet("CORNERS"))		// From cornermedia.py.
				{
					const int x = image.width() / 2, y = image.height() / 2, by = 12;
					const auto near = [&](int dx, int dy, int r, int g, int b) {
						const QColor c(image.pixel(x + dx * by, y + dy * by));
						return qAbs(c.red() - r) < 40 && qAbs(c.green() - g) < 40 && qAbs(c.blue() - b) < 40; };
					check(near(-1, -1, 255, 0, 0) && near(1, -1, 0, 255, 0) && near(-1, 1, 0, 0, 255) && near(1, 1, 255, 255, 0), d.name + ": the right way up, and not mirrored");
				}
				if(k > 80)
					image.save(folder + QString("/media-%1.png").arg(d.part));
			}
		}
		const GLenum error = gl.glGetError();
		check(drawn > 0 && !error, QString("%1: %2 x %3 ft, %4 screens drawn, %5 different pictures in 1.8 s, OpenGL error %6").arg(d.name).arg(d.width, 0, 'f', 1).arg(d.height, 0, 'f', 1)
				.arg(drawn).arg(pictures.size()).arg(error));
	}
	check(!screens.isEmpty(), QString("%1 screens").arg(screens.size()));
	target.release();
	return bad;
}

static int TestMain(int argc, char** argv, char**)
{
#ifdef _WIN32
	setvbuf(stdout, 0, _IONBF, 0);
#else
	setvbuf(stdout, 0, _IOLBF, 0);
#endif
	static int one = 1;
#ifndef _WIN32
	QApplication app(one, argv);
#else
	(void)one;
#endif
	if(argc < 3)
		Fail("usage: hooktest.sh ship.SoH FOLDER");
	if(!live_test_on || !live_test_on())
		Fail("the hook is off; see hook.log");
	printf("ok    the hook is on: its place in the client's table is as expected\n");
	void* data = calloc(1, 32 << 20);
	void* global = calloc(1, 32 << 20);
	reinterpret_cast<void (*)(void*)>(Symbol("_ZN6DgDataC1Ev"))(data);
	reinterpret_cast<void (*)(void*, const QString&, const QString&, int, void*, void*, int)>(
			Symbol("_ZN8AuGlobalC1ERK7QStringS2_NS_4MODEEP6DgDataP7AuEtherN9QSettings6FormatE"))
			(global, "HookTest", "HookTest", 9 /* WebCGI */, data, 0, int(QSettings::IniFormat));
	*reinterpret_cast<void**>(Symbol("gp_AuGlobal")) = global;

	// A new ship of the client's, without a design.
	void* ship = calloc(1, 0x1cb8);
	reinterpret_cast<void (*)(void*)>(Symbol("_ZN4DaScC1Ev"))(ship);
	live::State s;
	live_test_read(ship, &s);
	printf("ok    values read from an empty ship: name '%s', power %d, capacitor %g of %g, fuel %d, shields %g, throttle %d, flight %d\n",
			qPrintable(s.name), s.powerPlant, s.capacitor, s.capacitorMax, s.fuel, s.shieldUnits, s.throttle, s.flight);

	AuDesign* design = reinterpret_cast<AuDesign* (*)(const QString&, quint8)>(Symbol("_ZN8AuDesign12LoadFromFileERK7QStringh"))
			(QString::fromUtf8(argv[1]), 0x24 /* SOH_FILE_TYPE */);
	if(!design)
		Fail("the client cannot load the blueprint");
	QSurfaceFormat format;
	format.setVersion(3, 2);
	format.setProfile(QSurfaceFormat::CoreProfile);
	QOpenGLContext context;
	context.setFormat(format);
	QOffscreenSurface surface;
	surface.setFormat(format);
	surface.create();
	if(!context.create() || !context.makeCurrent(&surface))
		Fail("no OpenGL 3.2 here");
	AuOpenGLFunctions gl;
	if(!gl.initializeOpenGLFunctions())
		Fail("no OpenGL functions");
	printf("ok    OpenGL: %s\n", gl.glGetString(GL_RENDERER));
	// The client's shader, made as the client makes it.
	alignas(16) static char memory[sizeof(AuGLSLTexture)];
	reinterpret_cast<void (*)(void*)>(Symbol("_ZN13AuGLSLProgramC1Ev"))(memory);
	*reinterpret_cast<uintptr_t*>(memory) = Symbol("_ZTV13AuGLSLTexture") + 16;
	AuGLSLTexture& shader = *reinterpret_cast<AuGLSLTexture*>(memory);
	reinterpret_cast<void (*)(bool)>(Symbol("_Z16AuGLSLHoldSourceb"))(true);		// The shaders' sources.
	shader.Build(gl, AuGLSLProgramOpt(8));
	const GLuint program = *reinterpret_cast<const GLuint*>(memory + sizeof(void*));		// Its first member.
	GLint linked = 0;
	gl.glGetProgramiv(program, GL_LINK_STATUS, &linked);
	if(!linked)
	{
		char why[2000] = "";
		gl.glGetProgramInfoLog(program, sizeof why, 0, why);
		printf("program %u: %s\n", program, why);
		Fail("the client's shader does not link here");
	}
	printf("ok    the client's texture shader is built\n");

	s.name = "Test Ship";
	s.design = "live-display-test";
	s.powerPlant = s.lifeSupport = true;
	s.capacitor = 82;
	s.capacitorMax = 100;
	s.fuel = 64;
	s.flight = true;
	s.heading = 47;
	QOpenGLFramebufferObject target(900, 640, QOpenGLFramebufferObject::Depth);
	live::FaceListFns fns;
	fns.construct = reinterpret_cast<void (*)(void*)>(Symbol("_ZN12AuScFaceListC1Ev"));
	fns.clear = reinterpret_cast<void (*)(void*)>(Symbol("_ZN12AuScFaceList5ClearEv"));
	int bad = 0;
	if(qEnvironmentVariableIsSet("MEDIA"))
	{
		bad += TestMedia(gl, target, QString::fromUtf8(argv[2]), design, memory);
		printf("%d bad\n", bad);
		fflush(stdout);
		_exit(bad != 0);
	}
	bad += TestViews(gl, target, QString::fromUtf8(argv[2]), design, fns);
	bad += TestMedia(gl, target, QString::fromUtf8(argv[2]), design, memory);
	bad += TestHiding();
	bad += TestMap(gl, target, QString::fromUtf8(argv[2]));
	Hide(true);
	QDir().mkpath(QString::fromUtf8(argv[2]) + "/hidden");
	bad += TestMap(gl, target, QString::fromUtf8(argv[2]) + "/hidden");
	Hide(false);
	bad += TestFight(gl, target, QString::fromUtf8(argv[2]));
	bad += TestDamage(gl, target, QString::fromUtf8(argv[2]), design, memory);
	for(const live::Display& d : live::Find(design->Parts(), fns))
	{
		if(live::Holograms().contains(d.kind))
		{
			printf("ok    %s: a plane of %.1f x %.1f ft from (%.2f, %.2f) to (%.2f, %.2f) at %.2f, lift %.1f, style %d%s%s%s\n", qPrintable(d.kind), d.width, d.height,
					d.ll.x, d.ll.y, d.ur.x, d.ur.y, d.ll.z, d.lift, d.style, d.holo ? "h" : "", d.problem.isEmpty() ? "" : ", left alone: ", qPrintable(d.problem));
			continue;
		}
		for(int behind = 0; behind < 2 && d.kind != live::ViewKind(); behind++)
		{
			// Seen from 5 ft in front of it, a little from the side; and from behind.
			const AuPoint middle = (d.ll + d.ur) * .5, right = Unit(d.lr - d.ll), up = Unit(d.ul - d.ll);
			const AuPoint eye = middle + d.normal * (behind ? -5. : 5.) + right * .8 + up * .4;
			double pmv[16];
			Camera(eye, middle, up, pmv);
			target.bind();
			gl.glViewport(0, 0, 900, 640);
			gl.glClearColor(.25f, .26f, .28f, 1);
			gl.glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
			while(gl.glGetError() != GL_NO_ERROR) {}
			QElapsedTimer timer;
			timer.start();
			const int count = live_test_draw(&gl, memory, &design->Parts(), &s, pmv);
			gl.glFinish();
			const double ms = timer.nsecsElapsed() / 1e6;
			const GLenum error = gl.glGetError();
			const QImage seen = target.toImage();
			const QString file = QString("%1/drawn-%2%3.png").arg(argv[2], d.kind, behind ? "-behind" : "");
			seen.save(file);
			// How much of the middle, where this display is, was drawn on: all of it, or from behind nothing.
			int drawn = 0;
			for(int y = 290; y < 350; y++)
				for(int x = 400; x < 500; x++)
					drawn += seen.pixel(x, y) != seen.pixel(450, 5);
			// Seen from behind, another one further off may face the reader: that one may show.
			bool other = false;
			if(behind)
				for(const live::Display& o : live::Find(design->Parts(), fns))
				{
					const AuPoint to = (o.ll + o.ur) * .5 - eye;
					other = other || (o.part != d.part && o.problem.isEmpty() && !live::Holograms().contains(o.kind) && to.Dot(d.normal) > 5 && o.normal.Dot(to) < 0 &&
							to.Dot(d.normal) > .8 * to.Length());
				}
			const bool ok = !error && count && (behind ? !drawn || (other && drawn < 6000) : drawn == 6000);
			bad += !ok;
			printf("%s  %s%s: %d panels drawn, OpenGL error 0x%x, %.1f ms with all five painted anew\n", ok ? "ok  " : "BAD ", qPrintable(d.kind), behind ? " from behind" : "",
					count, error, ms);
		}
	}
	printf("%d bad\n", bad);
	fflush(stdout);
	_exit(bad ? 1 : 0);
}

#ifdef _WIN32
#include "testmain.h"
#else
extern "C" __attribute__((visibility("default"))) int __libc_start_main(int (*)(int, char**, char**), int argc, char** argv,
		void (*init)(void), void (*fini)(void), void (*rtld)(void), void* stack)
{
	typedef int (*Start)(int (*)(int, char**, char**), int, char**, void (*)(void), void (*)(void), void (*)(void), void*);
	return reinterpret_cast<Start>(dlsym(RTLD_NEXT, "__libc_start_main"))(TestMain, argc, argv, init, fini, rtld, stack);
}
#endif

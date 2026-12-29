// OpenShores live displays: the ship's real state on the marked display planes of
// the ship the player is aboard (README.md).
//
// Loaded with LD_PRELOAD. Takes over one entry of DaSc's virtual table, RenderLast:
// the game draws the ship as always, then the hook draws its panels over the
// displays' static pictures. It only reads; it changes nothing in the game's world
// and sends nothing.
//
// Compiled with the headers of the client's own source, so it works on that one
// build only: any other is refused.

#include <sstream>
#include <QtWidgets>
#define private public		// For m_InsideVisible, m_IsAboard, m_DesignLock and the nav station; the layout stays the same.
#define protected public
#include "dabd.h"
#include "aubddesign.h"
#include "dasc.h"
#include "dacreature.h"
#include "dpstationnav.h"
#include "dpstationsensor.h"
#include "damissile.h"
#include "daatomlist.h"
#include "aueffect.h"
#undef private
#undef protected
#include "austarmapdata.h"
#include "auwormhole.h"
#include "dasector.h"
#include "dasolarsystem.h"
#include "daarena.h"
#include "auatomrenderinfo.h"
#include "auscdesign.h"
#include "daperson.h"
#include "augleffects.h"
#include "ausound.h"
#include "announcer.h"
#include "music.h"
#include "privacy.h"
#include "media.h"
#include "displays.h"
#include "blueprint.h"
#include "panel.h"
#include "starmap.h"

#include <cstdarg>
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

#define EXPORT extern "C" __attribute__((visibility("default")))

namespace {

#ifdef _WIN32
const char* const kBuildId = "6b2b0b16-038cbfda-030a7000";		// OpenShores 2.0.9.1 (Windows)
#define CLIENT "OpenShores 2.0.9.1 (Windows)"
#else
const char* const kBuildId = "f8266591c6b08ebd974ebab40949342381c9b7f2";		// OpenShores 2.0.9.1 (Linux)
#define CLIENT "OpenShores 2.0.9.1 (Linux)"
#endif
const size_t kShipSize = 0x1cb8;			// What the client itself allocates for a DaSc.
const double kRepaintSeconds = .4;
const double kSearchSeconds = 10;			// A design being edited can change under the same id.
const double kInFrontFeet = .01;
const double kAboveFeet = .25;				// From a hologram's plane to its lowest point.
const int kMostStars = 400, kMostLanes = 160;		// Six times as many of the whole map.
const double kNear = 7.5;					// Parsecs around the ship, away from the nav station.
// The map around the ship, then for a while all that the client has loaded.
const double kNearSeconds = 22, kWholeSeconds = 10, kZoomSeconds = 2;
// AuClientGlobal, from the client's own StarMapIsEmpty: its map and the lock of it.
const double kNearbyFeet = 32000 / .3048;		// As far as the game shows a ship to everyone: DaVessel::SightRange2.
const double kWatchSeconds = .1;				// Shots are short.
const size_t kStarMap = 0x690, kStarMapLock = 0x6d0;

void Write(const char* file, const char* format, va_list a)
{
	const char* state = getenv("XDG_STATE_HOME");
	const char* home = getenv("HOME");
	std::string dir = state && *state ? state : std::string(home ? home : "/tmp") + "/.local/state";
	mkdir(dir.c_str(), 0700);
	dir += "/openshores-live-displays";
	mkdir(dir.c_str(), 0700);
	FILE* f = fopen((dir + "/" + file).c_str(), "a");
	if(!f)
		return;
	char when[32];
	time_t now = time(0);
	struct tm t;
	localtime_r(&now, &t);
	strftime(when, sizeof when, "%Y-%m-%d %H:%M:%S", &t);
	fprintf(f, "%s [%d] ", when, int(getpid()));
	vfprintf(f, format, a);
	fputc('\n', f);
	fclose(f);
}

void Log(const char* format, ...)
{
	va_list a;
	va_start(a, format);
	Write("hook.log", format, a);
	va_end(a);
}

// What the sensors' hologram saw and made of it, to compare with the game. Never more than so many lines.
void Note(const char* format, ...)
{
	static int left = 6000;
	if(left <= 0)
		return;
	va_list a;
	va_start(a, format);
	Write("fight.log", --left ? format : "enough: no more notes in this session", a);
	va_end(a);
}

double Now()
{
	timespec t;
	clock_gettime(CLOCK_MONOTONIC, &t);
	return t.tv_sec + t.tv_nsec / 1e9;
}

// ------------------------------------------------------- the client's functions

typedef void (*RenderLastFn)(DaSc*, const AuMatrix4x4&, AuAtomRenderInfo&, AuModelMatrixHash&, const DaPerson*, DaAtomList&,
		DaAtomList&, DaAtomList&, DaAtomList&, DaAtomList&, DaAtomList&);
typedef void (*RenderLastBdFn)(DaBd*, const AuMatrix4x4&, AuAtomRenderInfo&, AuModelMatrixHash&, const DaPerson*, DaAtomList&,
		DaAtomList&, DaAtomList&, DaAtomList&, DaAtomList&, DaAtomList&);
RenderLastFn g_renderLast;
const AuScDesign* (*g_lockDesign)(const DaSc*);
void (*g_unlockDesign)(const DaSc*);
ALERT_CONDITION (*g_alert)(const DaVessel*);
unsigned int (*g_worstDamage)(const DaVessel*);
quint8 (*g_fuelPercent)(const DaVessel*);
double (*g_shieldUnitsWorking)(const DaVessel*);
bool (*g_powerPlantWorking)(const DaVessel*);
int (*g_flight)(const DaAtom*, const AuPoint&, int, double&, double&, double&, double&, double&, double&, double&, double&, double&, double&);
DaAtom* (*g_parent)(const DaAtom*);
void (*g_cloakObject)(const AuGLSLProgram*, const AuMatrix4x4&);
unsigned int (*g_powerConsumption)(const AuShipSystemArray*, SYSTEM);
COMMODITYID (*g_systemModule)(const AuShipSystemArray*, SYSTEM);
void (*g_deselect)(AuGLSLProgram*);
const AuMatrix4x4& (*g_identity)();
live::FaceListFns g_faces;
void** g_global;							// gp_AuGlobal
uintptr_t g_clientGlobalTable;				// Of AuClientGlobal, the only kind that has the map.
const void *g_stationType, *g_navType, *g_sensorType;
QString (*g_distance)(double);				// AuSensorBlip::FormatBigNumber
void (*g_subatoms)(const DaAtom*, DaAtomList&);		// ListNormalSubatoms
float (*g_sensorRange)(const DaSc*);
bool (*g_hasCloak)(const DaVessel*);
COMMODITYID (*g_moduleOf)(const DaVessel*, SYSTEM, quint16);
unsigned int (*g_powerOf)(const DaVessel*, SYSTEM, quint16);
bool (*g_operational)(const DaVessel*, const AuSysId&);
bool (*g_turretPose)(const DaCreature*);
quint32 (*g_damageOf)(const AuDamage*, const AuSysId&);
bool (*g_burning)(const DaUnit*);
quint32 (*g_damageStructural)(const AuDamage*);
void (*g_partsNeeded)(const AuDamage*, AuRepairParts&);
quint32 (*g_hitsOf)(const AuScReport*, const AuSysId&);
void (*g_systemsOf)(const AuScReport*, QSet<AuSysId>&, bool);
QString (*g_systemName)(const AuScReport*, const AuSysId&);
quint32 (*g_hitsStructural)(const DaSc*);
AuSysId (*g_systemOfPart)(const AuScParts*, unsigned short);
AuPoint (*g_emitterOf)(const AuScParts*, quint16);
QString (*g_commodityName)(const AuGlobal*, COMMODITYID);
uintptr_t g_blipListTable, g_missileTable;
const void *g_atomType, *g_vesselType, *g_creatureType;
void* (*g_dynamicCast)(const void*, const void*, const void*, ptrdiff_t);
bool g_on = false;

// ------------------------------------------------------------- the ship's state
// The getters take the game's own locks: not to be called with the design locked.

live::Drive DriveOf(const DaSc* ship, quint16 which)
{
	if(!which)
		return live::NoDrive;
	if(ship->IsFTLDriveHot(which))
		return live::DriveHot;
	switch(ship->FTLDriveState(which))
	{
	case FTL_DRIVE_On: return live::DriveReady;
	case FTL_DRIVE_Warming: return live::DriveWarming;
	default: return live::DriveOff;
	}
}

// The part of a system that is gone, rounded as in the game's damage report.
int GonePercent(quint32 gone, quint32 all)
{
	return !gone ? 0 : gone >= all ? 100 : qBound(1, int(roundf(float(gone) / float(all) * 100)), 99);
}

const AuSysId* Outer()			// What is shot away first; the damage report has them as systems too.
{
	static const AuSysId outer[] = { AuSysId(SYS_Hull), AuSysId(SYS_Fuel), AuSysId(SYS_Hold) };
	return outer;
}

live::State Read(const DaSc* ship)
{
	live::State s;
	s.name = ship->Name();
	s.design = ship->DesignName();
	if(const DaAtom* parent = g_parent(ship))
	{
		s.place = parent->Name();
		if(live::Hiding())
		{
			s.place = live::Hidden(s.place);
			if(s.place.isEmpty())
				s.place = "UNNAMED SYSTEM";
		}
	}
	const ALERT_CONDITION alert = g_alert(ship);
	s.alert = alert == ConditionRed ? live::Red : alert == ConditionYellow ? live::Yellow : live::Green;
	s.worstDamage = int(qMin(g_worstDamage(ship), 100u));
	// The game's figure leaves these out, though its damage report has them.
	ship->m_DesignLock.lockForRead();
	quint32 hits[3];
	for(int i = 0; i < 3; i++)
		hits[i] = g_hitsOf(&ship->m_Design, Outer()[i]);
	ship->m_DesignLock.unlock();
	ship->m_DamageLock.lockForRead();
	for(int i = 0; i < 3; i++)
		if(hits[i])
			s.worstDamage = qMax(s.worstDamage, GonePercent(g_damageOf(&ship->m_Damage, Outer()[i]), hits[i]));
	ship->m_DamageLock.unlock();
	// As the helm reads its instruments.
	double speed = 0, forward, lateral, vertical, altitude, pitch = 0, roll, heading = 0, longitude, latitude;
	s.flight = g_flight(ship, ship->DesignCenterOffset(), 0, speed, forward, lateral, vertical, altitude, pitch, roll, heading,
			longitude, latitude) > 0;
	s.speed = speed / FeetPerMeter();
	s.lights = speed / SpeedOfLight();
	s.heading = heading * 180 / M_PI;
	s.pitch = -pitch * 180 / M_PI;		// The game's is positive nose down.
	s.throttle = ship->Throttle();
	s.powerPlant = g_powerPlantWorking(ship);
	s.lifeSupport = ship->LifeSupportWorking();
	s.gravityDrive = ship->GravityDriveWorking();
	s.usesFuel = ship->RunsOnFuel();
	s.fuel = g_fuelPercent(ship);
	s.capacitor = ship->CapacitorLevel();
	s.capacitorMax = ship->CapacitorMax();
	if(ship->HasShields())
	{
		s.shieldUnits = ship->ShieldUnits();
		s.shieldUnitsWorking = g_shieldUnitsWorking(ship);
		s.shieldsUp = ship->ShieldsWorkingAndUp();
		for(int i = 0; i < 6; i++)
			s.shield[i] = ship->ShieldCapacitor(DaVessel::SHIELD(i));
	}
	const quint16 warp = ship->FTLWarpDrive();
	s.warp = DriveOf(ship, warp);
	s.warpSetting = warp ? ship->FTLDriveSetting(warp) : 0;
	s.wormhole = DriveOf(ship, ship->FTLWormholeDrive());
	return s;
}

// ---------------------------------------------------------------- the star map

struct View
{
	bool station = false;			// The player sits at the nav station: as its screen shows it.
	AuId system, selected;
	bool whole = false;				// All that the client has loaded.
	double parsecs = kNear;
	AuPoint turn;
	int names = 1;
	bool lanes = true;
	QList<AuId> route;
};

#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Winvalid-offsetof"
static_assert(offsetof(DaCreature, m_Console) == 0x8a8, "these headers aren't the client's");		// From its CanSeeWormholes.
#pragma GCC diagnostic pop

// What the nav station shows, when the player sits at one.
View ViewOf(const DaPerson* person)
{
	View v;
	if(!person->m_ConsoleLock.tryLockForRead())
		return v;
	const void* at = person->m_Console ? g_dynamicCast(person->m_Console, g_stationType, g_navType, 0) : 0;
	if(const DpStationNav* nav = static_cast<const DpStationNav*>(at))
	{
		v.station = true;
		v.system = nav->m_idSystem;
		// From DrawSectorDisplay: its projection's half width. Closer in, a solar system fills its screen.
		v.parsecs = 29.1 / (DpStationNav::Z_Levels - qBound(int(DpStationNav::Z_Sector0), int(nav->m_Zoom), int(DpStationNav::Z_Sector5)));
		v.turn = nav->m_fRot;
		v.names = nav->m_iNamesVisible;
		v.lanes = nav->m_bWormholesVisible;
		if(nav->m_eSelection == DpStationNav::SEL_SectorAtom)
			v.selected = nav->m_idSelected;
		else if(nav->m_eSelection != DpStationNav::SEL_None && nav->m_eSelection != DpStationNav::SEL_Invalid)
			v.selected = nav->m_idSystem;
		if(nav->m_eWaypoints != DpStationNav::WP_Off && nav->m_WaypointLock.tryLockForRead())
		{
			for(const DeWaypoint& w : static_cast<const QVector<DeWaypoint>&>(nav->m_Waypoints))
				if(!w.m_idSystem.IsNull() && (v.route.isEmpty() || v.route.last() != w.m_idSystem))
					v.route << w.m_idSystem;
			nav->m_WaypointLock.unlock();
		}
	}
	person->m_ConsoleLock.unlock();
	return v;
}

double (*g_galaxyRadius)(int) = 0;
double (*g_galaxyCore)(int) = 0;

// The points of light of a galaxy, once they are made: in another thread, since its picture is large.
QVector<live::Dust> DustOf(int galaxy)
{
	// In the order of AuDef::GALAXY.
	static const char* const names[] = { "AndromedaRising", "BlackHole", "Core", "CrownOfOthon", "DyrathonsRetreat", "EdgeOfTheRift", "FallasEmbrace",
			"FallenLegionsOfMuturon", "HeartOfVictorus", "HouseZanathar", "IndigoSea", "InkarBorderRegion", "MuturonEncounter", "RansuulsFlamingSword", "SevenTen",
			"ShoresOfHazeron", "ThustrasEye", "VeilOfTargoss", "VreenoxEclipse", "VulcansForge", "MilkyWay" };
	static_assert(sizeof names / sizeof *names == GALAXY_Count, "these headers aren't the client's");
	struct Made { QMutex lock; QHash<int, QVector<live::Dust>> dust; };
	static Made& made = *new Made;		// Never deleted: the thread may outlast the game's end.
	if(galaxy < 0 || galaxy >= GALAXY_Count || !g_galaxyRadius || !g_galaxyCore)
		return QVector<live::Dust>();
	const QMutexLocker locked(&made.lock);
	const auto found = made.dust.constFind(galaxy);
	if(found != made.dust.constEnd())
		return *found;
	made.dust.insert(galaxy, QVector<live::Dust>());
	const double radius = g_galaxyRadius(galaxy), core = g_galaxyCore(galaxy);
	const QString path = QString(":data/%1.png").arg(names[galaxy]);
	std::thread([=] {
		const QVector<live::Dust> dust = live::Galaxy(QImage(path), radius, core);
		if(dust.isEmpty())
			Log("the star map: no picture of the galaxy in the client (%s)", qPrintable(path));
		const QMutexLocker locked(&made.lock);
		made.dust[galaxy] = dust; }).detach();
	return QVector<live::Dust>();
}

// The part of the client's map around the middle of the view. 'ship' is in its sector, in parsecs.
live::Map Collect(const AuStarMapData& data, const AuId& sector, const AuPoint& ship, const View& view)
{
	live::Map map;
	map.names = view.names;
	const bool hiding = live::Hiding();
	const auto home = data.m_Sectors.find(sector);
	if(home == data.m_Sectors.end())
		return map;
	map.known = true;
	const int galaxy = home->second.m_Galaxy;
	const auto placeOf = [&](const AuId& id, AuPoint& at, QString& name) {
		if(!id.IsNull())
			for(const auto& s : data.m_Sectors)
			{
				const auto found = s.second.m_Systems.find(id);
				if(s.second.m_Galaxy == galaxy && found != s.second.m_Systems.end())
				{
					at = s.second.m_Loc + found->second.m_Loc;
					name = hiding ? live::Hidden(found->second.m_Name) : found->second.m_Name;
					if(name.isEmpty() && hiding)
						name = "UNNAMED SYSTEM";
					return true;
				}
			}
		return false; };
	const AuPoint shipAt = home->second.m_Loc + ship;
	AuPoint middle = shipAt, at;
	QString name;
	if(view.station && placeOf(view.system, at, name))
		middle = at;
	double parsecs = view.parsecs;
	if(view.whole)
	{
		// The client loads the sectors around the ship by itself: more than that has been asked for or visited.
		double farthest = 0;
		for(const auto& s : data.m_Sectors)
			if(s.second.m_Galaxy == galaxy && !s.second.m_Systems.empty())
			{
				const AuPoint off = s.second.m_Loc - shipAt;
				farthest = std::max(farthest, std::sqrt(off.Dot(off)));
			}
		if(farthest > 26)
		{
			parsecs = farthest + 5;
			map.whole = true;
			// Who knows a good part of the galaxy sees all of it.
			const double all = g_galaxyRadius && galaxy >= 0 && galaxy < GALAXY_Count ? g_galaxyRadius(galaxy) : 0;
			if(all > 0 && farthest > all / 3)
			{
				map.galaxy = true;
				middle = AuPoint(0, 0, 0);
				parsecs = all * 1.02;
				for(const auto& s : data.m_Sectors)
					if(s.second.m_Galaxy == galaxy && !s.second.m_Systems.empty())
						parsecs = std::max(parsecs, std::sqrt(s.second.m_Loc.Dot(s.second.m_Loc)) + 5);
			}
		}
	}
	map.parsecs = parsecs;
	AuMatrix4x4 turn;
	turn.Rotate(view.turn);
	// The station's screen seen from above: its right is starboard, its up is fore.
	const auto own = [&](const AuPoint& p) {
		const AuPoint q = turn.Project((p - middle) * (1 / parsecs));
		return QVector3D(float(q.x), float(q.y), float(q.z)); };
	const auto kept = [](const QVector3D& p) { return p.length() > 1 ? p.normalized() : p; };		// Beyond the edge: at it.

	map.ship = own(shipAt);
	map.hasShip = map.ship.length() <= 1;
	if(map.whole)
		for(live::Dust d : DustOf(galaxy))
		{
			d.at = own(AuPoint(d.at.x(), d.at.y(), d.at.z()));
			if(d.at.length() <= 1)
				map.dust << d;
		}
	for(const auto& s : data.m_Sectors)
	{
		const AuPoint off = s.second.m_Loc - middle;
		if(s.second.m_Galaxy != galaxy || std::sqrt(off.Dot(off)) > parsecs + 18)		// A sector is a cube of 10 parsecs.
			continue;
		for(const auto& y : s.second.m_Systems)
		{
			live::Star star;
			const AuPoint place = s.second.m_Loc + y.second.m_Loc;
			star.at = own(place);
			if(star.at.length() > 1)
				continue;
			star.name = hiding ? live::Hidden(y.second.m_Name) : y.second.m_Name;
			star.id = y.first.GetID();
			star.explored = y.second.IsExplored();
			star.empty = y.second.IsEmptySystem();
			star.blackHole = y.second.IsCoreBlackHole();
			star.city = !y.second.m_Cities.empty();
			map.stars << star;
			if(view.lanes)
				for(const AuStarMapWormhole& w : y.second.m_Wormholes)
					if(w.Polarity() != AuWormhole::Intergalactic && w.Polarity() != AuWormhole::IntergalacticOneWay)
						map.lanes << live::Lane{ star.at, kept(own(place + w.VecToDest())), w.IsExplored() };
		}
	}
	// The nearest, always in the same order: the map itself has none. Of the whole map the explored ones first.
	const bool whole = map.whole;
	const QVector3D near = map.galaxy ? map.ship : QVector3D();
	std::sort(map.stars.begin(), map.stars.end(), [whole, near](const live::Star& a, const live::Star& b) {
		if(whole && a.explored != b.explored)
			return a.explored;
		const float l = (a.at - near).lengthSquared(), m = (b.at - near).lengthSquared();
		return l != m ? l < m : a.id < b.id; });
	map.stars = map.stars.mid(0, kMostStars * (whole ? 6 : 1));
	std::sort(map.lanes.begin(), map.lanes.end(), [near](const live::Lane& a, const live::Lane& b) {
		return a.explored != b.explored ? a.explored : (a.from - near).lengthSquared() < (b.from - near).lengthSquared(); });
	map.lanes = map.lanes.mid(0, kMostLanes * (whole ? 6 : 1));
	if(placeOf(view.selected, at, name))
	{
		map.selected = own(at);
		map.hasSelected = map.selected.length() <= 1;
		map.selectedName = name;
	}
	for(const AuId& id : view.route)
		if(placeOf(id, at, name))
		{
			const AuPoint off = at - shipAt;
			if(!view.station && off.Dot(off) < .05 * .05)
				continue;		// In the system where the ship is.
			if(!view.station)
			{
				// Where the ship is bound for, marked for everyone.
				map.selected = own(at);
				map.hasSelected = map.selected.length() <= 1;
				map.selectedName = name;
			}
			if(map.route.isEmpty())
				map.route << kept(map.ship);
			map.route << kept(own(at));
		}
	return map;
}

// How the sensors' hologram lies: from the solar system, and from the ship itself.
struct Frame
{
	AuMatrix4x4 inverse, turn;		// 'inverse' is from the solar system to the ship.
	double scale = 1;

	static QVector3D Vector(const AuPoint& p) { return QVector3D(float(p.x), float(p.y), float(p.z)); }
	QVector3D OfShip(const AuPoint& p) const { return Vector(turn.Project(p * (1 / scale))); }
	QVector3D OfSystem(const AuPoint& p) const { return OfShip(inverse.Project(p)); }
	QVector3D Direction(const AuPoint& p) const { return Vector(turn.Project(p)).normalized(); }
};

Frame FrameOf(const DpStationSensor& station, const AuMatrix4x4& inverse)
{
	Frame f;
	f.inverse = inverse;
	f.turn.Rotate(station.m_fRot);
	f.scale = station.m_fScale > 0 ? station.m_fScale : 1;
	return f;
}

live::Map EmptyPlot(const Frame& f, double range, const QString& caption)
{
	live::Map map;
	map.sensors = true;
	map.across = f.Direction(AuPoint(1, 0, 0));
	map.along = f.Direction(AuPoint(0, 1, 0));
	map.range = float(range / f.scale);
	map.hasShip = true;
	map.caption = caption;
	return map;
}

live::Contact ContactOf(const AuSensorBlip* b, const Frame& f)
{
	live::Contact c;
	if(b->IsCity() || b->IsBuilding() || b->IsSpaceStation())
		c.kind = live::Contact::Base;
	else if(b->IsWorld())
		c.kind = live::Contact::World;
	else if(b->IsSpacecraft())
		c.kind = live::Contact::Ship;
	else if(b->IsStar())
		c.kind = live::Contact::Sun;
	const AuPoint at = b->EnvLocation();
	c.at = f.OfSystem(at);
	c.foot = f.OfSystem(AuPoint(at.x, at.y, 0));
	const QVector3D stem = c.foot - c.at;
	if(stem.length() > .5f)
		c.foot = c.at + stem.normalized() * .5f;
	if(c.kind != live::Contact::Sun && c.kind != live::Contact::World)
		switch(b->PoliticalStance())
		{
		case POL_Empire: c.stance = live::Contact::Own; break;
		case POL_Friend: case POL_Vassal: c.stance = live::Contact::Friend; break;
		case POL_Enemy: c.stance = live::Contact::Enemy; break;
		default: break;
		}
	c.name = live::Hiding() ? live::Hidden(b->ScreenName()) : b->ScreenName();
	return c;
}

void Nearest(live::Map& map)
{
	std::stable_sort(map.contacts.begin(), map.contacts.end(), [](const live::Contact& a, const live::Contact& b) {
		return a.locked != b.locked ? a.locked : a.at.lengthSquared() < b.at.lengthSquared(); });
	map.contacts = map.contacts.mid(0, 200);
}

// What the sensors show, turned and scaled as on the screen of their station. The ones in
// 'flying' are drawn as missiles.
live::Map Contacts(const DpStationSensor& station, const Frame& f, const AuId& own, const QSet<quint32>& flying = QSet<quint32>())
{
	live::Map map = EmptyPlot(f, station.m_SensorRange, "RADIUS " + g_distance(f.scale));
	if(!station.m_BlipLock.tryLockForRead())
		return map;
	for(const AuSensorBlip* b : static_cast<const std::list<AuSensorBlip*>&>(station.m_SensorBlips))
	{
		// As AuSensorBlipList::DrawSensorConsoleBlips chooses them.
		if(!b->TestStance(station.m_ShowEmpire, station.m_ShowFriend, station.m_ShowNeutral, station.m_ShowEnemy, true))
			continue;
		bool shown;
		if(b->IsVehicle())
			shown = station.m_bVehicles;
		else if(b->IsCity() || b->IsBuilding())
			shown = station.m_bCities;
		else if(b->IsCreature())
			shown = false;
		else if(b->IsWorld())
			shown = station.m_bPlanets;
		else if(b->IsSpaceStation())
			shown = station.m_bStations && b->AtomId() != own;
		else if(b->IsSpacecraftHiding())
			shown = false;
		else if(b->IsSpacecraft())
			shown = station.m_bShips && b->AtomId() != own;
		else if(b->IsStar())
			shown = station.m_bStars;
		else
			shown = b->IsSensorConsoleBlip() && !flying.contains(b->AtomId().GetID());
		live::Contact c = ContactOf(b, f);
		if(!shown || c.at.length() > 1)
			continue;
		c.locked = !station.m_idLockedBlip.IsNull() && b->AtomId() == station.m_idLockedBlip;
		if(station.m_SelBlip && b->IsSame(station.m_SelBlip))
		{
			map.hasSelected = true;
			map.selected = c.at;
			map.selectedName = c.name;
		}
		map.contacts << c;
	}
	station.m_BlipLock.unlock();
	Nearest(map);
	return map;
}

// ------------------------------------------- away from the sensor station
// Only what this client has anyway to draw the world outside, found with the game's own scan,
// as DpStationSensor::Rx does it: a cloaked ship stays as hidden as the game wants it.

// An AuSensorBlipList: its constructor and destructor are not to be had without the client's table.
struct Blips
{
	uintptr_t table = g_blipListTable;
	std::list<AuSensorBlip*> list;

	Blips() {}
	Blips(const Blips&) = delete;
	~Blips()
	{
		for(AuSensorBlip* b : list)
			delete b;
	}
	AuSensorBlipList& Of() { return *reinterpret_cast<AuSensorBlipList*>(this); }
};
static_assert(sizeof(Blips) == sizeof(AuSensorBlipList), "not laid out as the client's list");

// Never a ship that could cloak, cloaked or not (a rule of this hook), nor one not known for sure.
bool MayCloak(const AuId& id, const DaAtomList& around)
{
	for(const DaAtom* a : around)
		if(a->Id() == id)
		{
			const void* vessel = g_dynamicCast(a, g_atomType, g_vesselType, 0);
			return !vessel || g_hasCloak(static_cast<const DaVessel*>(vessel));
		}
	return true;
}

// How far the short-range plot reaches, in metres, from 500 to 32000: as near as shows what matters. In a fight those in it, otherwise
// all ships. 'away' in feet; 'now' is what it reaches at present.
int ReachFor(const QList<double>& away, const QList<QPair<double, double>>& engaged, int now)
{
	double far = 0;
	for(const auto& e : engaged)
		far = qMax(far, e.second);
	if(engaged.isEmpty())
		for(const double a : away)
			if(a <= kNearbyFeet)
				far = qMax(far, a);
	if(far <= 0)
		return 32000;
	const double metres = far * .3048;
	int reach = 500;
	while(reach < 32000 && metres > reach * .8)
		reach *= 2;
	// Not to and fro at the edge between two.
	return reach < now && metres > reach * .65 ? qMin(now, reach * 2) : reach;
}

live::Map Nearby(const std::list<AuSensorBlip*>& blips, const DaAtomList& around, const Frame& f, double range, const AuId& own,
		const QSet<quint32>& flying)
{
	live::Map map = EmptyPlot(f, range, f.scale * .3048 < 999 ? QString("SHORT RANGE %1 M").arg(qRound(f.scale * .3048)) :
			QString("SHORT RANGE %1 KM").arg(qRound(f.scale * .0003048)));
	QList<QPair<float, live::Contact>> far;
	QStringList notes;
	const auto note = [&](const AuSensorBlip* b, const char* what) {
		if(notes.size() < 40)
			notes << QString("%1 '%2' type %3 stance %4: %5").arg(b->AtomId().GetID()).arg(b->ScreenName()).arg(int(b->Type())).arg(int(b->PoliticalStance())).arg(what); };
	for(const AuSensorBlip* b : blips)
	{
		if(b->IsCreature() || b->IsSpacecraftHiding() || b->AtomId() == own || flying.contains(b->AtomId().GetID()))
		{
			if(!b->IsCreature())
				note(b, b->IsSpacecraftHiding() ? "left out, hiding" : b->AtomId() == own ? "the own ship" : "drawn as a missile");
			continue;
		}
		if(!b->IsWorld() && !b->IsStar() && !b->IsVehicle() && !b->IsCity() && !b->IsBuilding() && !b->IsSpacecraft() && !b->IsSpaceStation() &&
				!b->IsSensorConsoleBlip())
		{
			note(b, "left out, not for a sensor console");
			continue;
		}
		live::Contact c = ContactOf(b, f);
		const float away = c.at.length();
		if(c.kind == live::Contact::Sun || c.kind == live::Contact::World)
		{
			if(away > 1)
			{
				// Too far for this plot: at its edge, to show where it is.
				c.at = c.foot = c.at / away;
				far << qMakePair(away, c);
				continue;
			}
		}
		else if(away * f.scale > qMin(range, kNearbyFeet))
		{
			note(b, "left out, too far");
			continue;
		}
		if((b->IsSpacecraft() || b->IsSpaceStation()) && MayCloak(b->AtomId(), around))
		{
			note(b, "left out, may cloak or not known");
			continue;
		}
		if(!b->IsBuilding())
			note(b, "shown");
		if(away > 1)
			c.at = c.foot = c.at / away;		// Beyond what the plot reaches now: at its edge.
		map.contacts << c;
	}
	static QStringList last;
	notes.sort();
	if(notes != last)
	{
		last = notes;
		Note("contacts, sensors reach %.0f ft, %d atoms around:%s%s", range, around.size(), notes.isEmpty() ? " none" : "\n    ", qPrintable(notes.join("\n    ")));
	}
	Nearest(map);
	// A city's buildings are one spot at this scale.
	QList<live::Contact> apart;
	for(const live::Contact& c : map.contacts)
	{
		bool same = false;
		if(c.kind == live::Contact::Base)
			for(const live::Contact& o : apart)
				same = same || (o.kind == c.kind && o.stance == c.stance && (o.at - c.at).lengthSquared() < .05f * .05f);
		if(!same)
			apart << c;
	}
	std::stable_sort(far.begin(), far.end(), [](const QPair<float, live::Contact>& a, const QPair<float, live::Contact>& b) { return a.first < b.first; });
	for(const auto& p : far.mid(0, 10))
		apart << p.second;
	map.contacts = apart;
	return map;
}

// ------------------------------------------------------------------- the fight
// Shots and hits are effects that the game sends to be drawn and heard; missiles are atoms.

struct Fight
{
	struct Shot { AuPoint from, to; live::Shot::By by; double at; };			// In the ship's space, feet.
	struct Hit { AuPoint from; bool shield; double at; bool traced; };		// 'traced': from who fired it, not from where it struck.
	struct Flying { AuPoint place, was, moves; double measured, seen; bool own, incoming; };	// 'place' in the system's; the others from the ship.
	QList<Shot> shots;
	QList<Hit> hits;
	QList<Hit> marks;					// The places that were struck, in the ship's space.
	QHash<quint32, Flying> flying;
	QHash<quint64, double> known;		// Effects already seen.
	QHash<quint16, QPair<qint64, double>> bays;		// When a bay fired last: by the server's clock, and as seen here.
	double weapons = -100, turrets = -100, hit = -100, indoors = -100;
	QList<QPair<double, double>> engaged;	// When, and how far away the other one was.
};

const size_t kEffectStart = 0x70;
const double kShotSeconds = 1.2, kHitSeconds = 2.5, kWordSeconds = 4;

#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Winvalid-offsetof"
// From the client's own HasVisualEffect, AddEffect and DaMissile::RxUpdate.
static_assert(offsetof(DaAtom, m_EffectsLock) == 0x50 && offsetof(DaAtom, m_Effects) == 0x58, "these headers aren't the client's");
static_assert(offsetof(AuEffect, m_Visual) == 0xa8 && offsetof(AuEffect, m_Start) == kEffectStart, "these headers aren't the client's");
static_assert(offsetof(DaSc, m_DesignLock) == 0xce0 && offsetof(DaSc, m_BayFired) == 0x690, "these headers aren't the client's");	// WeaponBayCanFire
static_assert(offsetof(DaMissile, m_EmpireId) == 0x508, "these headers aren't the client's");
static_assert(offsetof(DaSc, m_DamageLock) == 0x890 && offsetof(DaSc, m_Damage) == 0x898, "these headers aren't the client's");		// HitsDamageSystem
static_assert(offsetof(DaSc, m_AirLock) == 0x1010 && offsetof(DaSc, m_AirPressures) == 0x1028, "these headers aren't the client's");	// AirPressure
#pragma GCC diagnostic pop

bool IsFiring(VISUAL_EFFECT v) { return v >= VISUAL_FireCannon && v <= VISUAL_FireShotgun; }
bool IsHit(VISUAL_EFFECT v) { return v >= VISUAL_HitAcid && v <= VISUAL_HitSonic; }

// Calls 'use' for each effect of an atom not seen before.
template<class F> void NewEffects(Fight& fight, const DaAtom* atom, double now, F use)
{
	if(!atom->m_Effects || !atom->m_EffectsLock.tryLockForRead())
		return;
	if(atom->m_Effects)
	{
		const QList<AuEffect>& effects = atom->m_Effects->m_Effects;
		for(int i = 0; i < effects.size(); i++)
		{
			const AuEffect& e = effects.at(i);
			qint64 start;
			memcpy(&start, reinterpret_cast<const char*>(&e) + kEffectStart, sizeof start);
			const quint64 key = (quint64(start) << 20) ^ (quint64(atom->Id().GetID()) << 8) ^ quint64(e.m_Visual) ^
					quint64(qint64((e.m_OriginLoc.x + e.m_OriginLoc.y * 3 + e.m_OriginLoc.z * 7) * 16)) ^
					(quint64(qint64(e.m_TargetLoc.x + e.m_TargetLoc.y * 3 + e.m_TargetLoc.z * 7)) << 24) ^ (quint64(e.m_Sound) << 48);
			if(!fight.known.contains(key))
			{
				if(e.m_Visual != VISUAL_None)
					Note("effect on %u '%s': visual %d sound %d shield %d from (%.0f %.0f %.0f) to (%.0f %.0f %.0f)", atom->Id().GetID(), qPrintable(atom->Name()),
							int(e.m_Visual), e.m_Sound, e.m_ShieldHit, e.m_OriginLoc.x, e.m_OriginLoc.y, e.m_OriginLoc.z, e.m_TargetLoc.x, e.m_TargetLoc.y, e.m_TargetLoc.z);
				use(e);
			}
			fight.known[key] = now;
		}
	}
	atom->m_EffectsLock.unlock();
}

// Looks at the ship, its crew and what flies around it.
void Watch(Fight& fight, const DaSc* ship, const DaAtomList& aboard, const DaAtomList& around, double now)
{
	const double size = ship->RoughRadius();
	const AuPoint middle = ship->DesignCenterOffset();
	QList<Fight::Hit> struck;
	NewEffects(fight, ship, now, [&](const AuEffect& e) {
		Note("  on the own ship (size %.0f ft)", size);
		if(IsFiring(e.m_Visual) && e.m_Sound != SOUND_Harvest)		// Harvesters use the same beam.
		{
			fight.weapons = now;
			fight.shots << Fight::Shot{ e.m_OriginLoc, e.HasTargetLoc() ? e.m_TargetLoc : e.m_OriginLoc * 2, live::Shot::Bay, now };
			if(e.HasTargetLoc())
				fight.engaged << qMakePair(now, (e.m_TargetLoc - middle).Length());
		}
		// The game doesn't send where a hit came from, only where it struck (seen in the arena, 2026-12-28).
		else if(e.m_Visual == VISUAL_Explosion || IsHit(e.m_Visual))
		{
			struck << Fight::Hit{ e.m_OriginLoc - middle, e.m_ShieldHit, now, false };
			fight.marks << Fight::Hit{ e.m_OriginLoc, e.m_ShieldHit, now, false };
		}
	});
	for(const DaAtom* a : aboard)
	{
		if(!a->m_Effects)
			continue;
		const DaCreature* gunner = static_cast<const DaCreature*>(g_dynamicCast(a, g_atomType, g_creatureType, 0));
		if(!gunner || (!gunner->m_Body && !gunner->m_Animalia) || !g_turretPose(gunner))
		{
			NewEffects(fight, a, now, [&](const AuEffect& e) {
				Note("  aboard, not at a turret: not counted");
				if(IsFiring(e.m_Visual) || e.m_Visual == VISUAL_KnifeSwish)
					fight.indoors = now;
			});
			continue;
		}
		const AuMatrix4x4 seat = ship->EnvTransform().Inverse() * gunner->EnvTransform();
		NewEffects(fight, a, now, [&](const AuEffect& e) {
			if(!IsFiring(e.m_Visual))
				return;
			fight.turrets = now;
			Note("  by a gunner at a turret");
			fight.shots << Fight::Shot{ seat.Project(e.m_OriginLoc), seat.Project(e.m_TargetLoc), live::Shot::Turret, now };
		});
	}
	const AuPoint here = ship->EnvLocation();
	for(const DaAtom* a : around)
	{
		if(*reinterpret_cast<const uintptr_t*>(a) != g_missileTable)
		{
			// Other ships' shots, which every client gets to draw them.
			if(a == ship || !a->m_Effects)
				continue;
			const AuMatrix4x4 theirs = ship->EnvTransform().Inverse() * a->EnvTransform();
			NewEffects(fight, a, now, [&](const AuEffect& e) {
				if(!IsFiring(e.m_Visual) || e.m_Sound == SOUND_Harvest || !e.HasTargetLoc())
					return;
				const AuPoint from = theirs.Project(e.m_OriginLoc), to = theirs.Project(e.m_TargetLoc);
				const bool here = (to - middle).Length() < size * 1.3 + 100;
				Note("  a shot from %.0f ft away, ending %.0f ft from the own ship's middle: %s", (from - middle).Length(), (to - middle).Length(),
						here ? "at this ship" : "at another");
				if(here)
				{
					fight.engaged << qMakePair(now, (from - middle).Length());
					// Its hit may have been told before.
					bool known = false;
					for(Fight::Hit& h : fight.hits)
						if(!known && !h.traced && now - h.at < 1.5)
						{
							h.from = from - middle;
							h.traced = known = true;
						}
					if(!known)
						fight.hits << Fight::Hit{ from - middle, false, now, true };
					fight.hit = now;
				}
				// A ship that could cloak stays unseen: only its hit is shown.
				const void* vessel = g_dynamicCast(a, g_atomType, g_vesselType, 0);
				if(!vessel || !g_hasCloak(static_cast<const DaVessel*>(vessel)))
					fight.shots << Fight::Shot{ from, to, here ? live::Shot::AtShip : live::Shot::Other, now };
			});
			continue;
		}
		const AuPoint place = a->EnvLocation(), from = place - here;
		const quint32 id = a->Id().GetID();
		auto f = fight.flying.find(id);
		if(f == fight.flying.end())
			Note("missile %u '%s' fired by %u (own ship %u), empire %u, %.0f ft away", id, qPrintable(a->Name()), static_cast<const DaMissile*>(a)->ArmedBy().GetID(),
					ship->Id().GetID(), a->EmpireId(), from.Length());
		if(f == fight.flying.end())
			f = fight.flying.insert(id, Fight::Flying{ place, from, AuPoint(), now, now, static_cast<const DaMissile*>(a)->ArmedBy() == ship->Id(), false });
		else if(now - f->measured >= .25)
		{
			f->moves = (from - f->was) * (1 / (now - f->measured));
			f->was = from;
			f->measured = now;
			// The game doesn't say what a missile is after. It comes here when it would pass close by within a minute.
			const double speed2 = f->moves.Dot(f->moves), when = speed2 > 1 ? -from.Dot(f->moves) / speed2 : -1;
			const AuPoint closest = from + f->moves * when;
			const bool before = f->incoming;
			f->incoming = !f->own && when > 0 && when < 60 && closest.Length() < size * 2 + 500;
			if(before != f->incoming)
				Note("missile %u is %s: %.0f ft away, %.0f ft/s, passes at %.0f ft in %.1f s", id, f->incoming ? "incoming" : "no longer incoming", from.Length(),
						std::sqrt(speed2), closest.Length(), when);
		}
		f->place = place;
		f->seen = now;
	}
	for(const Fight::Hit& h : struck)
	{
		bool known = false;
		for(Fight::Hit& o : fight.hits)
			if(!known && o.traced && now - o.at < 1.5)
			{
				known = true;
				o.shield = o.shield || h.shield;
			}
		// Without a shot from outside, a fight in the ship's own rooms may have hit its walls.
		if(!known && !h.shield && now - fight.indoors < 2)
			Note("  a hit from inside the ship: not counted");
		else if(!known)
			fight.hits << h;
		if(known || h.shield || now - fight.indoors >= 2)
		{
			fight.hit = now;
			Note("  INCOMING FIRE, %s", known ? "traced to who fired" : "from the side where it struck");
		}
	}
	while(!fight.engaged.isEmpty() && now - fight.engaged.first().first > 10)
		fight.engaged.removeFirst();
	for(auto f = fight.flying.begin(); f != fight.flying.end();)
		f = now - f->seen > .5 ? fight.flying.erase(f) : std::next(f);
	for(auto k = fight.known.begin(); k != fight.known.end();)
		k = now - *k > 15 ? fight.known.erase(k) : std::next(k);
	while(!fight.shots.isEmpty() && (now - fight.shots.first().at > kShotSeconds || fight.shots.size() > 60))
		fight.shots.removeFirst();
	while(!fight.hits.isEmpty() && (now - fight.hits.first().at > kHitSeconds || fight.hits.size() > 20))
		fight.hits.removeFirst();
	while(!fight.marks.isEmpty() && (now - fight.marks.first().at > kHitSeconds || fight.marks.size() > 20))
		fight.marks.removeFirst();
}

// The weapon bays, in the order of their parts, and the turrets. As the game decides whether
// one can fire: it has power and isn't shot to pieces.
QList<live::Status> Weapons(Fight& fight, const DaSc* ship, double now)
{
	ship->m_DesignLock.lockForRead();
	QList<quint16> bays = ship->m_Design.WeaponBays().keys(), turrets = ship->m_Design.Turrets().keys();
	ship->m_DesignLock.unlock();
	std::sort(bays.begin(), bays.end());
	if(!bays.isEmpty() && ship->m_BayLock.tryLockForRead())
	{
		for(const auto& b : ship->m_BayFired)
		{
			qint64 when;
			memcpy(&when, &b.second.m_When, sizeof when);
			const auto known = fight.bays.find(b.first);
			if(known == fight.bays.end())
				fight.bays.insert(b.first, qMakePair(when, now - fight.weapons < 1 ? now : -100.));
			else if(known->first != when)
				*known = qMakePair(when, now);
		}
		ship->m_BayLock.unlock();
	}
	QList<live::Status> lines;
	int ready = 0, number = 0;
	bool firing = false;
	for(const quint16 bay : bays)
	{
		if(!DbCommodity::IsBayWeaponModule(g_moduleOf(ship, SYS_Weapon, bay)))
			continue;		// A harvester or a tractor beam.
		// Its key is the number of a part of the design, such as 1124: counted instead.
		const QString name = QString("WEAPON BAY %1 ").arg(++number);
		if(!g_operational(ship, AuSysId(SYS_Weapon, bay)))
			lines << live::Status{ name + "DISABLED", live::Status::Off };
		else if(!g_powerOf(ship, SYS_Weapon, bay))
			lines << live::Status{ name + "OFF", live::Status::Off };
		else if(now - fight.bays.value(bay, qMakePair(qint64(0), -100.)).second < kWordSeconds)
		{
			lines << live::Status{ name + "ACTIVE", live::Status::Active };
			firing = true;
			++ready;
		}
		else
		{
			lines << live::Status{ name + "STANDING BY", live::Status::Ready };
			++ready;
		}
	}
	if(lines.size() > 6)
	{
		const int all = lines.size();
		lines.clear();
		lines << (ready ? live::Status{ QString("WEAPON BAYS: %1 OF %2 STANDING BY").arg(ready).arg(all), firing ? live::Status::Active : live::Status::Ready } :
				live::Status{ "WEAPON BAYS OFF", live::Status::Off });
	}
	int up = 0;
	for(const quint16 turret : turrets)
		up += g_operational(ship, AuSysId(SYS_Turret, turret)) && g_powerOf(ship, SYS_Turret, turret);
	if(up)
		lines << live::Status{ up == turrets.size() ? QString("PDC'S STANDING BY") : QString("PDC'S STANDING BY: %1 OF %2").arg(up).arg(turrets.size()),
				live::Status::Ready };
	else if(!turrets.isEmpty())
		lines << live::Status{ "PDC'S OFF", live::Status::Off };
	QStringList texts;
	for(const live::Status& l : lines)
		texts << l.text;
	static QString last;
	const QString all = QString("%1 bays, %2 turrets: %3").arg(bays.size()).arg(turrets.size()).arg(texts.join("; "));
	if(all != last)
		Note("weapons, %s", qPrintable(last = all));
	return lines;
}

// What is broken aboard, which the game sends to everyone who sees the ship.
live::Damage ReadDamage(const DaSc* ship, const std::shared_ptr<const live::Blueprint>& shape)
{
	live::Damage d;
	d.shape = shape;
	struct System { AuSysId id; QString name; quint32 hits; };
	QList<System> all;
	static const struct { SYSTEM system; const char* name; } whole[] = { { SYS_ManeuverDrive, "MANEUVER DRIVE" }, { SYS_LifeSupport, "LIFE SUPPORT" },
			{ SYS_PowerPlant, "POWER PLANT" }, { SYS_Sensor, "SENSORS" }, { SYS_Shield, "SHIELDS" }, { SYS_Capacitor, "CAPACITOR" } };
	for(const auto& s : whole)
		all << System{ AuSysId(s.system), s.name, 0 };
	ship->m_DesignLock.lockForRead();
	QList<quint16> bays = ship->m_Design.WeaponBays().keys(), turrets = ship->m_Design.Turrets().keys();
	ship->m_DesignLock.unlock();
	std::sort(bays.begin(), bays.end());
	std::sort(turrets.begin(), turrets.end());
	int number = 0;
	for(const quint16 bay : bays)		// The same numbers as at the foot of the sensors' hologram.
		all << System{ AuSysId(SYS_Weapon, bay), DbCommodity::IsBayWeaponModule(g_moduleOf(ship, SYS_Weapon, bay)) ? QString("WEAPON BAY %1").arg(++number) :
				QString("UTILITY BAY"), 0 };
	number = 0;
	for(const quint16 turret : turrets)
		all << System{ AuSysId(SYS_Turret, turret), QString("PDC %1").arg(++number), 0 };
	if(shape)
	{
		QList<quint32> keys = shape->places.keys();
		std::sort(keys.begin(), keys.end());
		QHash<int, int> numbers;
		QHash<QString, int> alike, counted;
		for(const QString& n : shape->stations)
			++alike[n];
		for(const quint32 key : keys)
		{
			const SYSTEM system = SYSTEM((key >> 16) - 1);
			const quint16 which = key & 0xffff;
			if(!which || system == SYS_Weapon || system == SYS_Turret)
				continue;
			QString station = shape->stations.value(key);
			if(alike.value(station) > 1)
				station += QString(" %1").arg(++counted[station]);
			const QString name = system == SYS_CommandAndControl ? station : system == SYS_FTLDrive ? QString("FTL DRIVE %1").arg(++numbers[system]) :
					system == SYS_VehicleLaunch ? QString("LAUNCHER %1").arg(++numbers[system]) : system == SYS_VehicleLanding ? QString("LANDING SYSTEM %1").arg(++numbers[system]) :
					QString("SYSTEM %1").arg(which);
			all << System{ AuSysId(system, which), name, 0 };
		}
	}
	ship->m_DesignLock.lockForRead();
	// And whatever else the game's damage report would have.
	QSet<AuSysId> reported;
	g_systemsOf(&ship->m_Design, reported, false);
	for(const System& s : all)
		reported.remove(s.id);
	for(const AuSysId& id : reported)
		all << System{ id, g_systemName(&ship->m_Design, id).section(',', 0, 0).toUpper(), 0 };
	for(System& s : all)
		s.hits = g_hitsOf(&ship->m_Design, s.id);
	ship->m_DesignLock.unlock();
	// What can be shot away: plating, tanks and hold. The game's "structure" counts the frame too, which is never
	// hit (DaSc::SelectStructuralSystemToDamage), so it still said 70% when a ship was lost (arena, 2026-12-28).
	const AuSysId* outer = Outer();
	static const char* const outerNames[] = { "HULL PLATING", "FUEL CELL", "HOLD" };
	quint32 hull = 0, torn = 0, hitsOuter[3];
	const quint32 structure = g_hitsStructural(ship);
	ship->m_DesignLock.lockForRead();
	for(int i = 0; i < 3; i++)
		hull += hitsOuter[i] = g_hitsOf(&ship->m_Design, outer[i]);
	ship->m_DesignLock.unlock();
	AuRepairParts parts;
	ship->m_DamageLock.lockForRead();
	const quint32 tornStructure = g_damageStructural(&ship->m_Damage);
	// A shot can take more from one of them than it had: that is not gone from the others (arena, 2026-12-29: 0% for
	// the last six seconds of a ship).
	QStringList parts3;
	for(int i = 0; i < 3; i++)
	{
		const quint32 gone = g_damageOf(&ship->m_Damage, outer[i]);
		torn += qMin(gone, hitsOuter[i]);
		parts3 << QString("%1/%2").arg(gone).arg(hitsOuter[i]);
		if(!hitsOuter[i])
			continue;
		++d.systems;
		if(gone)
			d.hurt << live::Hurt{ outerNames[i], GonePercent(gone, hitsOuter[i]), false, QVector3D(), QString() };
	}
	for(const System& s : all)
	{
		if(!s.hits)
			continue;
		++d.systems;
		const quint32 broken = g_damageOf(&ship->m_Damage, s.id);
		if(!broken)
			continue;
		const quint32 key = live::BlueprintMaker::Key(s.id.System(), s.id.Which());
		live::Hurt h;
		h.name = s.name;
		h.percent = GonePercent(broken, s.hits);
		h.placed = shape && shape->places.contains(key);
		if(h.placed)
			h.at = shape->places.value(key);
		d.hurt << h;
	}
	g_partsNeeded(&ship->m_Damage, parts);
	ship->m_DamageLock.unlock();
	const auto left = [](quint32 torn, quint32 all) { return !torn || !all ? 100 : torn >= all ? 0 : qBound(1, int(100. * (all - torn) / all), 99); };
	const int structureLeft = left(tornStructure, structure);
	d.hull = qMin(left(torn, hull), structureLeft);
	d.structure = structureLeft;
	d.fire = g_burning(ship);
	std::stable_sort(d.hurt.begin(), d.hurt.end(), [](const live::Hurt& a, const live::Hurt& b) { return a.percent > b.percent; });
	QList<QPair<quint32, COMMODITYID>> needed;
	for(auto p = parts.cbegin(); p != parts.cend(); ++p)
		if(*p)
			needed << qMakePair(*p, p.key());
	std::sort(needed.begin(), needed.end(), [](const QPair<quint32, COMMODITYID>& a, const QPair<quint32, COMMODITYID>& b) {
		return a.first != b.first ? a.first > b.first : a.second < b.second; });
	QStringList list;
	for(const auto& n : needed.mid(0, 4))
		list << QString("%1 X %2").arg(n.first).arg(g_commodityName(static_cast<const AuGlobal*>(*g_global), n.second).toUpper());
	d.needs = list.join(", ") + (needed.size() > 4 ? " ..." : "");
	ship->m_AirLock.lockForRead();
	for(auto a = ship->m_AirPressures.cbegin(); a != ship->m_AirPressures.cend(); ++a)
		if(*a < 30)			// Where the game itself speaks of a breach.
			d.airless << a.key();
	ship->m_AirLock.unlock();
	d.airless.sort();
	static QString last;
	QStringList told;
	for(const live::Hurt& h : d.hurt)
		told << QString("%1 %2%%3").arg(h.name).arg(h.percent).arg(h.placed ? "" : " (no place)");
	const QString now = QString("damage: hull %1% (structure %2%; plating, tanks, hold: %3)%4, hurt: %5; no air: %6; needs %7").arg(d.hull).arg(structureLeft).arg(parts3.join(", "),
			d.fire ? ", on fire" : "", told.join(", "), d.airless.join(", "), d.needs);
	static double planned = -9;			// The announcer reads it too, without the plans: once is enough.
	if(shape)
		planned = Now();
	if(now != last && (shape || Now() - planned > 1))
		Note("%s", qPrintable(last = now));
	return d;
}

// The damage control hologram's own part of a map.
live::Map DamageMap(const live::Damage& d, const Fight& fight, double now)
{
	live::Map map;
	map.damaged = map.known = true;
	map.names = 0;
	map.own = d;
	map.caption = d.shape ? "DAMAGE CONTROL" : "READING THE SHIP'S PLANS";
	map.underFire = now - fight.hit < kWordSeconds;
	map.status << live::Status{ QString("HULL %1 %").arg(d.hull), d.hull < 35 ? live::Status::Bad : d.hull < 75 ? live::Status::Active : live::Status::Ready };
	map.status << (d.airless.isEmpty() ? live::Status{ "AIR IN ALL ROOMS", live::Status::Ready } :
			live::Status{ QString("NO AIR IN %1 ROOM%2").arg(d.airless.size()).arg(d.airless.size() > 1 ? "S" : ""), live::Status::Bad });
	if(d.fire)
		map.status << live::Status{ "SHIP ON FIRE", live::Status::Bad };
	if(d.hurt.isEmpty())
		map.status << live::Status{ "NO DAMAGE", live::Status::Ready };
	for(int i = 0; i < d.hurt.size() && i < 5; i++)
	{
		const live::Hurt& h = d.hurt[i];
		map.status << (i == 4 && d.hurt.size() > 5 ? live::Status{ QString("AND %1 MORE").arg(d.hurt.size() - 4), live::Status::Active } :
				live::Status{ h.name + (h.percent >= 100 ? QString(" DESTROYED") : QString(" -%1 %").arg(h.percent)), h.percent >= 50 ? live::Status::Bad : live::Status::Active });
	}
	for(const Fight::Hit& h : fight.marks)
		if(now - h.at <= kHitSeconds)
			map.struck << live::Impact{ QVector3D(float(h.from.x), float(h.from.y), float(h.from.z)), h.shield, float((now - h.at) / kHitSeconds) };
	return map;
}

QSet<quint32> FlyingIds(const Fight& fight)
{
	QSet<quint32> ids;
	for(auto f = fight.flying.cbegin(); f != fight.flying.cend(); ++f)
		ids << f.key();
	return ids;
}

live::Map ScanNearby(const DaSc* ship, const DaAtomList& around, Frame& f, const Fight& fight, int& reach)
{
	const DaAtom* system = ship->FindEnvironmentAtom();
	const DaAtom* parent = g_parent(ship);
	const int state = !system ? 0 : ship->SensorsWorking() ? 1 : 2;
	static int last = -1;
	if(state != last)
	{
		last = state;
		Note("sensors %s; the ship is in '%s', its surroundings '%s'", state == 0 ? "have no surroundings" : state == 1 ? "work" : "are off",
				parent ? qPrintable(parent->Name()) : "nothing", system ? qPrintable(system->Name()) : "none");
	}
	if(state != 1)
		return EmptyPlot(f, 0, "SENSORS OFF");
	const double range = g_sensorRange(ship);
	AuId world;
	const int domain = ship->GunnerDomain(world);
	std::unordered_map<quint32, POLITICAL_STANCE, AuEmpireIdHash> stances;
	Blips blips;
	// 1: what a sensor console shows. No weapon range: with one the game would mark ships as being in range.
	system->SensorScan(blips.Of(), ship->EnvLocation(), ship->Id(), ship->EmpireId(), domain, world, float(range), 0, 1, AuId(), stances);
	QList<double> away;
	for(const AuSensorBlip* b : blips.list)
		if((b->IsSpacecraft() || b->IsSpaceStation()) && !b->IsSpacecraftHiding() && b->AtomId() != ship->Id() && !MayCloak(b->AtomId(), around))
			away << f.inverse.Project(b->EnvLocation()).Length();
	const int before = reach;
	reach = ReachFor(away, fight.engaged, reach);
	if(reach != before)
		Note("the plot reaches %d m", reach);
	f.scale = reach / .3048;
	return Nearby(blips.list, around, f, range, ship->Id(), FlyingIds(fight));
}

// The fight as it is at this moment, into a plot.
void AddFight(live::Map& map, const Fight& fight, const Frame& f, double now, bool sensing, const QList<live::Status>& status)
{
	map.weapons = now - fight.weapons < kWordSeconds;
	map.turrets = now - fight.turrets < kWordSeconds;
	map.underFire = now - fight.hit < kWordSeconds;
	map.status = status;
	static int told = 0;
	const int alarms = map.weapons | map.turrets << 1 | map.underFire << 2;
	if(alarms != told)
		Note("shown: %s%s%s%s", map.weapons ? "WEAPONS ACTIVE " : "", map.turrets ? "PDC'S ACTIVE " : "", map.underFire ? "INCOMING FIRE" : "", alarms ? "" : "no alarm");
	told = alarms;
	if(map.turrets)			// The alarm says it already.
		for(int i = 0; i < map.status.size(); i++)
			if(map.status[i].text.startsWith("PDC"))
				map.status.removeAt(i--);
	for(const Fight::Shot& s : fight.shots)
	{
		if(now - s.at > kShotSeconds)
			continue;
		const QVector3D from = f.OfShip(s.from);
		QVector3D to = f.OfShip(s.to);
		if(s.by == live::Shot::AtShip || s.by == live::Shot::Other)
		{
			if(from.length() > 1.02f)
				continue;
			if(to.length() > 1)
				to.normalize();
		}
		else		// Long enough to see, however wide the plot.
			to = from + f.Direction(s.to - s.from) * qBound(.3f, (to - from).length(), 1.f);
		map.shots << live::Shot{ from, to, s.by, float((now - s.at) / kShotSeconds) };
	}
	for(const Fight::Hit& h : fight.hits)
		if(now - h.at <= kHitSeconds)
			map.impacts << live::Impact{ f.Direction(h.from), h.shield, float((now - h.at) / kHitSeconds) };
	if(!sensing)
		return;
	for(const Fight::Flying& m : fight.flying)
	{
		const QVector3D at = f.OfSystem(m.place);
		if(at.length() <= 1)
			map.rockets << live::Rocket{ at, f.Direction(f.inverse.ProjectVector(m.moves)), m.own, m.incoming };
	}
}

// The sensor station where the player sits: only there the game sends all contacts.
// False when they sit elsewhere.
bool ReadSensors(const DaSc* ship, const DaPerson* person, const QSet<quint32>& flying, live::Map& map, Frame& frame)
{
	bool seated = false;
	if(!person->m_ConsoleLock.tryLockForRead())
		return false;
	const void* at = person->m_Console ? g_dynamicCast(person->m_Console, g_stationType, g_sensorType, 0) : 0;
	if(at)
	{
		const DpStationSensor& station = *static_cast<const DpStationSensor*>(at);
		frame = FrameOf(station, ship->EnvTransform().Inverse());
		map = Contacts(station, frame, ship->Id(), flying);
		seated = true;
	}
	person->m_ConsoleLock.unlock();
	return seated;
}

// 0: around the ship; 1: the whole map; between them while it changes.
double WholeAt(double now)
{
	double t = std::fmod(now, kNearSeconds + kWholeSeconds + 2 * kZoomSeconds) - kNearSeconds;
	const auto ease = [](double x) { return x * x * (3 - 2 * x); };
	return t <= 0 ? 0 : t < kZoomSeconds ? ease(t / kZoomSeconds) : (t -= kZoomSeconds) < kWholeSeconds ? 1 : ease(1 - (t - kWholeSeconds) / kZoomSeconds);
}

// False when the client is just writing its map: then the last one stays.
bool ReadMap(const DaSc* ship, const DaPerson* person, bool whole, live::Map& map)
{
	char* global = static_cast<char*>(*g_global);
	const DaSector* sector = ship->FindParentSector();
	if(!global || *reinterpret_cast<uintptr_t*>(global) != g_clientGlobalTable || !sector)
	{
		map = live::Map();
		return true;
	}
	View view = ViewOf(person);
	if(!view.station)
	{
		view.whole = whole;
		// The game sends everyone aboard the ship's next waypoint.
		if(ship->m_WaypointLock.tryLockForRead())
		{
			const QVector<DeWaypoint>& route = ship->m_aWaypoints;
			if(!route.isEmpty())
				view.route << route.first().m_idSystem;
			ship->m_WaypointLock.unlock();
		}
	}
	AuPoint at;
	ship->GetLocationRelativeToParent(at, sector);
	QReadWriteLock& lock = *reinterpret_cast<QReadWriteLock*>(global + kStarMapLock);
	if(!lock.tryLockForRead())
		return false;
	map = Collect(*reinterpret_cast<const AuStarMapData*>(global + kStarMap), sector->Id(), at, view);
	lock.unlock();
	return true;
}

// ------------------------------------------------------------------ the drawing
// All in the thread that draws the scene.

struct Shown
{
	live::Display display;
	GLuint texture = 0;
	QString key;
};

struct Ship
{
	quint32 id = 0, design = 0;
	double searched = 0, read = 0;
	live::State state;
	live::Map map, sensors;
	bool whole = false, atSensors = false;
	Fight fight;
	QList<live::Status> status;
	std::shared_ptr<live::BlueprintMaker> maker;		// While the shape is being made.
	std::shared_ptr<const live::Blueprint> shape;
	bool copied = false;
	Frame frame;
	double scan = 0, watch = 0, look = 0;		// When next.
	int inside = -1, reach = 32000;
	QList<Shown> shown;
	QList<live::Display> views;		// The viewscreens (viewscreen.h).
};

Ship g_ship;		// The one the player is aboard.
const QOpenGLContext* g_context = 0;
GLuint g_array = 0, g_buffer = 0;
GLuint g_mapProgram = 0, g_mapArray = 0, g_mapBuffer = 0;
bool g_mapFailed = false;
struct Lettering
{
	live::Atlas atlas;
	Shown shown;		// Its texture.
};
Lettering g_starAtlas, g_sensorAtlas, g_damageAtlas;
int g_checks = 5;		// The first draws are checked for OpenGL errors.

void Forget(AuOpenGLFunctions& gl)
{
	for(const Shown& s : g_ship.shown)
		if(s.texture)
			gl.glDeleteTextures(1, &s.texture);
	g_ship = Ship();
}

void Upload(AuOpenGLFunctions& gl, Shown& s, const QImage& picture)
{
	// Upside down: OpenGL's first line is the lowest.
	const QImage image = picture.mirrored();
	GLint texture, unpackBuffer, alignment, length, rows, pixels;
	gl.glGetIntegerv(GL_TEXTURE_BINDING_2D, &texture);
	gl.glGetIntegerv(GL_PIXEL_UNPACK_BUFFER_BINDING, &unpackBuffer);
	gl.glGetIntegerv(GL_UNPACK_ALIGNMENT, &alignment);
	gl.glGetIntegerv(GL_UNPACK_ROW_LENGTH, &length);
	gl.glGetIntegerv(GL_UNPACK_SKIP_ROWS, &rows);
	gl.glGetIntegerv(GL_UNPACK_SKIP_PIXELS, &pixels);
	gl.glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);
	gl.glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
	gl.glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
	gl.glPixelStorei(GL_UNPACK_SKIP_ROWS, 0);
	gl.glPixelStorei(GL_UNPACK_SKIP_PIXELS, 0);
	if(!s.texture)
	{
		gl.glGenTextures(1, &s.texture);
		gl.glBindTexture(GL_TEXTURE_2D, s.texture);
		gl.glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
		gl.glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
		gl.glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
		gl.glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
		gl.glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, image.width(), image.height(), 0, GL_RGBA, GL_UNSIGNED_BYTE, image.constBits());
	}
	else
	{
		gl.glBindTexture(GL_TEXTURE_2D, s.texture);
		gl.glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, image.width(), image.height(), GL_RGBA, GL_UNSIGNED_BYTE, image.constBits());
	}
	gl.glGenerateMipmap(GL_TEXTURE_2D);
	gl.glBindTexture(GL_TEXTURE_2D, texture);
	gl.glBindBuffer(GL_PIXEL_UNPACK_BUFFER, unpackBuffer);
	gl.glPixelStorei(GL_UNPACK_ALIGNMENT, alignment);
	gl.glPixelStorei(GL_UNPACK_ROW_LENGTH, length);
	gl.glPixelStorei(GL_UNPACK_SKIP_ROWS, rows);
	gl.glPixelStorei(GL_UNPACK_SKIP_PIXELS, pixels);
}

void Switch(AuOpenGLFunctions& gl, GLenum what, bool on)
{
	if(on)
		gl.glEnable(what);
	else
		gl.glDisable(what);
}

// The OpenGL state that the drawing changes; put back at the end.
struct Kept
{
	AuOpenGLFunctions& gl;
	bool blend, cull, offset, depth;
	GLint srcRgb, dstRgb, srcA, dstA, depthFunc, front, cullMode, array, arrayBuffer, program, unit, texture;
	GLfloat factor, units;
	GLboolean depthMask;

	explicit Kept(AuOpenGLFunctions& f) : gl(f)
	{
		blend = gl.glIsEnabled(GL_BLEND);
		cull = gl.glIsEnabled(GL_CULL_FACE);
		offset = gl.glIsEnabled(GL_POLYGON_OFFSET_FILL);
		depth = gl.glIsEnabled(GL_DEPTH_TEST);
		gl.glGetIntegerv(GL_BLEND_SRC_RGB, &srcRgb);
		gl.glGetIntegerv(GL_BLEND_DST_RGB, &dstRgb);
		gl.glGetIntegerv(GL_BLEND_SRC_ALPHA, &srcA);
		gl.glGetIntegerv(GL_BLEND_DST_ALPHA, &dstA);
		gl.glGetIntegerv(GL_DEPTH_FUNC, &depthFunc);
		gl.glGetIntegerv(GL_FRONT_FACE, &front);
		gl.glGetIntegerv(GL_CULL_FACE_MODE, &cullMode);
		gl.glGetIntegerv(GL_VERTEX_ARRAY_BINDING, &array);
		gl.glGetIntegerv(GL_ARRAY_BUFFER_BINDING, &arrayBuffer);
		gl.glGetIntegerv(GL_CURRENT_PROGRAM, &program);
		gl.glGetIntegerv(GL_ACTIVE_TEXTURE, &unit);
		gl.glGetFloatv(GL_POLYGON_OFFSET_FACTOR, &factor);
		gl.glGetFloatv(GL_POLYGON_OFFSET_UNITS, &units);
		gl.glGetBooleanv(GL_DEPTH_WRITEMASK, &depthMask);
		gl.glActiveTexture(GL_TEXTURE0);
		gl.glGetIntegerv(GL_TEXTURE_BINDING_2D, &texture);
	}

	~Kept()
	{
		gl.glBindVertexArray(array);
		gl.glBindBuffer(GL_ARRAY_BUFFER, arrayBuffer);
		gl.glFrontFace(front);
		gl.glCullFace(cullMode);
		Switch(gl, GL_CULL_FACE, cull);
		gl.glPolygonOffset(factor, units);
		Switch(gl, GL_POLYGON_OFFSET_FILL, offset);
		gl.glBlendFuncSeparate(srcRgb, dstRgb, srcA, dstA);
		Switch(gl, GL_BLEND, blend);
		gl.glDepthMask(depthMask);
		gl.glDepthFunc(depthFunc);
		Switch(gl, GL_DEPTH_TEST, depth);
		gl.glUseProgram(program);
		gl.glActiveTexture(GL_TEXTURE0);
		gl.glBindTexture(GL_TEXTURE_2D, texture);
		gl.glActiveTexture(unit);
	}
};

// The panels, with the game's own shader for textures. Leaves the OpenGL state as it was.
void DrawPanels(AuOpenGLFunctions& gl, AuGLSLTexture& shader, const AuMatrix4x4& pmv, const QList<Shown>& shown)
{
	const Kept kept(gl);
	if(!g_array)
	{
		gl.glGenVertexArrays(1, &g_array);
		gl.glGenBuffers(1, &g_buffer);
		gl.glBindVertexArray(g_array);
		gl.glBindBuffer(GL_ARRAY_BUFFER, g_buffer);
		gl.glEnableVertexAttribArray(0);		// 'position' and 'texCoord', as AuGLSLTexture::Build binds them.
		gl.glEnableVertexAttribArray(1);
		gl.glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 5 * sizeof(GLfloat), 0);
		gl.glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 5 * sizeof(GLfloat), reinterpret_cast<const void*>(3 * sizeof(GLfloat)));
	}
	QVector<GLfloat> vertices;
	QVector<GLuint> textures;
	const auto add = [&](const AuPoint& p, float u, float v) { vertices << float(p.x) << float(p.y) << float(p.z) << u << v; };
	for(const Shown& s : shown)
	{
		if(!s.texture)
			continue;
		const live::Display& d = s.display;
		const AuPoint out = d.normal * kInFrontFeet;
		// Clockwise for the reader, as the game's own.
		add(d.ll + out, 0, 0); add(d.ul + out, 0, 1); add(d.ur + out, 1, 1);
		add(d.ur + out, 1, 1); add(d.lr + out, 1, 0); add(d.ll + out, 0, 0);
		textures << s.texture;
	}
	shader.Select();
	GLint current = 0;
	gl.glGetIntegerv(GL_CURRENT_PROGRAM, &current);
	GLfloat matrix[16];
	for(int i = 0; i < 16; i++)
		matrix[i] = pmv.GLMatrix()[i];
	gl.glUniformMatrix4fv(gl.glGetUniformLocation(current, "pmv"), 1, GL_FALSE, matrix);
	g_cloakObject(&shader, pmv);
	shader.SetColor(1, 1, 1, 1);
	gl.glEnable(GL_DEPTH_TEST);
	gl.glDepthFunc(GL_LEQUAL);
	gl.glDepthMask(GL_TRUE);
	gl.glEnable(GL_BLEND);
	gl.glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
	gl.glEnable(GL_POLYGON_OFFSET_FILL);
	gl.glPolygonOffset(-2, -2);
	gl.glEnable(GL_CULL_FACE);
	gl.glCullFace(GL_BACK);
	gl.glFrontFace(GL_CW);
	gl.glBindVertexArray(g_array);
	gl.glBindBuffer(GL_ARRAY_BUFFER, g_buffer);
	gl.glBufferData(GL_ARRAY_BUFFER, vertices.size() * sizeof(GLfloat), vertices.constData(), GL_STREAM_DRAW);
	for(int i = 0; i < textures.size(); i++)
	{
		shader.SetTexture(textures[i]);
		gl.glDrawArrays(GL_TRIANGLES, i * 6, 6);
	}

	shader.Deselect();
}

#include "viewscreen.h"

bool IsHologram(const Shown& s) { return live::Holograms().contains(s.display.kind); }

// A shader of the hook's own: the game's have one colour for all.
bool MapProgram(AuOpenGLFunctions& gl)
{
	if(g_mapProgram || g_mapFailed)
		return g_mapProgram;
	static const char* const vertex = "#version 150 core\n"
			"in vec3 position; in vec2 texCoord; in vec4 color; uniform mat4 pmv; out vec2 uv; out vec4 tint;\n"
			"void main() { gl_Position = pmv * vec4(position, 1.0); uv = texCoord; tint = color; }\n";
	// Twice: first soft dark edges, seen only on light walls, then the light itself over all of them.
	static const char* const fragment = "#version 150 core\n"
			"in vec2 uv; in vec4 tint; uniform sampler2D tex; uniform bool edges; out vec4 fragColor;\n"
			"void main() { vec4 t = texture(tex, uv); float a = t.a * tint.a;\n"
			"fragColor = edges ? vec4(0.0, 0.0, 0.0, t.r * tint.a * 0.8) : vec4(tint.rgb * a, a * 0.8); }\n";
	const GLuint program = gl.glCreateProgram();
	for(const GLenum kind : { GL_VERTEX_SHADER, GL_FRAGMENT_SHADER })
	{
		const GLuint part = gl.glCreateShader(kind);
		gl.glShaderSource(part, 1, kind == GL_VERTEX_SHADER ? &vertex : &fragment, 0);
		gl.glCompileShader(part);
		gl.glAttachShader(program, part);
		gl.glDeleteShader(part);
	}
	gl.glBindAttribLocation(program, 0, "position");
	gl.glBindAttribLocation(program, 1, "texCoord");
	gl.glBindAttribLocation(program, 2, "color");
	gl.glBindFragDataLocation(program, 0, "fragColor");
	gl.glLinkProgram(program);
	GLint linked = 0;
	gl.glGetProgramiv(program, GL_LINK_STATUS, &linked);
	if(!linked)
	{
		char why[500] = "";
		gl.glGetProgramInfoLog(program, sizeof why, 0, why);
		Log("no star map: its shader does not link: %s", why);
		gl.glDeleteProgram(program);
		g_mapFailed = true;
		return false;
	}
	g_mapProgram = program;
	gl.glGenVertexArrays(1, &g_mapArray);
	gl.glGenBuffers(1, &g_mapBuffer);
	gl.glBindVertexArray(g_mapArray);
	gl.glBindBuffer(GL_ARRAY_BUFFER, g_mapBuffer);
	const int sizes[] = { 3, 2, 4 }, offsets[] = { 0, 3, 5 };
	for(int i = 0; i < 3; i++)
	{
		gl.glEnableVertexAttribArray(i);
		gl.glVertexAttribPointer(i, sizes[i], GL_FLOAT, GL_FALSE, sizeof(live::Vertex), reinterpret_cast<const void*>(offsets[i] * sizeof(GLfloat)));
	}
	return true;
}

// The star map over a level plane.
void DrawMap(AuOpenGLFunctions& gl, const AuMatrix4x4& pmv, const live::Display& d, const live::Map& map, const QStringList& names,
		Lettering& letters, double seconds)
{
	const Kept kept(gl);
	if(!MapProgram(gl))
		return;
	if(!letters.shown.texture || names.join('\n') != letters.atlas.key)
	{
		letters.atlas = live::MakeAtlas(names);
		Upload(gl, letters.shown, letters.atlas.image.mirrored());		// Its first line stays first.
	}
	const double radius = qMin(d.width, d.height) / 2, floor = radius + kAboveFeet, source = qMax(floor, d.lift);
	const AuPoint middle = (d.ll + d.ur) * .5 + AuPoint(0, 0, source);
	// With the hologram's middle at 0, in double: the ship's design may be large.
	double m[16];
	for(int i = 0; i < 16; i++)
		m[i] = pmv.GLMatrix()[i];
	for(int row = 0; row < 4; row++)
		m[12 + row] += m[row] * middle.x + m[4 + row] * middle.y + m[8 + row] * middle.z;
	const auto rowOf = [&m](int i) { return AuPoint(m[i], m[4 + i], m[8 + i]); };
	const AuPoint a = rowOf(0), b = rowOf(1), c = rowOf(3);
	// The eye: where x, y and w of the projection are all 0.
	const double det = a.Dot(b.Cross(c));
	if(std::fabs(det) < 1e-12)
		return;
	const AuPoint eye = (b.Cross(c) * m[12] + c.Cross(a) * m[13] + a.Cross(b) * m[15]) * (-1 / det);
	const auto vector = [](const AuPoint& p) { return QVector3D(float(p.x), float(p.y), float(p.z)); };
	const QVector<live::Vertex> vertices = live::Build(map, letters.atlas, live::LookOf(d.style, d.holo), float(radius), float(floor), float(source), vector(eye),
			vector(a).normalized(), vector(b).normalized(), seconds);

	GLfloat matrix[16];
	for(int i = 0; i < 16; i++)
		matrix[i] = GLfloat(m[i]);
	gl.glUseProgram(g_mapProgram);
	gl.glUniformMatrix4fv(gl.glGetUniformLocation(g_mapProgram, "pmv"), 1, GL_FALSE, matrix);
	gl.glUniform1i(gl.glGetUniformLocation(g_mapProgram, "tex"), 0);
	gl.glActiveTexture(GL_TEXTURE0);
	gl.glBindTexture(GL_TEXTURE_2D, letters.shown.texture);
	gl.glEnable(GL_DEPTH_TEST);
	gl.glDepthFunc(GL_LEQUAL);
	gl.glDepthMask(GL_FALSE);
	gl.glDisable(GL_CULL_FACE);
	gl.glDisable(GL_POLYGON_OFFSET_FILL);
	gl.glEnable(GL_BLEND);
	gl.glBlendFuncSeparate(GL_ONE, GL_ONE_MINUS_SRC_ALPHA, GL_ZERO, GL_ONE);
	gl.glBindVertexArray(g_mapArray);
	gl.glBindBuffer(GL_ARRAY_BUFFER, g_mapBuffer);
	gl.glBufferData(GL_ARRAY_BUFFER, vertices.size() * sizeof(live::Vertex), vertices.constData(), GL_STREAM_DRAW);
	const GLint edges = gl.glGetUniformLocation(g_mapProgram, "edges");
	for(int first = 1; first >= 0; first--)
	{
		gl.glUniform1i(edges, first);
		gl.glDrawArrays(GL_TRIANGLES, 0, vertices.size());
	}
}

void Search(const DaSc* ship, AuOpenGLFunctions& gl, double now)
{
	QList<live::Display> found;
	ship->m_DesignLock.lockForRead();
	const AuScDesign* design = g_lockDesign(ship);
	if(design)
		found = live::Find(design->Parts(), g_faces);
	g_unlockDesign(ship);
	ship->m_DesignLock.unlock();
	g_ship.searched = design ? now : now - kSearchSeconds + 1;		// Not loaded yet: again in a second.

	QList<Shown> shown;
	QList<live::Display> views;
	int left = 0;
	for(const live::Display& d : found)
	{
		if(d.problem.isEmpty() && d.kind == live::ViewKind())
		{
			views << d;
			continue;
		}
		if(!d.problem.isEmpty() || d.kind == live::MediaKind())
		{
			++left;
			continue;
		}
		Shown s;
		s.display = d;
		for(Shown& old : g_ship.shown)
			if(old.texture && old.display.part == d.part && old.display.kind == d.kind && old.display.style == d.style &&
					old.display.holo == d.holo)
			{
				s.texture = old.texture;
				s.key = old.key;
				old.texture = 0;
			}
		shown << s;
	}
	const bool nu = shown.size() != g_ship.shown.size() || views.size() != g_ship.views.size();
	if(views.size() != g_ship.views.size())
		g_view.seen = true;
	g_ship.views = views;
	for(const Shown& old : g_ship.shown)
		if(old.texture)
			gl.glDeleteTextures(1, &old.texture);
	g_ship.shown = shown;
	static quint32 told = 0;
	if(nu || (design && told != g_ship.id))
		Log("ship %u, design %u: %d live displays, %d viewscreens, %d left alone", g_ship.id, g_ship.design, shown.size(), views.size(), left);
	if(design)
		told = g_ship.id;
}

// Keeps up with the ship the player is aboard: its displays, its surroundings and its fights. Also when
// the inside isn't drawn or has no displays, so that the notes tell of it. False without OpenGL.
bool Follow(const DaSc* ship, const DaPerson* person, AuAtomRenderInfo& ari, double now)
{
	AuOpenGLFunctions& gl = *ari.re;
	const QOpenGLContext* context = QOpenGLContext::currentContext();
	if(!context)
		return false;
	if(context != g_context)
	{
		// Another context: what was made in the old one is gone with it.
		g_ship = Ship();
		g_array = g_buffer = g_mapProgram = g_mapArray = g_mapBuffer = g_starAtlas.shown.texture = g_sensorAtlas.shown.texture = g_damageAtlas.shown.texture = 0;
		g_mapFailed = false;
		g_view = Outside();
		g_context = context;
	}
	const quint32 id = ship->Id().GetID(), design = ship->DesignId();
	if(id != g_ship.id || design != g_ship.design)
	{
		Forget(gl);
		g_ship.id = id;
		g_ship.design = design;
	}
	if(!g_ship.searched || now - g_ship.searched > kSearchSeconds)
		Search(ship, gl, now);
	if(now >= g_ship.look)
	{
		g_ship.look = now + kRepaintSeconds;
		const bool sat = g_ship.atSensors;
		g_ship.atSensors = ReadSensors(ship, person, FlyingIds(g_ship.fight), g_ship.sensors, g_ship.frame);
		if(sat != g_ship.atSensors)
			Note(g_ship.atSensors ? "at the sensor station: %d contacts shown" : "away from the sensor station", g_ship.sensors.contacts.size());
		if(sat && !g_ship.atSensors)
			g_ship.scan = 0;
		const int inside = ship->m_InsideVisible && ship->m_IsAboard;
		if(inside != g_ship.inside)
		{
			g_ship.inside = inside;
			Note("aboard %u '%s', design '%s': its inside is %s, %d displays", g_ship.id, qPrintable(ship->Name()), qPrintable(ship->DesignName()),
					inside ? "drawn" : "not drawn", g_ship.shown.size());
		}
	}
	const bool scan = !g_ship.atSensors && now >= g_ship.scan;
	if(scan || now >= g_ship.watch)
	{
		const double began = Now();
		DaAtomList aboard, around;
		g_subatoms(ship, aboard);
		const DaAtom *parent = g_parent(ship), *system = ship->FindEnvironmentAtom();
		if(parent)
			g_subatoms(parent, around);
		if(system && system != parent)
			g_subatoms(system, around);
		Watch(g_ship.fight, ship, aboard, around, now);
		g_ship.status = Weapons(g_ship.fight, ship, now);
		// Never more than a hundredth of the time, also in a large city.
		g_ship.watch = now + qMax(kWatchSeconds, (Now() - began) * 100);
		if(scan)
		{
			const double from = Now();
			g_ship.frame = Frame();
			g_ship.frame.inverse = ship->EnvTransform().Inverse();
			g_ship.frame.scale = kNearbyFeet;
			g_ship.sensors = ScanNearby(ship, around, g_ship.frame, g_ship.fight, g_ship.reach);
			g_ship.scan = now + qMax(kRepaintSeconds, (Now() - from) * 100);
		}
	}
	return true;
}

QHash<quint16, quint32> BaysOf(const DaSc* ship)
{
	QHash<quint16, quint32> bays;
	ship->m_DesignLock.lockForRead();
	for(const quint16 id : ship->m_Design.WeaponBays().keys())
		bays.insert(id, live::BlueprintMaker::Key(SYS_Weapon, id));
	for(const quint16 id : ship->m_Design.FTLDrives().keys())
		bays.insert(id, live::BlueprintMaker::Key(SYS_FTLDrive, id));
	ship->m_DesignLock.unlock();
	return bays;
}

// A little of it in each frame, for the ship's damage displays.
void MakeShape(const DaSc* ship)
{
	if(!g_ship.maker)
	{
		g_ship.maker = std::make_shared<live::BlueprintMaker>();
		g_ship.maker->Bays(BaysOf(ship));
	}
	if(!g_ship.copied)
	{
		const AuScDesign* design = g_lockDesign(ship);
		if(design)
			g_ship.copied = g_ship.maker->Copy(design->Parts(), g_faces, g_systemOfPart, g_emitterOf, &Now, .001);
		g_unlockDesign(ship);
		return;
	}
	g_ship.shape = g_ship.maker->Finished();
	if(!g_ship.shape)
		return;
	g_ship.maker.reset();
	Note("the ship's plans: %d lines, %d systems with a place, %d rooms", g_ship.shape->edges.size(), g_ship.shape->places.size(), g_ship.shape->rooms.size());
}

void Draw(const DaSc* ship, const DaPerson* person, const AuMatrix4x4& projection, AuAtomRenderInfo& ari, const AuModelMatrixHash& rmod, double now)
{
	AuOpenGLFunctions& gl = *ari.re;
	if(g_ship.shown.isEmpty())
		return;
	bool damage = false;
	for(const Shown& s : g_ship.shown)
		damage = damage || s.display.kind.startsWith("damage");
	if(damage && !g_ship.shape)
		MakeShape(ship);
	if(!g_ship.read || now - g_ship.read > kRepaintSeconds)
	{
		g_ship.state = Read(ship);
		g_ship.read = now;
		if(damage)
			g_ship.state.damage = ReadDamage(ship, g_ship.shape);
	}
	QList<const live::Display*> nav, sens, harm;		// A ship can have several of each.
	for(const Shown& s : g_ship.shown)
	{
		if(s.display.kind == "navmap")
			nav << &s.display;
		if(s.display.kind == "sensmap")
			sens << &s.display;
		if(s.display.kind == "damagemap")
			harm << &s.display;
	}
	const double whole = WholeAt(now);
	if(!nav.isEmpty() && (g_ship.read == now || g_ship.whole != (whole > 0)))
	{
		g_ship.whole = whole > 0;
		ReadMap(ship, person, g_ship.whole, g_ship.map);
	}
	// At most one new picture in a frame.
	for(Shown& s : g_ship.shown)
	{
		if(IsHologram(s))
			continue;
		const QString key = live::Key(s.display.kind, g_ship.state);
		if(s.texture && key == s.key)
			continue;
		Upload(gl, s, live::Paint(s.display.kind, g_ship.state, live::LookOf(s.display.style, s.display.holo)));
		s.key = key;
		break;
	}
	if(g_checks > 0)
		for(int i = 0; i < 20 && gl.glGetError() != GL_NO_ERROR; i++) {}		// Not the hook's.
	const AuMatrix4x4 pmv = projection * rmod.Matrix(ship->Id());
	if(!harm.isEmpty())
	{
		live::Map map = DamageMap(g_ship.state.damage, g_ship.fight, now);
		const QStringList names = live::Names(map);
		for(const live::Display* d : harm)
			DrawMap(gl, pmv, *d, map, names, g_damageAtlas, now);
	}
	DrawPanels(gl, ari.re->GLSL().TextureShader(), pmv, g_ship.shown);
	// Without a pad for the sensors, the star map's show them to the player who sits there.
	const bool instead = sens.isEmpty() && g_ship.atSensors;
	const QList<const live::Display*> starAt = instead ? QList<const live::Display*>() : nav, sensorsAt = instead ? nav : sens;
	if(!starAt.isEmpty())
	{
		const live::Map& map = g_ship.map;
		const float closer = map.whole ? float(std::pow(map.parsecs / kNear, 1 - whole)) : 1.f;
		const live::Map seen = closer > 1.001f ? live::Closer(map, closer, map.ship * float(1 - whole)) : map;
		const QStringList names = live::Names(map);
		for(const live::Display* d : starAt)
			DrawMap(gl, pmv, *d, seen, names, g_starAtlas, now);
	}
	if(!sensorsAt.isEmpty())
	{
		live::Map map = g_ship.sensors;
		AddFight(map, g_ship.fight, g_ship.frame, now, g_ship.atSensors || ship->SensorsWorking(), g_ship.status);
		const QStringList names = live::Names(map);
		for(const live::Display* d : sensorsAt)
			DrawMap(gl, pmv, *d, map, names, g_sensorAtlas, now);
	}
	if(g_checks > 0)
	{
		--g_checks;
		const GLenum error = gl.glGetError();
		if(error != GL_NO_ERROR)
		{
			g_on = false;
			Log("off: OpenGL error 0x%x while drawing", error);
		}
		else if(!g_checks)
			Log("drawing works");
	}
}

// ------------------------------------------------ pictures and videos on buildings

struct Screen
{
	live::Display display;
	quint64 id = 0;
	GLuint texture = 0;
	int width = 0, height = 0;
	live::MediumPtr medium;			// What the texture is of.
	int index = -1;
	double read = 0;
	bool reading = false;
};

struct Building
{
	quint32 design = 0;
	int parts = -1;					// A design in the studio has no number yet, and changes.
	double searched = 0, seen = 0;
	QList<Screen> screens;
};

RenderLastBdFn g_renderLastBd = 0;
const AuBdDesign* (*g_lockBdDesign)(const DaBd*) = 0;
void (*g_unlockBdDesign)(const DaBd*) = 0;
QHash<quint32, Building> g_buildings;
const QOpenGLContext* g_mediaContext = 0;
GLuint g_mediaArray = 0, g_mediaBuffer = 0;
live::Shuffle g_shuffle;
bool g_mediaOn = false;
int g_mediaChecks = 200;

// How long a picture stays, from the hook launcher's settings; 0: no screens.
double PictureSeconds(double now)
{
	static double seconds = 10, looked = -100;
	static QDateTime changed;
	if(now - looked < 2)
		return seconds;
	looked = now;
	const QString path = QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + "/openshores-hook-launcher/settings.ini";
	const QDateTime at = QFileInfo(path).lastModified();
	if(changed.isValid() && at == changed)
		return seconds;
	changed = at.isValid() ? at : QDateTime::currentDateTime();
	seconds = qBound(0, QSettings(path, QSettings::IniFormat).value("options/live-displays/media-seconds", 10).toInt(), 600);
	return seconds;
}

void SearchBuilding(const DaBd* bd, quint32 id, Building& b, AuOpenGLFunctions& gl, double now)
{
	b.searched = now;
	const AuBdDesign* design = g_lockBdDesign(bd);
	QList<live::Display> found;
	const int count = design ? design->Parts().size() : 0;
	const bool nu = design && (design->Id() != b.design || count != b.parts);
	if(nu)
	{
		b.design = design->Id();
		b.parts = count;
		const AuScParts& parts = design->Parts();
		bool any = false;		// Most buildings have none, and thousands of parts.
		for(auto p = parts.constBegin(); p != parts.constEnd() && !any; ++p)
			any = p.value() && (p.value()->Type() == AuScPart::Part_Mesh || p.value()->Type() == AuScPart::Part_Hull) &&
					p.value()->GroupName().contains("#osd");
		if(any)
			found = live::Find(parts, g_faces);
	}
	g_unlockBdDesign(bd);
	if(!design)
		b.searched = now - kSearchSeconds + 2;		// Not loaded yet.
	if(!nu)
		return;
	for(const Screen& s : b.screens)
		if(s.texture)
			gl.glDeleteTextures(1, &s.texture);
	b.screens.clear();
	int left = 0;
	for(const live::Display& d : found)
	{
		if(d.kind != live::MediaKind())
			continue;
		if(!d.problem.isEmpty())
		{
			++left;
			continue;
		}
		Screen s;
		s.display = d;
		s.id = quint64(id) << 16 | d.part;
		b.screens << s;
	}
	if(!b.screens.isEmpty() || left)
		Log("building %u, design %u: %d screens for pictures and videos, %d left alone", id, b.design, b.screens.size(), left);
}

// Into the screen's texture; its proportions are its own.
void UploadPicture(AuOpenGLFunctions& gl, Screen& s, const QImage& picture)
{
	if(s.texture && (s.width != picture.width() || s.height != picture.height()))
	{
		gl.glDeleteTextures(1, &s.texture);
		s.texture = 0;
	}
	Shown to;
	to.texture = s.texture;
	Upload(gl, to, picture);
	if(!s.texture)
	{
		// Black around it.
		GLint texture;
		gl.glGetIntegerv(GL_TEXTURE_BINDING_2D, &texture);
		gl.glBindTexture(GL_TEXTURE_2D, to.texture);
		const GLfloat black[4] = { 0, 0, 0, 1 };
		gl.glTexParameterfv(GL_TEXTURE_2D, GL_TEXTURE_BORDER_COLOR, black);
		gl.glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_BORDER);
		gl.glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_BORDER);
		gl.glBindTexture(GL_TEXTURE_2D, texture);
	}
	s.texture = to.texture;
	s.width = picture.width();
	s.height = picture.height();
}

// 'model' brings the building before the eye, 'place' its points into its world.
int DrawScreens(AuOpenGLFunctions& gl, AuGLSLTexture& shader, const AuMatrix4x4& projection, const AuMatrix4x4& model, const AuMatrix4x4& place, quint32 world,
		QList<Screen>& screens, const QVector<live::MediumPtr>& media, double now, double seconds)
{
	static double burst = 0;
	static int uploads = 0;
	const AuMatrix4x4 pmv = projection * model;
	QVector<GLfloat> vertices;
	QVector<QPair<GLuint, bool>> quads;
	for(Screen& s : screens)
	{
		const live::Display& d = s.display;
		const AuPoint middle = (d.ll + d.ur) * .5, at = place.Project(middle);
		const live::Place where = { world, at.x, at.y, at.z, std::sqrt(d.width * d.width + d.height * d.height) / 2, d.width / d.height };
		const live::Shuffle::Showing& showing = g_shuffle.At(s.id, where, media, now, seconds);
		live::Decoded done;
		if(s.reading && live::Take(s.id, &done))
		{
			s.reading = false;
			if(done.medium == showing.medium)
			{
				if(!done.picture.isNull())
					UploadPicture(gl, s, done.picture);
				else if(s.texture)		// Damaged: black.
				{
					gl.glDeleteTextures(1, &s.texture);
					s.texture = 0;
				}
				s.medium = done.medium;
				s.index = done.index;
				uploads++;
			}
		}
		if(!showing.medium)
			continue;		// Its own still picture stays.
		const AuPoint eye = model.Project(middle);
		const double distance = std::sqrt(eye.Dot(eye));
		if(eye.z > where.radius || distance > 200 * d.width + 200)		// Behind the player, or a dot.
			continue;
		const double played = now - showing.since;
		const int index = showing.medium->PictureAt(played);
		const bool nu = s.medium != showing.medium;
		if(now - burst > .008)
		{
			burst = now;
			uploads = 0;
		}
		// From far away one in a second is enough; never more than a few in a frame.
		if(!s.reading && (nu || index != s.index) && (nu || distance < 60 * d.width || now - s.read > 1) && uploads < 4 && live::Decode(s.id, showing.medium, index))
		{
			s.reading = true;
			s.read = now;
		}
		if(!s.texture)
			continue;
		const AuPoint out = d.normal * kInFrontFeet;
		// All of the picture on the screen, with what is left over at two sides.
		const double wide = d.width / d.height * s.height / s.width;
		const float u = float(qMax(1., wide) - 1) / 2, v = float(qMax(1., 1 / wide) - 1) / 2;
		const auto add = [&](const AuPoint& p, float x, float y) { vertices << float(p.x) << float(p.y) << float(p.z) << x << y; };
		add(d.ll + out, -u, -v); add(d.ul + out, -u, 1 + v); add(d.ur + out, 1 + u, 1 + v);
		add(d.ur + out, 1 + u, 1 + v); add(d.lr + out, 1 + u, -v); add(d.ll + out, -u, -v);
		quads << qMakePair(s.texture, nu);
	}
	if(quads.isEmpty())
		return 0;
	const Kept kept(gl);
	if(!g_mediaArray)
	{
		gl.glGenVertexArrays(1, &g_mediaArray);
		gl.glGenBuffers(1, &g_mediaBuffer);
		gl.glBindVertexArray(g_mediaArray);
		gl.glBindBuffer(GL_ARRAY_BUFFER, g_mediaBuffer);
		gl.glEnableVertexAttribArray(0);
		gl.glEnableVertexAttribArray(1);
		gl.glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 5 * sizeof(GLfloat), 0);
		gl.glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 5 * sizeof(GLfloat), reinterpret_cast<const void*>(3 * sizeof(GLfloat)));
	}
	shader.Select();
	GLint current = 0;
	gl.glGetIntegerv(GL_CURRENT_PROGRAM, &current);
	GLfloat matrix[16];
	for(int i = 0; i < 16; i++)
		matrix[i] = pmv.GLMatrix()[i];
	gl.glUniformMatrix4fv(gl.glGetUniformLocation(current, "pmv"), 1, GL_FALSE, matrix);
	g_cloakObject(&shader, pmv);
	gl.glEnable(GL_DEPTH_TEST);
	gl.glDepthFunc(GL_LEQUAL);
	gl.glDepthMask(GL_TRUE);
	gl.glDisable(GL_BLEND);
	gl.glEnable(GL_POLYGON_OFFSET_FILL);
	gl.glPolygonOffset(-2, -2);
	gl.glEnable(GL_CULL_FACE);
	gl.glCullFace(GL_BACK);
	gl.glFrontFace(GL_CW);
	gl.glBindVertexArray(g_mediaArray);
	gl.glBindBuffer(GL_ARRAY_BUFFER, g_mediaBuffer);
	gl.glBufferData(GL_ARRAY_BUFFER, vertices.size() * sizeof(GLfloat), vertices.constData(), GL_STREAM_DRAW);
	for(int i = 0; i < quads.size(); i++)
	{
		const float light = quads[i].second ? 0 : 1;		// The next one isn't read yet: black for a moment.
		shader.SetColor(light, light, light, 1);
		shader.SetTexture(quads[i].first);
		gl.glDrawArrays(GL_TRIANGLES, i * 6, 6);
	}
	shader.SetColor(1, 1, 1, 1);
	shader.Deselect();
	return quads.size();
}

void SeeBuilding(const DaBd* bd, const DaPerson* player, double now);
typedef void (*AnimateFn)(DaPerson*, AuAtomRenderInfo&, const DaPerson*, const AuElapsedTimer&);
AnimateFn g_animate = 0;

void DrawBuilding(const DaBd* bd, const AuMatrix4x4& projection, AuAtomRenderInfo& ari, const AuModelMatrixHash& rmod)
{
	const double now = Now(), seconds = PictureSeconds(now);
	const QOpenGLContext* context = QOpenGLContext::currentContext();
	if(!context || seconds <= 0)
		return;
	const QVector<live::MediumPtr>& media = live::Media(now);
	if(media.isEmpty())
		return;
	AuOpenGLFunctions& gl = *ari.re;
	if(context != g_mediaContext)
	{
		g_buildings.clear();
		g_mediaArray = g_mediaBuffer = 0;
		g_mediaContext = context;
	}
	static double tidied = 0;
	if(now - tidied > 20)
	{
		// Textures of what hasn't been in sight for a while.
		tidied = now;
		for(auto b = g_buildings.begin(); b != g_buildings.end();)
		{
			if(now - b->seen < 60)
			{
				++b;
				continue;
			}
			for(const Screen& s : b->screens)
				if(s.texture)
					gl.glDeleteTextures(1, &s.texture);
			b = g_buildings.erase(b);
		}
	}
	const quint32 id = bd->Id().GetID();
	Building& b = g_buildings[id];
	b.seen = now;
	static double until = 0;		// Looking takes at most a tenth of the time.
	if((!b.searched || now - b.searched > kSearchSeconds) && now >= until)
	{
		SearchBuilding(bd, id, b, gl, now);
		until = Now() + (Now() - now) * 10;
	}
	if(b.screens.isEmpty())
		return;
	if(g_mediaChecks > 0)
		for(int i = 0; i < 20 && gl.glGetError() != GL_NO_ERROR; i++) {}		// Not the hook's.
	const int drawn = DrawScreens(gl, ari.re->GLSL().TextureShader(), projection, rmod.Matrix(bd->Id()), bd->Transform(), bd->ParentId().GetID(), b.screens, media, now, seconds);
	if(g_mediaChecks > 0 && drawn)
	{
		--g_mediaChecks;
		const GLenum error = gl.glGetError();
		if(error != GL_NO_ERROR)
		{
			g_mediaOn = false;
			Log("no more pictures on buildings: OpenGL error 0x%x while drawing", error);
		}
		else if(!g_mediaChecks)
			Log("pictures on buildings: drawing works, %d in the list", media.size());
	}
}

void RenderLastBd(DaBd* self, const AuMatrix4x4& projection, AuAtomRenderInfo& ari, AuModelMatrixHash& rmod, const DaPerson* sceneAtom,
		DaAtomList& a, DaAtomList& b, DaAtomList& c, DaAtomList& d, DaAtomList& e, DaAtomList& f)
{
	g_renderLastBd(self, projection, ari, rmod, sceneAtom, a, b, c, d, e, f);
	if(g_mediaOn && sceneAtom && !self->m_pConstruct)
		DrawBuilding(self, projection, ari, rmod);
	if(g_animate && sceneAtom)
		SeeBuilding(self, sceneAtom, Now());
}

// ---------------------------------------------------------------- the announcer

// Which voice, from the hook launcher's settings; looked at now and then, so that it can be changed during a game.
live::Voice ChosenVoice(double now)
{
	static live::Voice voice;
	static double looked = -100;
	static QDateTime changed;
	if(now - looked < 2)
		return voice;
	looked = now;
	const QString path = QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + "/openshores-hook-launcher/settings.ini";
	const QDateTime at = QFileInfo(path).lastModified();
	if(changed.isValid() && at == changed)
		return voice;
	changed = at.isValid() ? at : QDateTime::currentDateTime();
	const QSettings settings(path, QSettings::IniFormat);
	voice.name = settings.value("options/live-displays/announcer", "tactical").toString();
	voice.folder.clear();
	if(voice.name.startsWith("pack:"))
		voice.folder = settings.value("options/live-displays/voice-packs", QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation)
				+ "/openshores-hook-launcher/voices").toString() + "/" + voice.name.mid(5);
	voice.volume = float(qBound(0, settings.value("options/live-displays/announcer-volume", 80).toInt(), 100)) / 100;
	return voice;
}

double ShieldsLeft(const live::State& s)
{
	double sum = 0;
	for(const double v : s.shield)
		sum += v;
	return qBound(0., sum / (s.shieldUnits * 6), 1.);
}

// ---------------------------------------------------------------- the music

QString g_mood;						// Aboard a ship, and when that was.
double g_moodAt = -100, g_cityAt = -100;
decltype(g_vesselType) g_worldType = 0, g_bdType = 0;

// In the music's own thread.
live::MusicSettings MusicChosen()
{
	const QSettings settings(QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + "/openshores-hook-launcher/settings.ini", QSettings::IniFormat);
	live::MusicSettings m;
	m.folder = settings.value("options/live-displays/music-folder", QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + "/openshores-hook-launcher/music").toString();
	m.volume = float(qBound(0, settings.value("options/live-displays/music", 40).toInt(), 100)) / 100;
	return m;
}

// Buildings that are drawn near the player make a city.
void SeeBuilding(const DaBd* bd, const DaPerson* player, double now)
{
	static QHash<quint32, double> seen;
	const quint32 id = bd->Id().GetID();
	if(now - seen.value(id, -100) < .5)
		return;
	const AuPoint away = bd->Transform().Translation() - player->Transform().Translation();
	if(bd->ParentId() == player->ParentId() && away.Dot(away) > 1500. * 1500)
		return;
	seen[id] = now;
	int near = 0;
	for(auto s = seen.begin(); s != seen.end();)
		if(now - *s > 3)
			s = seen.erase(s);
		else
		{
			near++;
			++s;
		}
	if(near >= 3)
		g_cityAt = now;
}

// Where the player is: from what they are in, and what that is in.
QString Where(const DaPerson* player, double now)
{
	const DaAtom* at = g_parent(player);
	for(int i = 0; at && i < 5; i++, at = g_parent(at))
	{
		if(g_dynamicCast(at, g_atomType, g_vesselType, 0))
			return now - g_moodAt < 3 ? g_mood : QString("ship");
		if(g_dynamicCast(at, g_atomType, g_bdType, 0))
			return "city";
		if(g_dynamicCast(at, g_atomType, g_worldType, 0))
			return now - g_cityAt < 5 ? "city" : "planet";
	}
	return QString();
}

// Each frame, also for the player themselves.
void Animate(DaPerson* self, AuAtomRenderInfo& ari, const DaPerson* sceneAtom, const AuElapsedTimer& lastAnim)
{
	g_animate(self, ari, sceneAtom, lastAnim);
	if(self != sceneAtom)
		return;
	static double looked = 0;
	static QString told = "?";
	const double now = Now();
	if(now - looked < .2)
		return;
	looked = now;
	const QString where = Where(self, now);
	if(where != told)
	{
		told = where;
		Note("music: the player is here: %s", qPrintable(where.isEmpty() ? QString("elsewhere") : where));
	}
	live::Situation(where, &MusicChosen, &Log);
}

void Announce(const DaSc* ship, double now)
{
	static live::Announcer announcer;
	static live::Mood mood;
	static double looked = 0;
	static QString heard = "off";
	const live::Voice voice = ChosenVoice(now);
	QStringList lines;
	if(voice.name != heard)
	{
		Log("the announcer: %s", qPrintable(voice.name));
		heard = voice.name;
		lines << "online";
	}
	if((voice.name != "off" || g_animate) && now - looked >= kRepaintSeconds)
	{
		looked = now;
		live::State s = Read(ship);
		s.damage = ReadDamage(ship, std::shared_ptr<const live::Blueprint>());
		live::Scene scene;
		scene.ship = ship->Id().GetID();
		scene.known = ship->DesignId() && s.damage.systems;
		const Fight& fight = g_ship.fight;
		scene.hit = now - fight.hit < kWordSeconds;
		scene.weapons = now - fight.weapons < kWordSeconds;
		scene.turrets = now - fight.turrets < kWordSeconds;
		for(const Fight::Flying& f : fight.flying)
			scene.missile = scene.missile || f.incoming;
		for(const live::Contact& c : g_ship.sensors.contacts)
			scene.hostiles += c.kind == live::Contact::Ship && c.stance == live::Contact::Enemy;
		if(s.shieldUnits > 0)
			scene.shields = ShieldsLeft(s);
		g_mood = mood.Look(scene, s, now);
		g_moodAt = now;
		if(voice.name != "off")
			lines << announcer.Look(scene, s, now);
		for(const QString& l : lines)
			Note("said: %s", qPrintable(l));
	}
	live::Speak(voice, lines, now, &Log);
	if(live::Speaking())
		live::Hush();
}

void RenderLast(DaSc* self, const AuMatrix4x4& projection, AuAtomRenderInfo& ari, AuModelMatrixHash& rmod, const DaPerson* sceneAtom,
		DaAtomList& a, DaAtomList& b, DaAtomList& c, DaAtomList& d, DaAtomList& e, DaAtomList& f)
{
	g_renderLast(self, projection, ari, rmod, sceneAtom, a, b, c, d, e, f);
	if(g_outside)
		return;		// The extra picture for the viewscreens: not twice.
	// Only what the player's own ship shows aboard. Inside another ship that one is not drawn by this.
	if(!g_on || !sceneAtom || sceneAtom->ParentId() != self->Id())
		return;
	const double now = Now();
	const bool followed = Follow(self, sceneAtom, ari, now);
	if(followed && self->m_InsideVisible && self->m_IsAboard)
	{
		if(g_viewsOn && !g_ship.views.isEmpty())
			DrawViews(*ari.re, projection * rmod.Matrix(self->Id()), g_ship.views);
		Draw(self, sceneAtom, projection, ari, rmod, now);
	}
	if(followed)
		Announce(self, now);
}

// ------------------------------------------------------------- into the client

struct Client
{
	uintptr_t base = 0;
	std::string buildId;
};

#ifdef _WIN32
void ThisClient(Client& c) { c.base = ClientBase(c.buildId); }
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

void ThisClient(Client& c) { dl_iterate_phdr(FindMain, &c); }
#endif

struct Symbol { const char* name; void* to; uintptr_t at; };

bool FindSymbols(uintptr_t base, Symbol* wanted, int count)
{
#ifdef _WIN32
	const std::unordered_map<std::string, uintptr_t>& all = ClientSymbols(base);
	for(int w = 0; w < count; w++)
		if(all.count(wanted[w].name))
			wanted[w].at = all.find(wanted[w].name)->second;
#else
	const int fd = open("/proc/self/exe", O_RDONLY | O_CLOEXEC);
	struct stat st;
	if(fd < 0)
		return false;
	void* map = fstat(fd, &st) == 0 ? mmap(0, st.st_size, PROT_READ, MAP_PRIVATE, fd, 0) : MAP_FAILED;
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
			for(int w = 0; w < count; w++)
				if(sym[k].st_value && !strcmp(names + sym[k].st_name, wanted[w].name))
					wanted[w].at = base + sym[k].st_value;
	}
	munmap(map, st.st_size);
#endif
	for(int w = 0; w < count; w++)
		if(!wanted[w].at)
		{
			Log("off: the client has no %s", wanted[w].name);
			return false;
		}
	return true;
}

// The place of a virtual function in its table, from the headers.
template<class F> size_t SlotOf(F function)
{
	uintptr_t v[2] = { 0, 0 };
	static_assert(sizeof function == sizeof v, "not a member function");
	memcpy(v, &function, sizeof v);
	return (v[0] - 1) / sizeof(uintptr_t);
}

// Code of the hook launcher's other hook, which goes on to what was there before.
bool OfHook(uintptr_t at)
{
	Dl_info info;
	return dladdr(reinterpret_cast<void*>(at), &info) && info.dli_fname && strstr(info.dli_fname, "civilian-traffic");
}

bool Replace(uintptr_t* slot, uintptr_t with)
{
	const uintptr_t page = sysconf(_SC_PAGESIZE), from = uintptr_t(slot) & ~(page - 1);
	const size_t length = uintptr_t(slot + 1) - from;
	if(mprotect(reinterpret_cast<void*>(from), length, PROT_READ | PROT_WRITE) != 0)
		return false;
	*slot = with;
	mprotect(reinterpret_cast<void*>(from), length, PROT_READ);
	return true;
}

void Install()
{
	Client c;
	ThisClient(c);
	if(c.buildId != kBuildId)
	{
		Log("off: this client build is not known (build id %s)", c.buildId.c_str());
		return;
	}
	static_assert(sizeof(DaSc) == kShipSize, "these headers aren't the client's");
	uintptr_t vtable = 0, original = 0, bdTable = 0, bdOriginal = 0, bdDesignTable = 0, bdParts = 0;
	uintptr_t personTable = 0, animate = 0, systemTable = 0, environment = 0, object = 0, arenaTable = 0, arena = 0;
	uintptr_t scan = 0, transform = 0, range = 0, radius = 0, working = 0;
	Symbol s[] = {
		{ "_ZTV4DaSc", &vtable, 0 },
		{ "_ZN4DaSc10RenderLastERK11AuMatrix4x4R16AuAtomRenderInfoR17AuModelMatrixHashPK8DaPersonR10DaAtomListSB_SB_SB_SB_SB_", &original, 0 },
		{ "_ZNK4DaSc10LockDesignEv", &g_lockDesign, 0 },
		{ "_ZNK4DaSc12UnlockDesignEv", &g_unlockDesign, 0 },
		{ "_ZTV13DaSolarSystem", &systemTable, 0 },
		{ "_ZN13DaSolarSystem17RenderEnvironmentERK11AuMatrix4x4S2_S2_R16AuAtomRenderInfoP8DaPerson", &environment, 0 },
		{ "_ZTV7DaArena", &arenaTable, 0 },
		{ "_ZN7DaArena17RenderEnvironmentERK11AuMatrix4x4S2_S2_R16AuAtomRenderInfoP8DaPerson", &arena, 0 },
		{ "_ZN4DaSc23RenderEnvironmentObjectERK11AuMatrix4x4R16AuAtomRenderInfoR17AuModelMatrixHashPK8DaPersonR15AuRenderLastMap10RENDERPASSR10DaAtomListSE_SE_SE_SE_SE_", &object, 0 },
		{ "_ZTV4DaBd", &bdTable, 0 },
		{ "_ZN4DaBd10RenderLastERK11AuMatrix4x4R16AuAtomRenderInfoR17AuModelMatrixHashPK8DaPersonR10DaAtomListSB_SB_SB_SB_SB_", &bdOriginal, 0 },
		{ "_ZTV10AuBdDesign", &bdDesignTable, 0 },
		{ "_ZNK10AuBdDesign5PartsEv", &bdParts, 0 },
		{ "_ZNK4DaBd10LockDesignEv", &g_lockBdDesign, 0 },
		{ "_ZNK4DaBd12UnlockDesignEv", &g_unlockBdDesign, 0 },
		{ "_ZNK8DaVessel14AlertConditionEv", &g_alert, 0 },
		{ "_ZNK8DaVessel17WorstSystemDamageEv", &g_worstDamage, 0 },
		{ "_ZNK8DaVessel11FuelPercentEv", &g_fuelPercent, 0 },
		{ "_ZNK8DaVessel18ShieldUnitsWorkingEv", &g_shieldUnitsWorking, 0 },
		{ "_ZNK8DaVessel17PowerPlantWorkingEv", &g_powerPlantWorking, 0 },
		{ "_ZNK6DaAtom17FlightInstrumentsERK7AuPointiRdS3_S3_S3_S3_S3_S3_S3_S3_S3_", &g_flight, 0 },
		{ "_ZNK6DaAtom6ParentEv", &g_parent, 0 },
		{ "_ZNK13AuGLSLProgram22SendContentCloakObjectERK11AuMatrix4x4", &g_cloakObject, 0 },
		{ "_ZNK17AuShipSystemArray12SystemModuleE6SYSTEM", &g_systemModule, 0 },
		{ "_ZNK17AuShipSystemArray19GetPowerConsumptionE6SYSTEM", &g_powerConsumption, 0 },
		{ "_ZN13AuGLSLProgram8DeselectEv", &g_deselect, 0 },
		{ "_ZN8DaGalaxy6RadiusEN5AuDef6GALAXYE", &g_galaxyRadius, 0 },
		{ "_ZN8DaGalaxy10CoreRadiusEN5AuDef6GALAXYE", &g_galaxyCore, 0 },
		{ "_ZN11AuMatrix4x414IdentityMatrixEv", &g_identity, 0 },
		{ "_ZN12AuScFaceListC1Ev", &g_faces.construct, 0 },
		{ "_ZN12AuScFaceList5ClearEv", &g_faces.clear, 0 },
		{ "gp_AuGlobal", &g_global, 0 },
		{ "_ZTV14AuClientGlobal", &g_clientGlobalTable, 0 },
		{ "_ZTI9DpStation", &g_stationType, 0 },
		{ "_ZTI12DpStationNav", &g_navType, 0 },
		{ "_ZTI15DpStationSensor", &g_sensorType, 0 },
		{ "_ZN12AuSensorBlip15FormatBigNumberEd", &g_distance, 0 },
		{ "_ZNK6DaAtom18ListNormalSubatomsER10DaAtomList", &g_subatoms, 0 },
		{ "_ZNK4DaSc11SensorRangeEv", &g_sensorRange, 0 },
		{ "_ZNK8DaVessel17HasCloakingShieldEv", &g_hasCloak, 0 },
		{ "_ZNK8DaVessel12SystemModuleE6SYSTEMt", &g_moduleOf, 0 },
		{ "_ZNK8DaVessel19GetPowerConsumptionE6SYSTEMt", &g_powerOf, 0 },
		{ "_ZNK8DaVessel20IsConsoleOperationalERK7AuSysId", &g_operational, 0 },
		{ "_ZNK10DaCreature12IsTurretPoseEv", &g_turretPose, 0 },
		{ "_ZNK8AuDamage18HitsDamageAddPartsERK7AuSysId", &g_damageOf, 0 },
		{ "_ZNK8AuDamage20HitsDamageStructuralEv", &g_damageStructural, 0 },
		{ "_ZNK6DaUnit9IsBurningEv", &g_burning, 0 },
		{ "_ZNK8AuDamage11PartsDamageER13AuRepairParts", &g_partsNeeded, 0 },
		{ "_ZNK10AuScReport10SystemHitsERK7AuSysId", &g_hitsOf, 0 },
		{ "_ZNK10AuScReport9SystemIdsER4QSetI7AuSysIdEb", &g_systemsOf, 0 },
		{ "_ZNK10AuScReport10SystemNameERK7AuSysId", &g_systemName, 0 },
		{ "_ZNK4DaSc20DesignHitsStructuralEv", &g_hitsStructural, 0 },
		{ "_ZNK9AuScParts13SightedSystemEt", &g_systemOfPart, 0 },
		{ "_ZNK9AuScParts13WeaponEmitLocEt", &g_emitterOf, 0 },
		{ "_ZNK8AuGlobal13CommodityNameE11COMMODITYID", &g_commodityName, 0 },
		{ "_ZTV16AuSensorBlipList", &g_blipListTable, 0 },
		{ "_ZTV9DaMissile", &g_missileTable, 0 },
		{ "_ZTI6DaAtom", &g_atomType, 0 },
		{ "_ZTI8DaVessel", &g_vesselType, 0 },
		{ "_ZTI9DaWorldLL", &g_worldType, 0 },
		{ "_ZTI4DaBd", &g_bdType, 0 },
		{ "_ZTV8DaPerson", &personTable, 0 },
		{ "_ZN8DaPerson20AnimateDeviceObjectsER16AuAtomRenderInfoPKS_RK14AuElapsedTimer", &animate, 0 },
		{ "_ZTI10DaCreature", &g_creatureType, 0 },
		{ "_ZNK4DaSc10SensorScanER16AuSensorBlipListRK7AuPointRK4AuIdjiS7_ffiS7_RSt13unordered_mapIjN5AuDef16POLITICAL_STANCEE14AuEmpireIdHashSt8equal_toIjESaISt4pairIKjSA_EEE",
				&scan, 0 },
		{ "_ZNK6DaAtom12EnvTransformEv", &transform, 0 },
		{ "_ZNK4DaSc11SensorRangeEv", &range, 0 },
		{ "_ZNK4DaSc11RoughRadiusEv", &radius, 0 },
		{ "_ZNK8DaVessel14SensorsWorkingEv", &working, 0 },
	};
	const int count = sizeof s / sizeof *s;
	if(!FindSymbols(c.base, s, count))
		return;
	for(const Symbol& w : s)
		memcpy(w.to, &w.at, sizeof w.at);
	g_renderLast = reinterpret_cast<RenderLastFn>(original);
	g_clientGlobalTable += 2 * sizeof(uintptr_t);		// After the offset and the type.
	g_blipListTable += 2 * sizeof(uintptr_t);
	g_missileTable += 2 * sizeof(uintptr_t);
	// What is called through the table lies where the headers say.
	const uintptr_t* const table = reinterpret_cast<const uintptr_t*>(vtable) + 2;
	if(table[SlotOf(&DaSc::SensorScan)] != scan || table[SlotOf(&DaSc::EnvTransform)] != transform || table[SlotOf(&DaSc::SensorRange)] != range ||
			table[SlotOf(&DaSc::RoughRadius)] != radius || table[SlotOf(&DaSc::SensorsWorking)] != working)
	{
		Log("off: the client's table isn't as expected (sensors)");
		return;
	}
	// And the weapons where the client's own WeaponBays and Turrets look.
	const DaSc* const some = reinterpret_cast<const DaSc*>(vtable);		// Only its members' addresses are used.
	if(uintptr_t(&some->m_Design.WeaponBays()) - vtable != 0xd78 || uintptr_t(&some->m_Design.Turrets()) - vtable != 0xdd0)
	{
		Log("off: the client's ships aren't as expected (weapons)");
		return;
	}
	g_dynamicCast = reinterpret_cast<decltype(g_dynamicCast)>(dlsym(RTLD_DEFAULT, "__dynamic_cast"));
	if(!g_dynamicCast)
	{
		Log("off: no C++ library");
		return;
	}
	// Buildings: without them the rest goes on.
	const uintptr_t* const designTable = reinterpret_cast<const uintptr_t*>(bdDesignTable) + 2;
	uintptr_t* bdSlot = reinterpret_cast<uintptr_t*>(bdTable) + 2 + SlotOf(&DaBd::RenderLast);
	if(uintptr_t(&reinterpret_cast<const DaBd*>(bdTable)->m_pConstruct) - bdTable != 0x888 ||		// Where the client's own RenderLast looks.
			*bdSlot != bdOriginal || designTable[SlotOf(static_cast<const AuScParts& (AuBdDesign::*)() const>(&AuBdDesign::Parts))] != bdParts || !Replace(bdSlot, uintptr_t(&RenderLastBd)))
		Log("no pictures on buildings: the client's table isn't as expected");
	else
	{
		g_renderLastBd = reinterpret_cast<RenderLastBdFn>(bdOriginal);
		g_mediaOn = true;
	}
	// The music: also only an extra. The civilian traffic hook may have been here before: then that one goes on to the client's.
	uintptr_t* const personSlot = reinterpret_cast<uintptr_t*>(personTable) + 2 + SlotOf(&DaPerson::AnimateDeviceObjects);
	if(*personSlot != animate && !OfHook(*personSlot))
		Log("no music: the client's table isn't as expected");
	else
	{
		const uintptr_t before = *personSlot;
		g_animate = reinterpret_cast<AnimateFn>(before);
		if(!Replace(personSlot, uintptr_t(&Animate)))
			g_animate = 0;
	}
	// The viewscreens: also only an extra. Both or neither.
	uintptr_t* const systemSlot = reinterpret_cast<uintptr_t*>(systemTable) + 2 + SlotOf(&DaSolarSystem::RenderEnvironment);
	uintptr_t* const objectSlot = reinterpret_cast<uintptr_t*>(vtable) + 2 + SlotOf(&DaSc::RenderEnvironmentObject);
	g_renderEnvironment = reinterpret_cast<RenderEnvironmentFn>(environment);
	g_renderObject = reinterpret_cast<RenderObjectFn>(object);
	if(*systemSlot != environment || *objectSlot != object)
		Log("no viewscreens: the client's tables aren't as expected");
	else
		g_viewsOn = Replace(objectSlot, uintptr_t(&RenderObject)) && Replace(systemSlot, uintptr_t(&RenderEnvironment));
	uintptr_t* const arenaSlot = reinterpret_cast<uintptr_t*>(arenaTable) + 2 + SlotOf(&DaArena::RenderEnvironment);
	g_renderArena = reinterpret_cast<RenderArenaFn>(arena);
	if(g_viewsOn && (*arenaSlot != arena || !Replace(arenaSlot, uintptr_t(&RenderArena))))
		Log("no viewscreens in the arena: the client's table isn't as expected");
	uintptr_t* slot = reinterpret_cast<uintptr_t*>(vtable) + 2 + SlotOf(&DaSc::RenderLast);		// After the offset and the type.
	if(*slot != original)
	{
		Log("off: the client's table isn't as expected");
		return;
	}
	const uintptr_t page = sysconf(_SC_PAGESIZE), from = uintptr_t(slot) & ~(page - 1);
	const size_t length = uintptr_t(slot + 1) - from;
	if(mprotect(reinterpret_cast<void*>(from), length, PROT_READ | PROT_WRITE) != 0)
	{
		Log("off: the client's table could not be changed");
		return;
	}
	*slot = uintptr_t(&RenderLast);
	mprotect(reinterpret_cast<void*>(from), length, PROT_READ);
	g_on = true;
	Log("on: live displays, " CLIENT);
}

__attribute__((constructor)) void Start()
{
	char exe[4096];
	const ssize_t n = readlink("/proc/self/exe", exe, sizeof exe - 1);
	exe[n > 0 ? n : 0] = 0;
	const char* name = strrchr(exe, '/');
	if(name && !strcmp(name + 1, "OpenShores"))
		Install();
}

} // namespace

// Called by inline code of the headers: on to the client's own.
COMMODITYID AuShipSystemArray::SystemModule(SYSTEM system) const { return g_systemModule(this, system); }
unsigned int AuShipSystemArray::GetPowerConsumption(SYSTEM system) const { return g_powerConsumption(this, system); }
DaAtom* DaAtom::Parent() const { return g_parent(this); }
void AuGLSLProgram::Deselect() { g_deselect(this); }
const AuMatrix4x4& AuMatrix4x4::IdentityMatrix() { return g_identity(); }

// ------------------------------------------------ for the test (hooktest.cpp)

EXPORT int live_test_on() { return g_on; }
// The viewscreens of a design as RenderEnvironment and the ship's own drawing do them: an outside of four colours, one in each quarter
// of the window. Step 0: with the extra picture; 1: without. Returns how many, and whether one was in sight in 'seen'.
EXPORT int live_test_view(void* functions, const void* parts, const double* projection, int step, bool half, int* seen)
{
	AuOpenGLFunctions& gl = *static_cast<AuOpenGLFunctions*>(functions);
	QList<live::Display> views;
	for(const live::Display& d : live::Find(*static_cast<const AuScParts*>(parts), g_faces))
		if(d.kind == live::ViewKind() && d.problem.isEmpty())
			views << d;
	AuMatrix4x4 pmv;
	pmv.LoadIdentity();
	double* m = const_cast<double*>(static_cast<const double*>(pmv.GLMatrix()));
	for(int i = 0; i < 16; i++)
		m[i] = projection[i];
	g_view.fresh = false;
	if(!step)
		DrawOutside(gl, half, Now(), [&]() {
			GLint w[4];
			gl.glGetIntegerv(GL_VIEWPORT, w);
			gl.glEnable(GL_SCISSOR_TEST);
			for(int i = 0; i < 4; i++)
			{
				gl.glScissor(i % 2 ? w[2] / 2 : 0, i / 2 ? w[3] / 2 : 0, w[2] / 2, w[3] / 2);
				gl.glClearColor(i % 2, i / 2, .5f, 1);
				gl.glClear(GL_COLOR_BUFFER_BIT);
			}
			gl.glDisable(GL_SCISSOR_TEST);
		});
	DrawViews(gl, pmv, views);
	gl.glFinish();
	DrawViews(gl, pmv, views);		// Reads the answer of the first.
	*seen = g_view.seen;
	return views.size();
}
// Pictures on the screens of a design, whatever their kind; 'model' and 'place' as for DrawScreens. Returns how many are drawn.
EXPORT int live_test_media(void* gl, void* shader, const void* parts, const double* projection, const double* model, double now, bool any)
{
	static QList<Screen> screens;
	if(!parts)
		return g_mediaOn;
	if(screens.isEmpty())
		for(const live::Display& d : live::Find(*static_cast<const AuScParts*>(parts), g_faces))
			if(d.problem.isEmpty() && (any ? !live::Holograms().contains(d.kind) : d.kind == live::MediaKind()))
			{
				Screen s;
				s.display = d;
				s.id = d.part;
				screens << s;
			}
	const AuMatrix4x4 p(projection), m(model);
	return DrawScreens(*static_cast<AuOpenGLFunctions*>(gl), *static_cast<AuGLSLTexture*>(shader), p, m, AuMatrix4x4::IdentityMatrix(), 1, screens, live::Media(now), now, 10);
}
EXPORT int live_test_hidden(const QString* text, QString* shown) { *shown = live::Hidden(*text); return live::Hiding(); }
EXPORT void live_test_read(const void* ship, live::State* state) { *state = Read(static_cast<const DaSc*>(ship)); }
// Finds, paints and draws a design's displays with a shader of the client. Returns how many.
EXPORT int live_test_draw(void* gl, void* shader, const void* parts, const live::State* state, const double* pmv)
{
	AuOpenGLFunctions& f = *static_cast<AuOpenGLFunctions*>(gl);
	QList<Shown> shown;
	for(const live::Display& d : live::Find(*static_cast<const AuScParts*>(parts), g_faces))
		if(d.problem.isEmpty())
		{
			Shown s;
			s.display = d;
			if(live::Holograms().contains(d.kind))
				continue;
			Upload(f, s, live::Paint(d.kind, *state, live::LookOf(d.style, d.holo)));
			shown << s;
		}
	DrawPanels(f, *static_cast<AuGLSLTexture*>(shader), AuMatrix4x4(pmv), shown);
	return shown.size();
}
// A map as the client keeps it, read as in the game and drawn over a plane. 'person' is a
// block with a creature's console and its lock, or 0.
EXPORT int live_test_map(void* gl, const void* display, const void* sector, const double* ship, const void* person, const void* bound,
		const double* pmv, double seconds)
{
	AuOpenGLFunctions& f = *static_cast<AuOpenGLFunctions*>(gl);
	char* global = static_cast<char*>(*g_global);
	View view = person ? ViewOf(static_cast<const DaPerson*>(person)) : View();
	const double whole = WholeAt(seconds);
	view.whole = !view.station && whole > 0;
	if(bound)
		view.route << *static_cast<const AuId*>(bound);
	const live::Map map = Collect(*reinterpret_cast<const AuStarMapData*>(global + kStarMap), *static_cast<const AuId*>(sector),
			AuPoint(ship[0], ship[1], ship[2]), view);
	const float closer = map.whole ? float(std::pow(map.parsecs / kNear, 1 - whole)) : 1.f;
	DrawMap(f, AuMatrix4x4(pmv), *static_cast<const live::Display*>(display), closer > 1.001f ? live::Closer(map, closer, map.ship * float(1 - whole)) : map, live::Names(map),
			g_starAtlas, seconds);
	return (map.known ? 1 : 0) | (map.hasSelected ? 2 : 0) | map.stars.size() << 8 | map.route.size() << 20;
}
// The sensors' hologram of a station. Returns how many contacts it shows.
EXPORT int live_test_sensors(void* gl, const void* display, const void* station, const void* own, const double* pmv, double seconds)
{
	const void* at = g_dynamicCast(station, g_stationType, g_sensorType, 0);
	if(!at)
		return -1;
	const live::Map map = Contacts(*static_cast<const DpStationSensor*>(at), FrameOf(*static_cast<const DpStationSensor*>(at), AuMatrix4x4()),
			*static_cast<const AuId*>(own));
	DrawMap(*static_cast<AuOpenGLFunctions*>(gl), AuMatrix4x4(pmv), *static_cast<const live::Display*>(display), map, live::Names(map), g_sensorAtlas,
			seconds);
	return map.contacts.size() | (map.hasSelected ? 0x1000 : 0);
}
static double g_testScale = 0;
EXPORT int live_test_galaxy(int galaxy) { return DustOf(galaxy).size(); }
EXPORT void live_test_scale(double feet) { g_testScale = feet; }
// Looks at a ship and the atoms given, as in the game, and draws the short-range plot. 'blips' are what a scan found.
EXPORT int live_test_fight(void* gl, const void* display, const void* ship, const void* aboard, const void* around, const void* blips, const double* pmv,
		double now, bool draw, QStringList* lines)
{
	static Fight fight;
	const DaSc* s = static_cast<const DaSc*>(ship);
	const DaAtomList& near = *static_cast<const DaAtomList*>(around);
	Watch(fight, s, *static_cast<const DaAtomList*>(aboard), near, now);
	Frame f;
	f.inverse = s->EnvTransform().Inverse();
	f.scale = g_testScale ? g_testScale : kNearbyFeet;
	live::Map map = Nearby(*static_cast<const std::list<AuSensorBlip*>*>(blips), near, f, kNearbyFeet * .9, s->Id(), FlyingIds(fight));
	const QList<live::Status> status = Weapons(fight, s, now);
	AddFight(map, fight, f, now, true, status);
	if(lines)
		for(const live::Status& w : status)
			*lines << w.text;
	if(draw)
		DrawMap(*static_cast<AuOpenGLFunctions*>(gl), AuMatrix4x4(pmv), *static_cast<const live::Display*>(display), map, live::Names(map), g_sensorAtlas, now);
	int incoming = 0;
	for(const live::Rocket& r : map.rockets)
		incoming += r.incoming;
	return map.contacts.size() | map.rockets.size() << 8 | incoming << 12 | map.shots.size() << 16 | map.impacts.size() << 20 | map.weapons << 24 |
			map.turrets << 25 | map.underFire << 26;
}
// The game's own scan of one atom, called as for the plot. Returns how many contacts it gives.
EXPORT int live_test_scan(const void* atom, const void* own)
{
	Blips blips;
	std::unordered_map<quint32, POLITICAL_STANCE, AuEmpireIdHash> stances;
	static_cast<const DaAtom*>(atom)->SensorScan(blips.Of(), AuPoint(), *static_cast<const AuId*>(own), 0, 3, AuId(), 1e9f, 0, 1, AuId(), stances);
	return int(blips.list.size());
}
EXPORT void live_test_gunners(bool (*pose)(const void*)) { g_turretPose = reinterpret_cast<bool (*)(const DaCreature*)>(pose); }
EXPORT int live_test_reach(double farthest, double engaged, int now)
{
	QList<QPair<double, double>> fight;
	if(engaged > 0)
		fight << qMakePair(0., engaged);
	return ReachFor(farthest > 0 ? QList<double>{ 1000, farthest } : QList<double>(), fight, now);
}
// The damage displays of a ship: makes its shape from 'parts', reads its damage and draws both. Returns the hologram's lines of text.
EXPORT int live_test_damage(void* gl, void* shader, const void* wall, const void* pad, const void* ship, const void* parts, const double* pmv, const double* wallPmv,
		double seconds, const double* struck, live::Damage* read, double* longest)
{
	static std::shared_ptr<const live::Blueprint> shape;
	static const void* of = 0;
	if(of != parts)
	{
		of = parts;
		live::BlueprintMaker maker;
		maker.Bays(BaysOf(static_cast<const DaSc*>(ship)));
		for(bool all = false; !all;)
		{
			const double from = Now();
			all = maker.Copy(*static_cast<const AuScParts*>(parts), g_faces, g_systemOfPart, g_emitterOf, &Now, .001);
			*longest = qMax(*longest, Now() - from);
		}
		while(!(shape = maker.Finished()))
			usleep(1000);
	}
	const DaSc* s = static_cast<const DaSc*>(ship);
	live::State state = Read(s);
	state.damage = *read = ReadDamage(s, shape);
	Fight fight;
	if(struck)
	{
		fight.marks << Fight::Hit{ AuPoint(struck[0], struck[1], struck[2]), false, seconds - .6, false };
		fight.hit = seconds - .6;
	}
	const live::Map map = DamageMap(state.damage, fight, seconds);
	DrawMap(*static_cast<AuOpenGLFunctions*>(gl), AuMatrix4x4(pmv), *static_cast<const live::Display*>(pad), map, live::Names(map), g_damageAtlas, seconds);
	if(wall)
	{
		QList<Shown> shown;
		shown << Shown();
		shown[0].display = *static_cast<const live::Display*>(wall);
		Upload(*static_cast<AuOpenGLFunctions*>(gl), shown[0], live::Paint("damage", state, live::LookOf(shown[0].display.style, shown[0].display.holo)));
		DrawPanels(*static_cast<AuOpenGLFunctions*>(gl), *static_cast<AuGLSLTexture*>(shader), AuMatrix4x4(wallPmv), shown);
	}
	return map.status.size();
}

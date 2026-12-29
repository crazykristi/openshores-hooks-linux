// Civilian traffic, step 7: people and vehicles that are drawn, but aren't there. They come out of a
// building, walk along the streets to another one (roads.h) and go in. Also a survey: notes in
// the log which city data the client has.
//
// Loaded with LD_PRELOAD. The hook takes over the entries in DaPerson's virtual
// table that prepare, animate and draw a person. For the player's own character it
// lets the game do its work, and then has the game's own code do the same for
// each DaNpc that belongs to the hook.
//
// Those people are never added to an ether (the game's list of what exists), so the
// game can't find them by id, list them, target them, collide with them, simulate them
// or send anything about them. They only know their parent (the world the player is on),
// for the light and air around them.
//
// Compiled with the headers of the client's own source, so it works on that one
// build only: anything else is refused.

#include <sstream>
#include <QtWidgets>
#define private public		// For a vehicle's engine switch; the layout stays the same.
#define protected public
#include "davehicle.h"
#undef private
#undef protected
#include "auatom.h"
#include "auid.h"
#include "auglobell.h"
// Its lists have no way in from outside. What the hook uses of roads (this, the place of the
// geological features in DaWorldLL, and the entries of LocOfLL and CreateRoadMap in the tables)
// was compared with the client's machine code, as the client is newer than these headers.
#define private public
#include "auroadmap.h"
#undef private
#include "auether.h"
#include "augeologicalfeature.h"
#include "auitem.h"
#include "daatomlist.h"
#include "dabd.h"
#include "danpc.h"
#include "daperson.h"
#include "daworldll.h"
#include "roads.h"

#include <atomic>
#include <functional>
#include <unordered_map>
#include <unordered_set>
#include <cxxabi.h>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <elf.h>
#include <fcntl.h>
#include <link.h>
#include <memory>
#include <mutex>
#include <random>
#include <string>
#include <sys/mman.h>
#include <sys/stat.h>
#include <thread>
#include <unistd.h>

namespace {

#ifdef _WIN32
const char* const kBuildId = "6b2b0b16-038cbfda-030a7000";		// OpenShores 2.0.9.1 (Windows)
#define CLIENT "OpenShores 2.0.9.1 (Windows)"
#else
const char* const kBuildId = "f8266591c6b08ebd974ebab40949342381c9b7f2";		// OpenShores 2.0.9.1 (Linux)
#define CLIENT "OpenShores 2.0.9.1 (Linux)"
#endif
const size_t kNpcSize = 0xb90;				// What the client itself allocates for a DaNpc.
const unsigned int kFirstId = 0xffff0000u;	// Ids for the model cache only.
const double kHighestFeet = 100;			// Of the player over the ground; higher up there are no civilians.
const int kPeople = 30, kMostPeople = 120;	// Unless the player wants another number; the most to be had.
const size_t kVehicleSize = 0xa28;			// What the client itself allocates for a DaVehicle.
const int kRides = 10, kMostRides = 40;		// Vehicles on the roads,
const double kRideFarFeet = 900;			// given up this far away; they come from kRideFromFeet on.
const double kRideFromFeet = 420;
const double kFlightSeconds = 90;			// Between two helicopters, about.
const double kFlightHighFeet = 260, kFlightFarFeet = 2600, kFlightFeetPerSecond = 95;
const double kFighterHighFeet = 420, kFighterFarFeet = 5200, kFighterFeetPerSecond = 340;
const double kLiftDensity = .3;				// Of the air: below this the client warns a helicopter's pilot, at .1 it falls.
const int kFlights = 3;						// A helicopter, and two space fighters for where there is no air for it.
const double kWalkFeetPerSecond = 4.43;		// 1.35 m/s, as the game's own citizens; each a little different.
const double kNearFeet = 450;				// Someone comes out of a building this close to the player,
const double kGoneFeet = 650;				// and is given up this far away.
const double kFirstNearFeet = 60, kFirstFarFeet = 350;	// Where people are already walking when the player arrives.
const double kFarFromFeet = 380;			// Without a door nearby: from here on they may appear on the street.
const double kLaneFeet = 2;					// Not all in one line.
const double kFrameMs = 2.5;				// More work than this in a frame for the usual number, and there will be fewer people. A player
const double kMoreMs = .06;					// who wants more of them allows this much more for each.
const double kSurveyFeet = 4000;			// How far around the player the survey looks.
const int kSurveySeconds = 60, kSurveyAgainSeconds = 600;	// The second for a player who stays where they are.
const double kWallMs = 1.5;					// Work in a frame on looking for walls.
const int kRounds = 6;						// So often other ways are sought around roads that are shut.
const int kSurveyRoutes = 12;				// Ways told one by one in the log.

std::string StateDir()
{
	const char* state = getenv("XDG_STATE_HOME");
	const char* home = getenv("HOME");
	std::string dir = state && *state ? state : std::string(home ? home : "/tmp") + "/.local/state";
	mkdir(dir.c_str(), 0700);
	dir += "/openshores-civilian-traffic";
	mkdir(dir.c_str(), 0700);
	return dir;
}

void Log(const char* format, ...)
{
	FILE* f = fopen((StateDir() + "/hook.log").c_str(), "a");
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

// ------------------------------------------------------- the client's functions

typedef void (*AnimateFn)(DaPerson*, AuAtomRenderInfo&, const DaPerson*, const AuElapsedTimer&);
typedef void (*DeviceFn)(DaPerson*, AuAtomRenderInfo&);
typedef void (*RenderFn)(DaPerson*, const AuMatrix4x4&, AuAtomRenderInfo&, AuModelMatrixHash&, const DaPerson*, AuRenderLastMap&,
		RENDERPASS, DaAtomList&, DaAtomList&, DaAtomList&, DaAtomList&, DaAtomList&, DaAtomList&);
typedef void (*NpcCtorFn)(void*, NPC_ROLE, const AuSpecies&, AuDNABase::CHROMATID, HANDEDNESS, const QString&);
typedef void (*SetPosFn)(DaAtom*, const AuAtomPos&, const AuEther*);
typedef void (*SpeciesFn)(void* result, const DaCreature*);		// Returns an AuSpecies, into 'result'.
typedef void (*SpeciesDtorFn)(void*);
typedef void (*InvalidateFn)(const DaAtom*);
typedef DaAtom* (*ParentFn)(const DaAtom*);
typedef void (*StandFn)(DaCreature*);
typedef const AuQueryEnvironment* (*LockEnvironmentFn)(const DaAtom*);
typedef bool (*SetPoseFn)(DaCreature*, const AuPose&, bool setModified);
typedef bool (*WearFn)(DaCitizen*, const AuItem&, int use, bool drop);
typedef AuItem* (*ItemFn)(COMMODITYID, quint8, quint32, quint32);
typedef void (*GroundFn)(void* result, const DaWorldLL*, const AuPoint&);		// Returns an AuPoint, into 'result'.
typedef void (*ListFn)(const DaAtom*, DaAtomList&);
typedef void (*EntranceFn)(void* result, const DaBd*, const AuPoint&, int&, int&, bool, bool);
typedef void (*ResidentSpeciesFn)(void* result, const DaBd*);
typedef GENDER (*GenderFn)(const DaCreature*);
typedef void (*VehicleCtorFn)(void*, COMMODITYID, quint8);
typedef bool (*WallFn)(DaBd*, const AuPoint& from, const AuPoint& to, AuPoint& hit, AuPoint& normal, const DaAtom* who);
typedef double (*RadiusFn)(const DaBd*);
typedef bool (*LoadedFn)(const DaBd*);
typedef void (*SeatFn)(void* result, const DaVehicle*, int);		// Returns an AuPoint, into 'result'.

AnimateFn g_animate;
DeviceFn g_create, g_delete;
RenderFn g_render;
NpcCtorFn g_npcCtor;
SetPosFn g_setPos;
SpeciesFn g_species;
SpeciesDtorFn g_speciesDtor;
InvalidateFn g_invalidate;
ParentFn g_parent;
StandFn g_stand;
LockEnvironmentFn g_lockEnvironment;
SetPoseFn g_setPose;
WearFn g_wear;
ItemFn g_item;
GroundFn g_ground;
ListFn g_list;
EntranceFn g_entrance;
ResidentSpeciesFn g_residentSpecies;
GenderFn g_gender;
VehicleCtorFn g_vehicleCtor;
SeatFn g_seat;
WallFn g_wall;
RadiusFn g_radius;
LoadedFn g_loaded;
const abi::__class_type_info *g_atomType, *g_bdType, *g_worldType, *g_npcType;

// dynamic_cast, with the client's own type information.
template<class T> T* As(DaAtom* atom, const abi::__class_type_info* type)
{
	return atom ? static_cast<T*>(abi::__dynamic_cast(atom, g_atomType, type, -1)) : 0;
}

double Now()
{
	timespec t;
	clock_gettime(CLOCK_MONOTONIC, &t);
	return t.tv_sec + t.tv_nsec / 1e9;
}

// ------------------------------------------------------------------ the people
// All of this runs in the thread that draws the scene.

roads::P Plain(const AuPoint& p) { return { p.x, p.y, p.z }; }
AuPoint Game(const roads::P& p) { return AuPoint(p.x, p.y, p.z); }

// What the survey reads of the city around the player.
struct House { unsigned int id; roads::P at; double radius; };		// 'radius': negative until its design is there.
struct City
{
	std::vector<roads::Road> roads;
	std::vector<roads::Site> sites;
	std::vector<int> homes, others;		// Places in 'sites'.
	std::vector<roads::P> doors;		// Of each site.
	std::vector<bool> hasDoor;			// Else its middle is in 'doors'.
	std::vector<House> houses;			// Everything with walls.
	unsigned int world = 0;
	int round = 0;						// How often roads were shut since the survey,
	int free = -1;						// and how many ways were free before the last time.
	roads::P here, up;
	double read = 0;					// Milliseconds that reading the roads took.
};

// A way from building to building. Its walk is as the road goes, until the walls have been looked at.
struct Way
{
	roads::Walk walk;
	bool hidden[2];			// It begins, ends in a door: there someone may come from nothing.
	enum { Waits, Ready, Shut } state;
	Way(const roads::Walk& walk, bool from, bool to) : walk(walk), state(Waits) { hidden[0] = from; hidden[1] = to; }
};

// The ways in the city around the player. Made in another thread; from then on the thread that draws has them.
// Two after each other are there and back. A way that is ready never changes, nor does its place.
struct Walks
{
	unsigned int world = 0;
	std::vector<Way> all;
	std::vector<Way> drives;		// The same ways, for vehicles.
	std::vector<int> ready, readyDrives;
	std::vector<roads::Road> tubes;	// Bridges and tunnels.
	City city;
};
std::mutex g_walksLock;
std::shared_ptr<Walks> g_newWalks;

struct Person
{
	DaNpc* npc = 0;
	std::shared_ptr<const Walks> walks;		// Keeps 'way' alive.
	const roads::Walk* way = 0;				// None: not in the city now.
	int number = 0;							// Of the way.
	AuPoint face, shift;					// Where they look; what is left of a step aside, after turning back.
	double at = 0, pace = 1, lane = 0;
	double height = 0;						// Of the feet over the line of the way.
	bool placed = false;
};
std::vector<Person> g_people;
std::shared_ptr<Walks> g_walks, g_checking;		// 'g_checking': its walls are being looked at.
bool g_arriving = false;			// That is so for the first time in this city.
const DaPerson* g_scene = 0;		// The player's character in the scene.
bool g_drawn = false;
bool g_here = false;				// People belong where the player is now.
int g_share = 100;					// Percent of what is wanted that the computer keeps up with.
int g_wanted = kPeople, g_vehicles = kRides;	// What the player wants: from the launcher's settings, which can be changed during a game.
bool g_aircraft = true;
int PeopleLimit() { return g_wanted ? qMax(1, g_wanted * g_share / 100) : 0; }
int RideLimit() { return g_vehicles ? qMax(1, g_vehicles * g_share / 100) : 0; }
double AllowedMs() { return kFrameMs + kMoreMs * (qMax(0, g_wanted - kPeople) + 2 * qMax(0, g_vehicles - kRides)); }		// A vehicle has a driver.

void ReadWishes(double now)
{
	static double looked = -100;
	static QDateTime changed;
	if(now - looked < 2)
		return;
	looked = now;
	const QString path = QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + "/openshores-hook-launcher/settings.ini";
	const QDateTime at = QFileInfo(path).lastModified();
	if(!at.isValid() || at == changed)
		return;
	changed = at;
	const QSettings s(path, QSettings::IniFormat);
	const int people = qBound(0, s.value("options/civilian-traffic/people", kPeople).toInt(), kMostPeople), vehicles = qBound(0, s.value("options/civilian-traffic/vehicles", kRides).toInt(), kMostRides);
	const bool aircraft = s.value("options/civilian-traffic/aircraft", "on").toString() != "off";
	if(people != g_wanted || vehicles != g_vehicles || aircraft != g_aircraft)
		Log("wanted: at most %d people and %d vehicles, %s aircraft", people, vehicles, aircraft ? "with" : "no");
	if(people != g_wanted || vehicles != g_vehicles)
		g_share = 100;		// Measured anew.
	g_wanted = people;
	g_vehicles = vehicles;
	g_aircraft = aircraft;
}
double g_moved = 0, g_filled = 0;
AuPoint g_up;
double g_upAt = -1e9;
std::mt19937 g_dice(std::random_device{}());

double Dice(double from, double to) { return std::uniform_real_distribution<double>(from, to)(g_dice); }

// For the log, once a minute.
struct Notes
{
	double since = 0, work = 0, most = 0, frame = 0, sumOff = 0, mostOff = 0;
	int frames = 0, offs = 0, set = 0, arrived = 0, left = 0, turned = 0;
} g_notes;

AuPoint Flat(const AuPoint& v, const AuPoint& up)
{
	return v - up * v.Dot(up);
}

AuPoint Crossed(const AuPoint& a, const AuPoint& b) { return AuPoint(a.y*b.z - a.z*b.y, a.z*b.x - a.x*b.z, a.x*b.y - a.y*b.x); }

AuPoint GroundAt(const DaWorldLL* world, const AuPoint& p)
{
	alignas(AuPoint) char ground[sizeof(AuPoint)];
	g_ground(ground, world, p);
	return *reinterpret_cast<const AuPoint*>(ground);
}

// A bridge or a tunnel there, at this height?
int TubeAt(const std::vector<roads::Road>& tubes, const roads::P& p, const roads::P& up)
{
	for(const roads::Road& t : tubes)
	{
		const roads::P off = roads::At(t, roads::Along(t.a, t.b, p)) - p;
		const double high = off.Dot(up);
		if(fabs(high) < 5 && (off - up * high).Length() < t.width / 2 + 2)
			return t.kind;
	}
	return roads::OnGround;
}

// How far over p feet or wheels are there: on the ground, whatever the road's own height is, but on the deck of a
// bridge and on the floor of a tunnel.
double StandAt(const Walks& walks, const DaWorldLL* world, const AuPoint& p)
{
	const int tube = walks.tubes.empty() ? int(roads::OnGround) : TubeAt(walks.tubes, Plain(p), Plain(g_up));
	if(tube == roads::Tunnel)
		return 0;
	const double ground = (GroundAt(world, p) - p).Dot(g_up);
	return tube == roads::Bridge ? qMax(0., ground) : ground;
}

// On a world, and near its ground: not aboard a ship, in orbit or in space.
DaWorldLL* OnGround(DaPerson* player)
{
	DaWorldLL* world = As<DaWorldLL>(g_parent(player), g_worldType);
	if(!world)
		return 0;
	const AuPoint at = player->Transform().Translation();
	return (at - GroundAt(world, at)).Length() < kHighestFeet ? world : 0;
}

DaNpc* Make(const AuSpecies& species)
{
	static unsigned int made = 0;
	if(made >= unsigned(kMostPeople + kMostRides + kFlights))		// With a driver for each vehicle. They are kept.
		return 0;
	void* memory = operator new(kNpcSize);
	// A passenger wears the suit only where the air is bad; a citizen would always show it.
	g_npcCtor(memory, ROLE_Passenger, species, made % 2 ? AuDNABase::Beta : AuDNABase::Alpha, RightHanded, QString("Civilian"));
	DaNpc* npc = static_cast<DaNpc*>(memory);
	npc->SetId(AuId(kFirstId + made++));
	npc->ChooseHairStyle();
	g_stand(npc);		// Without a pose it isn't drawn.
	// What the game's own citizens wear.
	const COMMODITYID clothes[] = { CID_JeansAndShirt, CID_LeatherClothes, CID_CapriHalterOutfit };
	if(AuItem* item = g_item(clothes[g_dice() % (g_gender(npc) == Female ? 3 : 2)], 100, 0, 1))
	{
		if(!g_wear(npc, *item, 1, false))
			Log("a person could not be dressed");
		delete item;
	}
	// And a suit with its helmet: the client shows these instead where the air can't be breathed, but not under a dome.
	for(const COMMODITYID cid : { CID_VacSuit, CID_VacSuitHelmet })
		if(AuItem* item = g_item(cid, 100, 0, 1))
		{
			if(!g_wear(npc, *item, 1, false))
				Log("a person could not take a suit along");
			delete item;
		}
	g_setPose(npc, AuPose(AuPose::StandWalk), false);
	return npc;
}

// Finds a way for someone, near the player: from its door, or 'under way' already.
bool SetOut(Person& p, const roads::P& player, bool first)
{
	const std::vector<int>& ready = g_walks->ready;
	for(int i = 0; i < 40 && !ready.empty(); i++)
	{
		const int number = ready[g_dice() % ready.size()];
		const Way& way = g_walks->all[number];
		const roads::Walk& w = way.walk;
		const bool door = !first && i < 30;
		if(w.Feet() < 60 || (door && !way.hidden[0]))
			continue;
		p.at = door ? 0 : Dice(w.RoadFrom(), w.RoadTo());
		const double far = (w.Place(p.at) - player).Length();
		if(far < (door ? 0 : first ? kFirstNearFeet : kFarFromFeet) || far > (door ? kNearFeet : first ? kFirstFarFeet : kGoneFeet - 80))
			continue;
		bool taken = false;		// Nobody walks in someone else.
		for(const Person& o : g_people)
			taken = taken || (&o != &p && o.way && (o.way->Place(o.at) - w.Place(p.at)).Length() < 12);
		if(taken)
			continue;
		p.walks = g_walks;
		p.way = &w;
		p.number = number;
		p.face = p.shift = AuPoint(0, 0, 0);
		p.pace = kWalkFeetPerSecond * Dice(.9, 1.1);
		p.lane = Dice(-kLaneFeet, kLaneFeet);
		p.placed = false;
		g_notes.set++;
		return true;
	}
	return false;
}

// Puts someone where they are after 'seconds' more.
void Move(Person& p, DaPerson* player, const DaWorldLL* world, double seconds)
{
	const roads::Walk& w = *p.way;
	const Way& way = p.walks->all[p.number];
	AuPoint wish = Flat(Game(w.Heading(p.at)), g_up);
	wish.Unit();
	if(!p.placed)
		p.face = wish;
	// Who turns back stands still for it.
	AuPoint y = Flat(p.face, g_up);
	y.Unit();
	const AuPoint aside = Crossed(y, g_up);
	const double angle = std::atan2(-wish.Dot(aside), wish.Dot(y)), turn = qBound(-4 * seconds, angle, 4 * seconds);
	y = y * std::cos(turn) - aside * std::sin(turn);
	y.Unit();
	p.face = y;
	if(fabs(angle) < 1)
		p.at += p.pace * seconds;
	const roads::P line = w.Place(p.at);
	const AuPoint x = Crossed(y, g_up);
	const double doors = qMin(p.at, w.Feet() - p.at), shift = p.shift.Length();
	p.shift = p.shift * (shift > 3 * seconds ? 1 - 3 * seconds / shift : 0.);
	AuPoint feet = Game(line) + x * (p.lane * qBound(0., doors / 15, 1.)) + p.shift;

	// Close to a door it is the doorstep that carries them, if that is higher than the ground.
	const double ground = StandAt(*p.walks, world, feet);
	double height = ground;
	const bool step = p.at < w.RoadFrom() ? way.hidden[0] : p.at > w.RoadTo() && way.hidden[1];
	if(step && ground < 0 && ground > -6)
		height = ground * qBound(0., doors / 10, 1.);
	g_notes.offs++;
	g_notes.sumOff += fabs(ground);
	g_notes.mostOff = qMax(g_notes.mostOff, fabs(ground));
	// Never in the ground, also where it rises suddenly.
	p.height = p.placed ? qMax(height, p.height - 8 * seconds) : height;
	p.placed = true;
	feet = feet + g_up * p.height;

	const AuPoint at = feet + g_up * p.npc->GroundHeightAboveCG();
	const double axes[16] = { x.x, x.y, x.z, 0, y.x, y.y, y.z, 0, g_up.x, g_up.y, g_up.z, 0, at.x, at.y, at.z, 1 };
	// Without a world at first: placing an atom that has one signs it up for simulation.
	p.npc->SetEther(0);
	g_setPos(p.npc, AuAtomPos(player->ParentId(), AuMatrix4x4(axes)), 0);
	p.npc->SetEther(player->Ether());
	g_invalidate(p.npc);
}

// ------------------------------------------------------------------ the walls
// Roads go through buildings, but people and vehicles don't. Before a way is used, the places along it are looked at:
// squares of 4 ft on the ground, and whether the client would stop a vehicle that crosses them. A few in each frame.

double g_surveyed = -1e9, g_wallSeconds = 0;
std::atomic<bool> g_mapping(false);
const int kWallVehicle = 1003;			// Not one of those on the roads.
DaVehicle* NewVehicle(int i);
void MapCity(const City& city);

void StartMap(City* city)
{
	if(g_mapping.exchange(true))
	{
		delete city;
		return;
	}
	std::thread([](City* c) {
		MapCity(*c);
		delete c;
		g_mapping = false;
	}, city).detach();
}

struct Grid
{
	unsigned int world = 0;
	double made = -1e9;
	roads::P from, east, north, up;
	std::unordered_map<unsigned long long, roads::State> known;

	unsigned long long Key(const roads::P& p, int tube) const
	{
		const roads::P d = p - from;
		const unsigned long long e = (unsigned long long)(floor(d.Dot(east) / 4) + 1e6), n = (unsigned long long)(floor(d.Dot(north) / 4) + 1e6);
		return (e << 32 | n) << 2 | unsigned(tube);
	}
	roads::P Middle(const roads::P& p) const
	{
		const roads::P d = p - from;
		return from + east * (floor(d.Dot(east) / 4) * 4 + 2) + north * (floor(d.Dot(north) / 4) * 4 + 2) + up * d.Dot(up);
	}
} g_grid;

struct Check
{
	std::vector<std::pair<int, bool> > order;		// The ways, the nearest first; true for a drive.
	size_t next = 0;
	std::vector<roads::P> ask;
	std::vector<roads::P> cuts;
	int ray = 0, good = 0, bent = 0, shut = 0, goodDrives = 0, shutDrives = 0, looked = 0, solid = 0;
	bool unsure = false, askUnsure = false;			// A design wasn't there yet.
	double started = 0, work = 0, most = 0;
} g_check;
int g_unsureTries = 0;
std::function<bool(const roads::P&, const roads::P&)> g_testWall;		// Instead of the buildings.

void StartCheck(const std::shared_ptr<Walks>& walks, const roads::P& player)
{
	g_checking = walks;
	const City& city = walks->city;
	const double now = Now();
	if(g_grid.world != city.world || now - g_grid.made > kSurveyAgainSeconds || g_check.unsure || (g_grid.from - city.here).Length() > 20000)
	{
		if(g_grid.world != city.world)
			g_unsureTries = 0;
		g_grid = Grid();
		g_grid.world = city.world;
		g_grid.made = now;
		g_grid.from = city.here;
		g_grid.up = city.up;
		const roads::P some = fabs(city.up.z) < .9 ? roads::P{ 0, 0, 1 } : roads::P{ 0, 1, 0 };
		g_grid.east = roads::Unit(roads::Cross(some, city.up));
		g_grid.north = roads::Cross(city.up, g_grid.east);
	}
	g_check = Check();
	g_check.started = now;
	std::vector<std::pair<double, std::pair<int, bool> > > order;
	for(int drive = 0; drive < 2; drive++)
	{
		const std::vector<Way>& ways = drive ? walks->drives : walks->all;
		for(size_t i = 0; i < ways.size(); i++)
		{
			double near = 1e18;
			for(double s = 0; s <= ways[i].walk.Feet(); s += 50)
				near = std::min(near, (ways[i].walk.Place(s) - player).Length());
			order.push_back({ near, { int(i), drive != 0 } });
		}
	}
	std::sort(order.begin(), order.end());
	for(const auto& o : order)
		g_check.order.push_back(o.second);
	// Until these are done the old ones stay, if there are any.
	if(!g_walks || g_walks->world != walks->world || g_walks->ready.empty())
	{
		g_arriving = !g_walks || g_walks->world != walks->world || g_arriving;
		g_walks = walks;
	}
}

// Whether something is in the way in the square around p, looked at from all sides. False when the time is up: then again.
bool LookAtSquare(const roads::P& p, const DaWorldLL* world, const std::vector<std::pair<DaBd*, House*> >& houses, double until)
{
	Check& c = g_check;
	const int tube = TubeAt(g_checking->tubes, p, g_grid.up);
	const unsigned long long key = g_grid.Key(p, tube);
	if(g_grid.known.count(key))
		return true;
	roads::P on = g_grid.Middle(p);
	if(tube == roads::OnGround)
		on = Plain(GroundAt(world, Game(on)));
	static DaVehicle* who = 0;
	if(!who && !g_testWall)
		who = NewVehicle(kWallVehicle);		// In no world, so its speed doesn't matter to a shield.
	const double kReach = 3.5;
	bool solid = false;
	std::vector<std::pair<DaBd*, House*> > near;
	for(const auto& h : houses)
		if((h.second->at - on).Length() < (h.second->radius < 0 ? 120 : h.second->radius + 12))
		{
			if(h.second->radius < 0)
			{
				c.askUnsure = solid = true;
				break;
			}
			near.push_back(h);
		}
	// 'ray': knee and chest, along and across, there and back.
	const int rays = near.empty() && !g_testWall ? 0 : 8;
	for(; c.ray < rays && !solid; c.ray++)
	{
		if(Now() > until)
			return false;
		const roads::P m = on + g_grid.up * (c.ray & 1 ? 4.5 : 1.3), d = (c.ray & 2 ? g_grid.east : g_grid.north) * (c.ray & 4 ? kReach : -kReach);
		if(g_testWall)
			solid = g_testWall(m - d, m + d);
		for(size_t i = 0; i < near.size() && !solid; i++)
		{
			const AuMatrix4x4 t = near[i].first->Transform();
			AuPoint hit, normal;
			solid = g_wall(near[i].first, t.UnProject(Game(m - d)), t.UnProject(Game(m + d)), hit, normal, who);
		}
	}
	c.ray = 0;
	c.looked++;
	c.solid += solid;
	c.unsure = c.unsure || c.askUnsure;
	c.askUnsure = false;
	g_grid.known[key] = solid ? roads::Solid : roads::Clear;
	return true;
}

void CheckWalls(DaPerson* player, const DaWorldLL* world)
{
	if(!g_checking)
		return;
	Check& c = g_check;
	const double start = Now(), until = start + kWallMs / 1000;
	if(player && g_checking->world != player->ParentId().GetID())
	{
		g_checking.reset();
		return;
	}
	Walks& walks = *g_checking;
	// The buildings, afresh in each frame: they may go.
	std::vector<std::pair<DaBd*, House*> > houses;
	if(!g_testWall)
	{
		std::unordered_map<unsigned int, DaAtom*> here;
		DaAtomList atoms;
		g_list(world, atoms);
		for(DaAtom* a : atoms)
			here[a->Id().GetID()] = a;
		for(House& h : walks.city.houses)
		{
			const auto found = here.find(h.id);
			DaBd* bd = found == here.end() ? 0 : As<DaBd>(found->second, g_bdType);
			if(!bd)
				continue;
			if(h.radius < 0 && g_loaded(bd))
				h.radius = g_radius(bd);
			houses.push_back({ bd, &h });
		}
	}
	const roads::Look look = [&](const roads::P& p) {
		const auto k = g_grid.known.find(g_grid.Key(p, TubeAt(walks.tubes, p, g_grid.up)));
		return k == g_grid.known.end() ? roads::Unknown : k->second; };
	do
	{
		while(!c.ask.empty())
		{
			if(!LookAtSquare(c.ask.back(), world, houses, until))
				break;
			c.ask.pop_back();
		}
		if(!c.ask.empty())
			break;
		if(c.next >= c.order.size())
			break;
		const int number = c.order[c.next].first;
		const bool drive = c.order[c.next].second;
		Way& way = (drive ? walks.drives : walks.all)[number];
		if(way.walk.Feet() < (drive ? 200 : 60))		// Too short to be used.
		{
			way.state = Way::Shut;
			c.next++;
			continue;
		}
		const roads::Bent b = roads::Bend(way.walk, walks.city.up, drive ? roads::kDriver : roads::kWalker, look);
		if(b.result == roads::Bent::Ask)
		{
			c.ask = b.ask;
			continue;
		}
		c.next++;
		if(b.result == roads::Bent::Shut)
		{
			way.state = Way::Shut;
			(drive ? c.shutDrives : c.shut)++;
			if(!drive)
				c.cuts.push_back(b.stuck);
			continue;
		}
		// The last steps are through the door itself.
		const double kDoorFeet = 14;
		std::vector<roads::P> line = b.line;
		size_t from = b.from, to = b.to;
		way.hidden[0] = way.hidden[0] && b.before < kDoorFeet;
		way.hidden[1] = way.hidden[1] && b.after < kDoorFeet;
		if(way.hidden[0] && b.before > 0)
		{
			line.insert(line.begin(), way.walk.Place(0));
			from++;
			to++;
		}
		if(way.hidden[1] && b.after > 0)
			line.push_back(way.walk.Place(way.walk.Feet()));
		const roads::Walk walk(line, from, to);
		c.bent += walk.Feet() > way.walk.Feet() + 1;
		way.walk = walk;
		way.state = Way::Ready;
		(drive ? c.goodDrives : c.good)++;
		(drive ? walks.readyDrives : walks.ready).push_back(number);
	}
	while(Now() < until);
	const double took = Now() - start;
	g_wallSeconds += took;
	c.work += took;
	c.most = qMax(c.most, took);
	if(c.next < c.order.size() || !c.ask.empty())
		return;

	const std::shared_ptr<Walks> done = g_checking;
	g_checking.reset();
	Log("walls: round %d: %d ways are free (%d go around something), %d are not; for vehicles %d and %d; looked at %d places, %d with a wall; "
			"%.0f ms of work in %.1f s, at most %.1f ms a frame%s", done->city.round, c.good, c.bent, c.shut, c.goodDrives, c.shutDrives, c.looked, c.solid,
			c.work * 1000, Now() - c.started, c.most * 1000, c.unsure ? "; some buildings' designs weren't there yet" : "");
	if(c.unsure)
	{
		// Soon again.
		if(g_unsureTries++ < 10)
			g_surveyed = Now() - kSurveyAgainSeconds + 20;
	}
	else if(!c.cuts.empty() && done->city.round < kRounds && (c.looked || c.good != done->city.free))
	{
		std::unique_ptr<City> city(new City(done->city));
		city->round++;
		city->free = c.good;
		int cut = 0;
		std::vector<roads::P> shut;
		for(const roads::P& p : c.cuts)
		{
			bool same = false;
			for(const roads::P& q : shut)
				same = same || (p - q).Length() < 20;
			if(same)
				continue;
			shut.push_back(p);
			cut += roads::Cut(city->roads, p, city->up);
		}
		if(cut)
		{
			Log("walls: nobody gets past %d places on the roads: looking for ways around", cut);
			if(!done->ready.empty())
			{
				g_walks = done;
				g_arriving = false;
			}
			StartMap(city.release());
			return;
		}
	}
	g_walks = done;
	g_arriving = false;
}

// At the wall of a building without a door: back again, instead of into nothing. Or still there, until that way is known.
bool TurnBack(Person& p)
{
	const Way& way = p.walks->all[p.number];
	const Way& back = p.walks->all[p.number ^ 1];
	if(way.hidden[1])
		return false;
	if(back.state == Way::Waits)
	{
		p.at = p.way->Feet();
		return true;
	}
	const roads::P off = p.way->Place(p.at) - back.walk.Place(0);
	if(back.state == Way::Shut || off.Length() > 25)
		return false;
	p.way = &back.walk;
	p.number ^= 1;
	p.at = 0;
	p.shift = Flat(Game(off), g_up);
	p.height += off.Dot(Plain(g_up));
	g_notes.turned++;
	return true;
}

// Everyone's place in this frame.
// The player wants fewer: the farthest goes.
bool OneLess(const roads::P& player)
{
	Person* far = 0;
	for(Person& p : g_people)
		if(p.way && (!far || (p.way->Place(p.at) - player).Length() > (far->way->Place(far->at) - player).Length()))
			far = &p;
	if(!far)
		return false;
	far->way = 0;
	far->walks.reset();
	return true;
}

void MoveAll(DaPerson* player)
{
	DaWorldLL* world = player->Ether() ? OnGround(player) : 0;
	const bool here = world;
	if(here != g_here)
		Log(here ? "the player is on the ground" : "the player left the ground: nobody is drawn");
	g_here = here;
	const double now = Now(), seconds = qMin(now - g_moved, .25);
	g_moved = now;
	if(!here)
	{
		for(Person& p : g_people)
			p.way = 0;
		g_filled = 0;
		return;
	}
	{
		std::lock_guard<std::mutex> lock(g_walksLock);
		if(g_newWalks)
			StartCheck(g_newWalks, Plain(player->Transform().Translation()));
		g_newWalks.reset();
	}
	CheckWalls(player, world);
	const unsigned int id = player->ParentId().GetID();
	const bool city = g_walks && g_walks->world == id && !g_walks->ready.empty();
	const AuPoint at = player->Transform().Translation();

	if(now - g_upAt > .5)
	{
		const AuPoint gravityUp = g_lockEnvironment(player)->GravityNormal();
		player->UnlockEnvironmentQuery();
		g_up = player->Transform().ProjectVector(gravityUp);
		if(g_up.Length() < .5)
			g_up = player->Transform().ProjectVector(AuPoint(0, 0, 1));
		g_up.Unit();
		g_upAt = now;
	}

	int walking = 0;
	for(Person& p : g_people)
	{
		if(!p.way)
			continue;
		const bool there = p.at >= p.way->Feet();
		if(there && p.walks->world == id && TurnBack(p))
		{
			walking++;
			continue;
		}
		if(there || p.walks->world != id || (p.way->Place(p.at) - Plain(at)).Length() > kGoneFeet)
		{
			(there ? g_notes.arrived : g_notes.left)++;
			p.way = 0;
			p.walks.reset();
			continue;
		}
		walking++;
	}

	static double thinned = 0;
	if(walking > PeopleLimit() && now - thinned > .15)
	{
		thinned = now;
		walking -= OneLess(Plain(at));
	}

	// Someone more: at first quickly, for a city with people in it, and then one now and then.
	if(!walking && (city ? !g_filled || now - g_filled > 60 : true))
		g_filled = city ? now : 0;
	static double tried = 0;
	const bool first = now - g_filled < 5 || (g_arriving && now - g_filled < 30);
	if(city && walking < PeopleLimit() && now - tried > (first ? .25 : 1.5) * kPeople / qMax(kPeople, g_wanted))
	{
		tried = now;
		Person* free = 0;
		for(Person& p : g_people)
			if(!p.way)
				free = &p;
		if(!free && int(g_people.size()) < g_wanted)
		{
			void* storage = operator new(sizeof(AuSpecies));
			g_species(storage, player);
			const AuSpecies& species = *static_cast<const AuSpecies*>(storage);
			if(!species.IsNull())
				if(DaNpc* npc = Make(species))
				{
					g_people.push_back(Person());
					free = &g_people.back();
					free->npc = npc;
				}
			// Left alone: they may still use it.
			if(!free)
			{
				g_speciesDtor(storage);
				operator delete(storage);
			}
		}
		if(free)
			SetOut(*free, Plain(at), first);
	}
	for(Person& p : g_people)
		if(p.way)
			Move(p, player, world, seconds);
}

// ------------------------------------------------------------------ the vehicles
// The client's own vehicles, put on the roads as the people are. Their wheels and rotors turn by themselves,
// with the speed they are given. Each has a driver, who is a person apart, placed on the seat.

struct Ride
{
	DaVehicle* vehicle = 0;
	DaNpc* driver = 0;
	COMMODITYID kind = CID_SUV;
	bool on = false, loud = false;			// 'loud': the client has made its sounds.
	std::shared_ptr<const Walks> walks;		// Keeps 'way' alive.
	const roads::Walk* way = 0;				// None in the air.
	double at = 0, speed = 0, most = 0, lane = 0;
	double stopped = 0, ended = 0;			// Since when.
	double height = 0;
	bool placed = false;
	roads::P from = { 0, 0, 0 }, to = from, place = from, ahead = from;		// Of a flight; where it is, and where it goes.
};
std::vector<Ride> g_rides;
struct RideNotes { int set = 0, ended = 0, left = 0, waited = 0, pushed = 0; double slope = 0; } g_rideNotes;

bool IsFighter(const Ride& r) { return r.kind == CID_SpaceFighter || r.kind == CID_AdvSpaceFighter; }
bool Flies(const Ride& r) { return r.kind == CID_Helicopter || IsFighter(r); }

// In the order in which they are made: the first ones matter in a small place. What flies comes after the usual number,
// and then the rest for who wants more.
COMMODITYID KindOf(int i)
{
	const COMMODITYID kinds[] = { CID_SUV, CID_Bicycle, CID_DirtBike, CID_SUV, CID_Bicycle, CID_SUV, CID_DirtBike, CID_Bicycle, CID_SUV, CID_Bicycle };
	const COMMODITYID flights[] = { CID_Helicopter, CID_SpaceFighter, CID_AdvSpaceFighter };
	return i >= kRides && i < kRides + kFlights ? flights[i - kRides] : kinds[(i < kRides ? i : i - kFlights) % 10];
}

DaVehicle* NewVehicle(int i)
{
	void* memory = operator new(kVehicleSize);
	g_vehicleCtor(memory, KindOf(i), 100);
	DaVehicle* v = static_cast<DaVehicle*>(memory);
	v->SetId(AuId(kFirstId + 0x1000 + i));
	v->m_Hits = 30000;		// A new one has none, and the game lets a vehicle smoke below half of its most.
	return v;
}

bool MakeRide(DaPerson* player)
{
	static int failed = 0;
	const int i = int(g_rides.size());
	if(failed > 3)
		return false;
	void* storage = operator new(sizeof(AuSpecies));
	g_species(storage, player);
	const AuSpecies& species = *static_cast<const AuSpecies*>(storage);
	DaNpc* driver = species.IsNull() ? 0 : Make(species);
	if(!driver)
	{
		failed++;
		g_speciesDtor(storage);
		operator delete(storage);
		return false;
	}
	g_setPose(driver, AuPose(AuPose::Straddle), false);
	Ride r;
	r.vehicle = NewVehicle(i);
	r.kind = KindOf(i);
	r.driver = driver;
	g_rides.push_back(r);
	return true;
}

// Something on the road before it, within so many feet of its line?
bool Blocked(const Ride& r, const roads::P& player, double feet)
{
	const auto before = [&](const roads::P& p, double wide) {
		const roads::P off = p - r.place;
		const double along = off.Dot(r.ahead);
		return along > 1 && along < feet && (off - r.ahead * along).Length() < wide; };
	if(before(player, 6))
		return true;
	for(const Ride& o : g_rides)
		if(&o != &r && o.on && !Flies(o) && before(o.place, o.kind == CID_SUV || r.kind == CID_SUV ? 7 : 4.5))
			return true;
	// One that crosses: the later one of the list gives way to where the other is about to be.
	for(const Ride& o : g_rides)
	{
		if(&o == &r)
			break;
		if(o.on && !Flies(o) && o.speed > 1 && fabs(o.ahead.Dot(r.ahead)) < .8)
			for(const double soon : { .5, 1., 1.6 })
				if(before(o.place + o.ahead * (o.speed * soon), 7))
					return true;
	}
	for(const Person& p : g_people)
		if(p.way && before(p.way->Place(p.at), r.kind == CID_SUV ? 5 : 3.5))
			return true;
	return false;
}

bool SetOffRide(Ride& r, const roads::P& player, bool first, double now)
{
	r.placed = false;
	r.stopped = r.ended = 0;
	if(Flies(r))
	{
		// Over the city, past the player and not right above.
		const double turn = Dice(0, 2 * M_PI), aside = Dice(150, 500) * (g_dice() % 2 ? 1 : -1);
		const roads::P up = Plain(g_up), some = fabs(up.x) < .8 ? roads::P{ 1, 0, 0 } : roads::P{ 0, 1, 0 };
		const roads::P e = roads::Unit(roads::Cross(up, some)), n = roads::Cross(up, e);
		const roads::P go = e * std::cos(turn) + n * std::sin(turn), side = roads::Cross(go, up);
		const double far = IsFighter(r) ? kFighterFarFeet : kFlightFarFeet;
		r.from = player + side * aside - go * far;
		r.to = player + side * aside + go * far;
		r.at = 0;
		r.speed = r.most = (IsFighter(r) ? kFighterFeetPerSecond : kFlightFeetPerSecond) * Dice(.85, 1.15);
		r.on = true;
		g_rideNotes.set++;
		return true;
	}
	const std::vector<int>& ready = g_walks->readyDrives;
	for(int i = 0; i < 40 && !ready.empty(); i++)
	{
		const roads::Walk& w = g_walks->drives[ready[g_dice() % ready.size()]].walk;
		if(w.Feet() < 200)
			continue;
		r.at = Dice(0, w.Feet() - 100);
		const roads::P place = w.Place(r.at);
		const double far = (place - player).Length();
		if(far < (first ? 120 : kRideFromFeet) || far > kRideFarFeet - 100)
			continue;
		bool taken = false;
		for(const Ride& o : g_rides)
			taken = taken || (&o != &r && o.on && !Flies(o) && (o.place - place).Length() < 45);
		if(taken)
			continue;
		r.walks = g_walks;
		r.way = &w;
		r.most = (r.kind == CID_Bicycle ? 16 : r.kind == CID_DirtBike ? 36 : 33) * Dice(.88, 1.12);
		r.speed = r.most;
		r.lane = r.kind == CID_SUV ? 0 : Dice(0, 2);
		r.place = place;
		r.ahead = w.Heading(r.at);
		r.on = true;
		g_rideNotes.set++;
		return true;
	}
	return false;
}

void Put(DaAtom* atom, const DaPerson* player, const AuPoint& x, const AuPoint& y, const AuPoint& z, const AuPoint& at)
{
	const double axes[16] = { x.x, x.y, x.z, 0, y.x, y.y, y.z, 0, z.x, z.y, z.z, 0, at.x, at.y, at.z, 1 };
	// As for the people: without a world at first.
	atom->SetEther(0);
	g_setPos(atom, AuAtomPos(player->ParentId(), AuMatrix4x4(axes)), 0);
	atom->SetEther(const_cast<DaPerson*>(player)->Ether());
	g_invalidate(atom);
}


void Drive(Ride& r, DaPerson* player, const DaWorldLL* world, const roads::P& at, double seconds, double now)
{
	AuPoint forward, up = g_up, place;
	if(Flies(r))
	{
		r.at += r.speed * seconds;
		const roads::P way = r.to - r.from;
		const double feet = way.Length();
		if(r.at >= feet)
		{
			r.on = false;
			r.ended = now;
			g_rideNotes.ended++;
			return;
		}
		r.place = r.from + way * (r.at / feet);
		forward = Flat(Game(way), g_up);
		forward.Unit();
		const AuPoint flat = Game(r.place);
		const double ground = (GroundAt(world, flat) - flat).Dot(g_up) + (IsFighter(r) ? kFighterHighFeet : kFlightHighFeet);
		const double climb = r.speed * .16;
		r.height = r.placed ? r.height + qBound(-climb * seconds, ground - r.height, climb * seconds) : ground;
		place = flat + g_up * r.height;
		up = IsFighter(r) ? g_up : g_up + forward * .1;		// A helicopter's nose is down a little.
		up.Unit();
		forward = Flat(forward, up);
	}
	else
	{
		// Slower in a corner, for what is before it, and at the end.
		const roads::Walk& w = *r.way;
		const double left = w.Feet() - r.at;
		double wish = r.most;
		for(const double ahead : { 12., 28. })
			wish = qMin(wish, r.most * qBound(.3, w.Heading(r.at).Dot(w.Heading(qMin(w.Feet(), r.at + ahead))), 1.));
		wish = qMin(wish, std::sqrt(2 * 9 * qMax(0., left - 2)));
		if(Blocked(r, at, 14 + r.speed * r.speed / 24))
		{
			if(!r.stopped)
			{
				r.stopped = now;
				g_rideNotes.waited++;
			}
			// Two that wait for each other: after a while one goes on. Never into the player.
			const roads::P off = at - r.place;
			if(now - r.stopped < 6 + r.vehicle->Id().GetID() % 5 || off.Length() < 25)
				wish = 0;
			else
			{
				wish = qMin(wish, 5.);
				g_rideNotes.pushed++;
			}
		}
		else
			r.stopped = 0;
		r.speed = qMax(0., r.speed + qBound(-22 * seconds, wish - r.speed, 8 * seconds));
		r.at += r.speed * seconds;
		if(left < 4 || (left < 20 && r.speed < .5 && !r.stopped))
		{
			// There. It goes in after a moment.
			if(!r.ended)
				r.ended = now;
			r.speed = 0;
			if(now - r.ended > 3)
			{
				r.on = false;
				r.ended = now;
				g_rideNotes.ended++;
				return;
			}
		}
		r.ahead = w.Heading(r.at);
		AuPoint flat = Flat(Game(r.ahead), g_up);
		flat.Unit();
		const AuPoint side = Crossed(flat, g_up);
		const AuPoint line = Game(w.Place(r.at)) + side * r.lane;
		r.place = Plain(line);
		// On its front and rear wheels, so that it leans with the road, and a car on its left and right ones.
		const double half = r.kind == CID_SUV ? 5 : 2.2, track = 3;
		const auto height = [&](const AuPoint& p) { return StandAt(*r.walks, world, p); };
		const double front = height(line + flat * half), rear = height(line - flat * half), middle = height(line);
		double roll = 0, wanted = qMax((front + rear) / 2, middle - .3);
		if(r.kind == CID_SUV)
		{
			const double left = height(line - side * track), right = height(line + side * track);
			roll = qBound(-track, right - left, track);
			wanted = qMax(wanted, (left + right) / 2 - .3);
		}
		// Never in the ground, also where it rises suddenly.
		r.height = r.placed ? qMax(wanted, r.height - 14 * seconds) : wanted;
		// The line itself climbs too.
		const roads::P a = w.Place(qMax(0., r.at - half)), b = w.Place(qMin(w.Feet(), r.at + half));
		const double climb = (Game(b) - Game(a)).Dot(g_up) + front - rear;
		forward = flat * (2 * half) + g_up * qBound(-half, climb, half);
		forward.Unit();
		g_rideNotes.slope = qMax(g_rideNotes.slope, fabs(forward.Dot(g_up)));
		up = Crossed(side * (2 * track) + g_up * roll, forward);
		up.Unit();
		place = line + g_up * r.height;
	}
	r.placed = true;
	forward.Unit();
	const AuPoint right = Crossed(forward, up);
	DaVehicle* v = r.vehicle;
	if(!player)			// The test, which has no world to put it in.
		return;
	const AuPoint middle = place + up * v->GroundHeightAboveCG();
	Put(v, player, right, forward, up, middle);
	v->SetVector(AuPoint(0, r.speed, 0));		// For its wheels and its sound.
	v->m_AtRest = r.speed < .1;
	if(r.kind != CID_Bicycle)
		v->m_Switches |= DaVehicle::SWITCH_Engine;
	if(Flies(r))
	{
		v->m_Throttle = 6;
		v->m_ThrustLong = 6;
	}
	alignas(AuPoint) char seat[sizeof(AuPoint)];
	g_seat(seat, v, 0);
	const AuPoint on = *reinterpret_cast<const AuPoint*>(seat);
	const double waist = r.driver->GroundHeightAboveCG();
	Put(r.driver, player, right, forward, up, middle + right * on.x + forward * on.y + up * (on.z + waist));
}

// The same for the vehicles, and for what flies; true if it was one on the road.
bool OneRideLess(const roads::P& player, bool road, double now)
{
	Ride* far = 0;
	for(Ride& r : g_rides)
		if(r.on && (Flies(r) ? !g_aircraft : road) && (!far || (r.place - player).Length() > (far->place - player).Length()))
			far = &r;
	if(!far)
		return false;
	far->on = false;
	far->ended = now;
	g_rideNotes.left++;
	return !Flies(*far);
}

void MoveRides(DaPerson* player)
{
	static double moved = 0, tried = 0, filled = 0, flown = 0;
	const double now = Now(), seconds = qMin(now - moved, .25);
	moved = now;
	const unsigned int id = player->ParentId().GetID();
	const bool city = g_here && g_walks && g_walks->world == id && !g_walks->readyDrives.empty();
	DaWorldLL* world = city ? OnGround(player) : 0;
	const roads::P at = Plain(player->Transform().Translation());
	// What flies depends on the air.
	const double air = world ? world->MSLAtmosphereDensity() : 0;
	const bool thin = air < kLiftDensity;
	static unsigned int told = 0;
	if(world && told != id)
	{
		told = id;
		Log("air: density %.2f, %s; %s fly here", air, world->HasBreathableAtmosphere() ? "breathable" : "not breathable: suits outside",
				thin ? "space fighters" : "helicopters");
	}
	int out = 0;
	for(Ride& r : g_rides)
	{
		if(!r.on)
			continue;
		if(!world || (!Flies(r) && (r.walks->world != id || (r.place - at).Length() > kRideFarFeet)))
		{
			r.on = false;
			r.ended = now;
			g_rideNotes.left++;
			continue;
		}
		out += !Flies(r);
	}
	if(!world)
	{
		filled = 0;
		return;
	}
	if(!filled)
	{
		filled = now;
		flown = now - kFlightSeconds + 15;
	}
	const bool first = now - filled < 6 || (g_arriving && now - filled < 30);
	// Fewer of them where drawing the people is too much already.
	const int most = RideLimit();
	static double thinned = 0;
	if(now - thinned > .3)
	{
		thinned = now;
		out -= OneRideLess(at, out > most, now);
	}
	if(now - tried > (first ? .4 : 2) * kRides / qMax(kRides, g_vehicles))
	{
		tried = now;
		if(int(g_rides.size()) < qMax(kRides, g_vehicles) + kFlights)
			MakeRide(player);
		const unsigned int fighter = g_dice() % 2;
		for(Ride& r : g_rides)
			if(!r.on && !r.loud && !Flies(r) && out < most)
			{
				SetOffRide(r, at, first, now);
				break;
			}
			else if(!r.on && !r.loud && Flies(r) && (thin ? r.kind == (fighter ? CID_SpaceFighter : CID_AdvSpaceFighter) : r.kind == CID_Helicopter) && g_aircraft && g_share > 50 && now - flown > kFlightSeconds)
			{
				SetOffRide(r, at, first, now);
				flown = now + Dice(0, 40);
				break;
			}
	}
	for(Ride& r : g_rides)
		if(r.on)
			Drive(r, player, world, at, seconds, now);
}

void TellRides()
{
	int kinds[5] = {}, all = 0;
	for(const Ride& r : g_rides)
		if(r.on)
		{
			all++;
			kinds[r.kind == CID_SUV ? 0 : r.kind == CID_DirtBike ? 1 : r.kind == CID_Bicycle ? 2 : IsFighter(r) ? 4 : 3]++;
		}
	if(all || g_rideNotes.set)
		Log("vehicles: %d of %d out (%d cars, %d motorbikes, %d bicycles, %d helicopters, %d space fighters); %d set off, %d arrived, %d left behind; braked %d times, "
				"%d frames past each other; steepest %.0f%%", all, int(g_rides.size()), kinds[0], kinds[1], kinds[2], kinds[3], kinds[4], g_rideNotes.set, g_rideNotes.ended,
				g_rideNotes.left, g_rideNotes.waited, g_rideNotes.pushed, g_rideNotes.slope * 100);
	g_rideNotes = RideNotes();
}

// How long the people took, and fewer of them if that is too much.
void Watch()
{
	Notes& n = g_notes;
	const double now = Now();
	static double seconds = 0, since = 0;
	static int frames = 0;
	seconds += n.frame;
	frames++;
	n.work += n.frame;
	n.most = qMax(n.most, n.frame);
	n.frames++;
	n.frame = 0;
	if(now - since > 5)
	{
		const double ms = seconds * 1000 / frames;
		if(ms > AllowedMs() && g_share > 10 && frames > 20)
		{
			g_share -= ms > AllowedMs() * 1.5 ? 15 : 5;		// The farthest go, one by one.
			g_share = qMax(g_share, 10);
			Log("people: %.1f ms a frame is too much (%.1f), at most %d people and %d vehicles now", ms, AllowedMs(), PeopleLimit(), RideLimit());
		}
		seconds = frames = 0;
		since = now;
	}
	if(now - n.since < 60)
		return;
	int walking = 0;
	for(const Person& p : g_people)
		walking += p.way != 0;
	if(n.since && (walking || n.set))
		Log("people: %d walking of %d; %d set out, %d arrived, %d turned back, %d left behind; %.2f ms a frame, the slowest %.1f ms, %.0f frames a second; "
				"ground %.1f ft from the line on average, at most %.1f", walking, int(g_people.size()), n.set, n.arrived, n.turned, n.left,
				n.work * 1000 / n.frames, n.most * 1000, n.frames / (now - n.since), n.offs ? n.sumOff / n.offs : 0., n.mostOff);
	TellRides();
	n = Notes();
	n.since = now;
}

// ------------------------------------------------------------------ the survey
// Reads what the client knows about the buildings and roads around the player, once a
// minute. The road map and the ways through it are made in a thread of its own, which
// has only copies. Writes to the log, and the roads to roads.txt beside it.

// What a road or a building tells the game's own road map: always one segment, if any.
// Into an empty map, as adding to a full one is slow.
template<class T> bool Segment(const T& thing, const DaWorldLL& world, AuRoadSegment& segment)
{
	// The map's constructor is in the client; it does no more than this.
	static_assert(sizeof(AuRoadMap) == sizeof(QList<AuRoadNetwork>) && sizeof(AuRoadNetwork) == sizeof(QList<AuRoadSegment>),
			"a road map and a network are their lists");
	QList<AuRoadNetwork> list;
	thing.CreateRoadMap(world, reinterpret_cast<AuRoadMap&>(list));
	if(list.isEmpty())
		return false;
	const QList<AuRoadSegment>& found = reinterpret_cast<const QList<AuRoadSegment>&>(list.first());
	if(found.isEmpty())
		return false;
	segment = found.first();
	return true;
}

void ReadRoads(const DaWorldLL& world, City& city)
{
	QList<AuRoadSegment> segments;
	QList<int> kinds;
	const AuGeologicalFeatures& features = world.LockGeologicalFeatures();
	for(const AuGeologicalFeature* geo : features)
	{
		AuRoadSegment segment;
		if(Segment(*geo, world, segment))
		{
			segments.append(segment);
			// As the roads with a deck or tube of their own say it (22 to 25); the ground doesn't follow those.
			const int type = geo->Type();
			kinds.append(type == 22 || type == 23 ? roads::Bridge : type == 24 || type == 25 ? roads::Tunnel : roads::OnGround);
		}
	}
	world.UnlockGeologicalFeatures();
	for(int i = 0; i < segments.size(); i++)
	{
		const AuRoadSegment& r = segments[i];
		const roads::Road road = { Plain(world.LocOfLL(r.m_StartLL, r.m_StartMSL)), Plain(world.LocOfLL(r.m_EndLL, r.m_EndMSL)), r.m_Width, kinds[i] };
		if((roads::At(road, roads::Along(road.a, road.b, city.here)) - city.here).Length() < kSurveyFeet * 1.5)
			city.roads.push_back(road);
	}
}

// The roads, buildings and ways as numbers: feet to the east and north of the player, and up. (Some east.)
void Save(const City& city, const roads::Map& map, const std::vector<std::vector<roads::P> >& ways)
{
	FILE* f = fopen((StateDir() + "/roads.txt.part").c_str(), "w");
	if(!f)
		return;
	const roads::P up = city.up, side = std::fabs(up.z) < .9 ? roads::P{ 0, 0, 1 } : roads::P{ 0, 1, 0 };
	roads::P north = side - up * side.Dot(up);
	north = north * (1 / north.Length());
	const roads::P east = { north.y * up.z - north.z * up.y, north.z * up.x - north.x * up.z, north.x * up.y - north.y * up.x };
	const auto put = [&](const roads::P& p) {
		const roads::P d = p - city.here;
		fprintf(f, " %.0f %.0f %.0f", d.Dot(east), d.Dot(north), d.Dot(up)); };
	for(const roads::Road& r : city.roads)
	{
		fprintf(f, "road %.0f", r.width);
		put(r.a);
		put(r.b);
		fputc('\n', f);
	}
	for(size_t i = 0; i < city.sites.size(); i++)
	{
		const roads::Site& s = city.sites[i];
		fprintf(f, "building %u %d %d %d %.0f %d", s.id, s.kind, s.residents, s.workers, s.radius, map.Group(int(i)));
		put(s.at);
		fputc('\n', f);
	}
	for(const std::vector<roads::P>& way : ways)
	{
		fprintf(f, "way");
		for(const roads::P& p : way)
			put(p);
		fputc('\n', f);
	}
	fclose(f);
	rename((StateDir() + "/roads.txt.part").c_str(), (StateDir() + "/roads.txt").c_str());
}

// In its own thread.
void MapCity(const City& city)
{
	const double start = Now();
	const roads::Map map(city.roads, city.sites);
	const double made = Now();
	double feet = 0, largest = 0;
	for(const roads::Road& r : city.roads)
		feet += (r.b - r.a).Length();
	for(int i = 0; i < map.Groups(); i++)
		largest = std::max(largest, map.GroupFeet(i));
	int beside = 0, none = 0;
	for(size_t i = 0; i < city.sites.size(); i++)
	{
		beside += map.Beside(int(i));
		none += !map.HasRoad(int(i));
	}
	Log("roads: %d roads, %.0f ft, in %d networks (the largest %.0f ft); read in %.1f ms, mapped in %.1f ms", int(city.roads.size()), feet,
			map.Groups(), largest, city.read, (made - start) * 1000);
	Log("roads: of %d buildings %d are beside a road, %d near one, %d have none", int(city.sites.size()), beside,
			int(city.sites.size()) - beside - none, none);

	// Every home to three other buildings.
	std::vector<std::vector<roads::P> > ways;
	std::shared_ptr<Walks> walks(new Walks);
	walks->world = city.world;
	walks->city = city;
	for(const roads::Road& r : city.roads)
		if(r.kind != roads::OnGround)
			walks->tubes.push_back(r);
	int asked = 0, found = 0;
	double total = 0, longest = 0;
	// A place without homes, or with nothing else: from anywhere to anywhere.
	std::vector<int> homes = city.homes, others = city.others;
	if(homes.empty())
		homes = others;
	if(others.empty())
		others = homes;
	if(!others.empty())
		for(size_t i = 0; i < homes.size(); i++)
			for(int k = 0; k < 3; k++)
			{
				const int from = homes[i], to = others[(i * 7 + k * 31) % others.size()];
				if(from == to)
					continue;
				std::vector<roads::P> points;
				std::vector<double> widths;
				double length = 0;
				const bool is = map.Route(from, to, points, length, &widths);
				asked++;
				if(asked <= kSurveyRoutes && !city.round)
					Log("roads: way from %u to %u: %s, %d points, %.0f ft; %.0f ft in a straight line", city.sites[from].id, city.sites[to].id,
							is ? "found" : "none", int(points.size()), length, (city.sites[from].at - city.sites[to].at).Length());
				if(!is)
					continue;
				found++;
				total += length;
				longest = std::max(longest, length);
				ways.push_back(points);
				// There, and back again.
				const roads::Lane lane = { .16, 0, 10, 16 };
				const auto drive = [&](int a, int b) {
					walks->drives.push_back(Way(roads::Walk(points, widths, points.empty() ? city.doors[a] : points.front(), points.empty() ? city.doors[b] : points.back(),
							city.up, lane), false, false)); };
				walks->all.push_back(Way(roads::Walk(points, widths, city.doors[from], city.doors[to], city.up), city.hasDoor[from], city.hasDoor[to]));
				drive(from, to);
				std::reverse(points.begin(), points.end());
				std::reverse(widths.begin(), widths.end());
				walks->all.push_back(Way(roads::Walk(points, widths, city.doors[to], city.doors[from], city.up), city.hasDoor[to], city.hasDoor[from]));
				drive(to, from);
			}
	Log("roads: %d of %d ways found, %.0f ft on average, the longest %.0f ft; took %.1f ms", found, asked, found ? total / found : 0., longest,
			(Now() - made) * 1000);
	if(!city.round)
		Save(city, map, ways);
	std::lock_guard<std::mutex> lock(g_walksLock);
	g_newWalks = walks;
}

bool IsHome(int iid)
{
	return iid == IID_House || iid == IID_Hotel || iid == IID_Apartment;
}

void Survey(DaPerson* player)
{
	DaWorldLL* world = As<DaWorldLL>(g_parent(player), g_worldType);
	if(!world)
		return;
	const double start = Now();
	const AuPoint here = player->Transform().Translation();
	static AuPoint last;
	static unsigned int lastWorld = 0;
	const bool same = lastWorld == world->Id().GetID() && (here - last).Length() < 300;
	if(g_checking || g_mapping)
		return;
	if(start - g_surveyed < (same ? kSurveyAgainSeconds : kSurveySeconds))
		return;
	g_surveyed = start;
	last = here;
	lastWorld = world->Id().GetID();
	DaAtomList atoms;
	g_list(world, atoms);
	int near = 0, npcs = 0, residents = 0, employed = 0, workers = 0, mine = 0, doors = 0;
	std::unique_ptr<City> city(new City);
	city->here = Plain(here);
	city->up = roads::Unit(Plain(g_up));
	city->world = world->Id().GetID();
	ReadRoads(*world, *city);
	city->read = (Now() - start) * 1000;
	Log("survey: %d things on this world", int(atoms.size()));
	for(DaAtom* atom : atoms)
	{
		const double distance = (atom->Transform().Translation() - here).Length();
		if(distance > kSurveyFeet)
			continue;
		if(As<DaNpc>(atom, g_npcType))
			npcs++;
		DaBd* bd = As<DaBd>(atom, g_bdType);
		if(!bd)
			continue;
		near++;
		const bool own = bd->EmpireId() == player->EmpireId();
		int door = -1, hole = -1;
		alignas(AuPoint) char entrance[sizeof(AuPoint)];
		AuRoadSegment segment;
		const bool site = Segment(*bd, *world, segment);
		// The entrance on the side of the nearest road.
		const roads::P middle = site ? Plain(world->LocOfLL(segment.m_StartLL, segment.m_StartMSL)) : roads::P();
		roads::P street = city->here;
		double nearest = roads::kFarFeet + 500;
		if(site)
			for(const roads::Road& r : city->roads)
			{
				const roads::P on = roads::At(r, roads::Along(r.a, r.b, middle));
				if((on - middle).Length() - r.width / 2 < nearest)
				{
					nearest = (on - middle).Length() - r.width / 2;
					street = on;
				}
			}
		g_entrance(entrance, bd, bd->Transform().UnProject(Game(street)), door, hole, true, true);
		const bool hasDoor = door >= 0 || hole >= 0;
		void* species = operator new(sizeof(AuSpecies));
		g_residentSpecies(species, bd);
		const bool knowsSpecies = !static_cast<const AuSpecies*>(species)->IsNull();
		g_speciesDtor(species);
		operator delete(species);
		mine += own;
		doors += hasDoor;
		residents += bd->Residents();
		employed += bd->ResidentsEmployed();
		workers += bd->Workers();
		if(near <= 150)
			Log("survey: building %u kind %d, %.0f ft, %s, residents %d (%d with a job), workers %d, species %s, entrance %s%s",
					bd->Id().GetID(), int(bd->IndustryId()), distance, own ? "own empire" : "other empire", int(bd->Residents()),
					int(bd->ResidentsEmployed()), int(bd->Workers()), knowsSpecies ? "known" : "unknown",
					hasDoor ? "found" : "none", bd->IsUnderConstruction() ? ", under construction" : "");
		if(bd->IndustryId() != IID_Road)
			city->houses.push_back({ bd->Id().GetID(), Plain(bd->Transform().Translation()), -1 });
		if(bd->IsUnderConstruction() || bd->IndustryId() == IID_Road)
			continue;
		if(!site)
			continue;
		// Without one, from the wall: there they turn back. Nobody visits a lamp.
		if(!hasDoor && segment.m_Width / 2 < 25 && !bd->Residents() && !bd->Workers())
			continue;
		city->hasDoor.push_back(hasDoor);
		city->doors.push_back(hasDoor ? Plain(bd->Transform().Project(*reinterpret_cast<const AuPoint*>(entrance))) : middle);
		(IsHome(bd->IndustryId()) || bd->Residents() ? city->homes : city->others).push_back(int(city->sites.size()));
		city->sites.push_back({ bd->Id().GetID(), middle, segment.m_Width / 2,
				int(bd->IndustryId()), int(bd->Residents()), int(bd->Workers()) });
	}
	Log("survey: within %.0f ft: %d buildings (%d own empire, %d with an entrance), %d residents, %d with a job, %d workers, %d npcs; "
			"took %.1f ms", kSurveyFeet, near, mine, doors, residents, employed, workers, npcs, (Now() - start) * 1000);
	if(city->sites.empty())
		return;
	StartMap(city.release());
}

void Animate(DaPerson* self, AuAtomRenderInfo& ari, const DaPerson* sceneAtom, const AuElapsedTimer& lastAnim)
{
	g_animate(self, ari, sceneAtom, lastAnim);
	if(self != sceneAtom)
		return;
	g_scene = self;
	const double start = Now();
	ReadWishes(start);
	g_wallSeconds = 0;
	MoveAll(self);
	for(Person& p : g_people)
		if(p.way)
			p.npc->AnimateDeviceObjects(ari, sceneAtom, lastAnim);
	MoveRides(self);
	for(Ride& r : g_rides)
		if(r.on && r.driver)
			r.driver->AnimateDeviceObjects(ari, sceneAtom, lastAnim);
	g_notes.frame += Now() - start - g_wallSeconds;		// The walls are for a while only.
	Watch();
	if(self->Ether() && g_here)
		Survey(self);
}

void Create(DaPerson* self, AuAtomRenderInfo& ari)
{
	g_create(self, ari);
	if(self == g_scene)
		for(Person& p : g_people)
			p.npc->CreateDeviceObjects(ari);
	if(self == g_scene)
		for(Ride& r : g_rides)
		{
			// Quiet again when it leaves: its engine's sound goes with these.
			if(!r.on && r.loud)
			{
				r.vehicle->DeleteDeviceObjects(ari);
				r.loud = false;
			}
			if(!r.on)
				continue;
			r.vehicle->CreateDeviceObjects(ari);
			if(r.driver)
				r.driver->CreateDeviceObjects(ari);
		}
}

void Delete(DaPerson* self, AuAtomRenderInfo& ari)
{
	g_delete(self, ari);
	if(self == g_scene)
	{
		for(Person& p : g_people)
			p.npc->DeleteDeviceObjects(ari);
		for(Ride& r : g_rides)
		{
			r.vehicle->DeleteDeviceObjects(ari);
			r.loud = false;
			if(r.driver)
				r.driver->DeleteDeviceObjects(ari);
		}
		g_scene = 0;
	}
}

void Render(DaPerson* self, const AuMatrix4x4& projection, AuAtomRenderInfo& ari, AuModelMatrixHash& rmod,
		const DaPerson* sceneAtom, AuRenderLastMap& renderLast, RENDERPASS pass, DaAtomList& shadSc, DaAtomList& shadScFog,
		DaAtomList& shadScGlobe, DaAtomList& shadScGlobeFog, DaAtomList& shadScRingworld, DaAtomList& shadScRingworldFog)
{
	g_render(self, projection, ari, rmod, sceneAtom, renderLast, pass, shadSc, shadScFog, shadScGlobe, shadScGlobeFog,
			shadScRingworld, shadScRingworldFog);
	if(self != sceneAtom || self != g_scene || !g_here || pass != PASS_Near)
		return;
	const AuModelMatrixHash::const_iterator world = rmod.constFind(self->ParentId());
	// Only in the real scene: portraits have no matrix for the world around the player.
	if(world == rmod.cend())
		return;
	const double start = Now();
	const AuMatrix4x4 around = (*world).Matrix();		// A copy: the list grows below.
	for(Person& p : g_people)
	{
		if(!p.way || p.npc->ParentId() != self->ParentId())
			continue;
		rmod.insert(p.npc->Id(), AuModelMatrix(around * p.npc->Transform()));
		p.npc->RenderEnvironmentObject(projection, ari, rmod, sceneAtom, renderLast, pass, shadSc, shadScFog, shadScGlobe,
				shadScGlobeFog, shadScRingworld, shadScRingworldFog);
		if(!g_drawn)
		{
			g_drawn = true;
			Log("the game was asked to draw a person");
		}
	}
	for(Ride& r : g_rides)
	{
		if(!r.on || r.vehicle->ParentId() != self->ParentId())
			continue;
		r.loud = true;
		DaAtom* const both[] = { r.vehicle, r.driver };
		for(DaAtom* a : both)
			if(a)
			{
				rmod.insert(a->Id(), AuModelMatrix(around * a->Transform()));
				a->RenderEnvironmentObject(projection, ari, rmod, sceneAtom, renderLast, pass, shadSc, shadScFog, shadScGlobe,
						shadScGlobeFog, shadScRingworld, shadScRingworldFog);
			}
		// Its engine is heard, but has no trail: that is drawn after this, for engines that are on.
		if(IsFighter(r))
			r.vehicle->m_Switches &= ~DaVehicle::SWITCH_Engine;
	}
	g_notes.frame += Now() - start;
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

struct Symbol { const char* name; uintptr_t at; };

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
				if(!strcmp(names + sym[k].st_name, wanted[w].name))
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

// Code of the launcher's live displays hook, which goes on to what was there before.
bool OfHook(uintptr_t at)
{
	Dl_info info;
	return dladdr(reinterpret_cast<void*>(at), &info) && info.dli_fname && strstr(info.dli_fname, "live-displays");
}

struct Patch { size_t slot; uintptr_t expected; uintptr_t mine; void* original; };

void Install()
{
	Client c;
	ThisClient(c);
	if(c.buildId != kBuildId)
	{
		Log("off: this client build is not known (build id %s)", c.buildId.c_str());
		return;
	}
	enum { VTable, Anim, Crea, Dele, Rend, Ctor, SetPos, Spec, Inval, Par, SpecDtor, Stand, LockEnv,
			Pose, Wear, Item, Ground, List, Entrance, ResSpecies, Gender, VehCtor, Seat, Wall, Radius, Loaded, AtomType, BdType, WorldType, NpcType, Count };
	Symbol s[Count] = {
		{ "_ZTV8DaPerson", 0 },
		{ "_ZN8DaPerson20AnimateDeviceObjectsER16AuAtomRenderInfoPKS_RK14AuElapsedTimer", 0 }, { "_ZN8DaPerson19CreateDeviceObjectsER16AuAtomRenderInfo", 0 }, { "_ZN8DaPerson19DeleteDeviceObjectsER16AuAtomRenderInfo", 0 }, { "_ZN8DaPerson23RenderEnvironmentObjectERK11AuMatrix4x4R16AuAtomRenderInfoR17AuModelMatrixHashPKS_R15AuRenderLastMap10RENDERPASSR10DaAtomListSD_SD_SD_SD_SD_", 0 },
		{ "_ZN5DaNpcC1EN5AuDef8NPC_ROLEERK9AuSpeciesN9AuDNABase9CHROMATIDENS0_10HANDEDNESSERK7QString", 0 }, { "_ZN6DaAtom22SetPosAndOrientByEtherERK9AuAtomPosPK7AuEther", 0 },
		{ "_ZNK10DaCreature7SpeciesEv", 0 }, { "_ZNK6DaAtom21InvalidateEnvironmentEv", 0 },
		{ "_ZNK6DaAtom6ParentEv", 0 }, { "_ZN9AuSpeciesD1Ev", 0 },
		{ "_ZN10DaCreature5StandEv", 0 }, { "_ZNK6DaAtom20LockEnvironmentQueryEv", 0 },
		{ "_ZN10DaCreature14SetGeneralPoseERK6AuPoseb", 0 }, { "_ZN9DaCitizen18AddGearItemUseDropERK6AuItemib", 0 },
		{ "_ZN6AuItem6CreateE11COMMODITYIDhjj", 0 }, { "_ZNK9DaWorldLL9GroundLocERK7AuPoint", 0 },
		{ "_ZNK6DaAtom18ListNormalSubatomsER10DaAtomList", 0 }, { "_ZNK4DaBd16EntranceLocationERK7AuPointRiS3_bb", 0 },
		{ "_ZNK4DaBd15ResidentSpeciesEv", 0 }, { "_ZNK10DaCreature6GenderEv", 0 },
		{ "_ZN9DaVehicleC1E11COMMODITYIDh", 0 }, { "_ZNK9DaVehicle7SeatLocEi", 0 },
		{ "_ZN4DaBd13IsPathBlockedERK7AuPointS2_RS0_S3_PK6DaAtom", 0 }, { "_ZNK4DaBd11RoughRadiusEv", 0 }, { "_ZNK4DaBd22IsDesignDataCacheValidEv", 0 },
		{ "_ZTI6DaAtom", 0 }, { "_ZTI4DaBd", 0 }, { "_ZTI9DaWorldLL", 0 }, { "_ZTI5DaNpc", 0 },
	};
	if(!FindSymbols(c.base, s, Count))
		return;
	static_assert(sizeof(DaNpc) == kNpcSize && sizeof(DaVehicle) == kVehicleSize, "these headers aren't the client's");
	g_vehicleCtor = reinterpret_cast<VehicleCtorFn>(s[VehCtor].at);
	g_seat = reinterpret_cast<SeatFn>(s[Seat].at);
	g_wall = reinterpret_cast<WallFn>(s[Wall].at);
	g_radius = reinterpret_cast<RadiusFn>(s[Radius].at);
	g_loaded = reinterpret_cast<LoadedFn>(s[Loaded].at);
	g_npcCtor = reinterpret_cast<NpcCtorFn>(s[Ctor].at);
	g_setPos = reinterpret_cast<SetPosFn>(s[SetPos].at);
	g_species = reinterpret_cast<SpeciesFn>(s[Spec].at);
	g_invalidate = reinterpret_cast<InvalidateFn>(s[Inval].at);
	g_parent = reinterpret_cast<ParentFn>(s[Par].at);
	g_speciesDtor = reinterpret_cast<SpeciesDtorFn>(s[SpecDtor].at);
	g_stand = reinterpret_cast<StandFn>(s[Stand].at);
	g_lockEnvironment = reinterpret_cast<LockEnvironmentFn>(s[LockEnv].at);
	g_setPose = reinterpret_cast<SetPoseFn>(s[Pose].at);
	g_wear = reinterpret_cast<WearFn>(s[Wear].at);
	g_item = reinterpret_cast<ItemFn>(s[Item].at);
	g_ground = reinterpret_cast<GroundFn>(s[Ground].at);
	g_list = reinterpret_cast<ListFn>(s[List].at);
	g_entrance = reinterpret_cast<EntranceFn>(s[Entrance].at);
	g_residentSpecies = reinterpret_cast<ResidentSpeciesFn>(s[ResSpecies].at);
	g_gender = reinterpret_cast<GenderFn>(s[Gender].at);
	g_atomType = reinterpret_cast<const abi::__class_type_info*>(s[AtomType].at);
	g_bdType = reinterpret_cast<const abi::__class_type_info*>(s[BdType].at);
	g_worldType = reinterpret_cast<const abi::__class_type_info*>(s[WorldType].at);
	g_npcType = reinterpret_cast<const abi::__class_type_info*>(s[NpcType].at);

	Patch patches[] = {
		{ SlotOf(&DaPerson::AnimateDeviceObjects), s[Anim].at, uintptr_t(&Animate), &g_animate },
		{ SlotOf(&DaPerson::CreateDeviceObjects), s[Crea].at, uintptr_t(&Create), &g_create },
		{ SlotOf(&DaPerson::DeleteDeviceObjects), s[Dele].at, uintptr_t(&Delete), &g_delete },
		{ SlotOf(&DaPerson::RenderEnvironmentObject), s[Rend].at, uintptr_t(&Render), &g_render },
	};
	uintptr_t* table = reinterpret_cast<uintptr_t*>(s[VTable].at) + 2;		// After the offset and the type.
	uintptr_t low = ~uintptr_t(0), high = 0;
	for(Patch& p : patches)
	{
		if(table[p.slot] != p.expected && OfHook(table[p.slot]))
			p.expected = table[p.slot];
		if(table[p.slot] != p.expected)
		{
			Log("off: the client's table isn't as expected (entry %zu)", p.slot);
			return;
		}
		low = qMin(low, uintptr_t(table + p.slot));
		high = qMax(high, uintptr_t(table + p.slot + 1));
	}
	const uintptr_t page = sysconf(_SC_PAGESIZE);
	low &= ~(page - 1);
	if(mprotect(reinterpret_cast<void*>(low), high - low, PROT_READ | PROT_WRITE) != 0)
	{
		Log("off: the client's table could not be changed");
		return;
	}
	for(const Patch& p : patches)
	{
		*static_cast<uintptr_t*>(p.original) = p.expected;
		table[p.slot] = p.mine;
	}
	mprotect(reinterpret_cast<void*>(low), high - low, PROT_READ);
	Log("on: civilian traffic, step 7 (up to %d people and %d vehicles on the streets), " CLIENT, kMostPeople, kMostRides);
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

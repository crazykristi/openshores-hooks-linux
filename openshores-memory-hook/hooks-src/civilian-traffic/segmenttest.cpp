// Reads a road that the client's own code made, and makes the people, inside the client's program, without opening
// the game. Built and run like the hook, with LD_PRELOAD:  segmenttest.sh
#include <dlfcn.h>
#include <QCoreApplication>
#include "civilian_traffic.cpp"
#include "audice.h"
#include "auglmodel.h"
#include "aubddesign.h"
#include "auscparts.h"

// Drive without the world, which only the ground and the placing need.
static void TestDrive(Ride& r, const roads::P& player, double seconds, double now);

// Boxes of 90 ft, a wall across one road and pillars where people walk on another; and hills, which the roads don't follow.
struct Box { double x0, y0, x1, y1; };
static std::vector<Box> g_boxes;
static double Hill(double x, double y) { return 9 * std::sin(x / 60) + 7 * std::cos(y / 45); }

static bool Hits(const roads::P& a, const roads::P& b)
{
	for(const Box& o : g_boxes)
	{
		double from = 0, to = 1;
		const double p[2] = { a.x, a.y }, d[2] = { b.x - a.x, b.y - a.y }, low[2] = { o.x0, o.y0 }, high[2] = { o.x1, o.y1 };
		for(int i = 0; i < 2; i++)
			if(fabs(d[i]) < 1e-9)
			{
				if(p[i] < low[i] || p[i] > high[i])
					to = -1;
			}
			else
			{
				from = std::max(from, std::min((low[i] - p[i]) / d[i], (high[i] - p[i]) / d[i]));
				to = std::min(to, std::max((low[i] - p[i]) / d[i], (high[i] - p[i]) / d[i]));
			}
		if(from <= to)
			return true;
	}
	return false;
}

// Looks at all the walls, also around the roads that are shut, as the frames of the game do.
static void AllWalls(const DaWorldLL* world)
{
	for(int i = 0; i < 100000 && (g_checking || g_newWalks || g_mapping); i++)
	{
		{
			std::lock_guard<std::mutex> lock(g_walksLock);
			if(g_newWalks)
				StartCheck(g_newWalks, { 0, 0, 0 });
			g_newWalks.reset();
		}
		if(!g_checking)
			usleep(1000);
		CheckWalls(0, world);
	}
}

static DaAtom* g_house;

// A blueprint as a building of the client's own code, with a road past it and one through it.
static int TestHouse(const Client& c, void* data, const char* file)
{
	Symbol s[] = { { "_ZN8AuDesign12LoadFromFileERK7QStringh", 0 }, { "_ZN6DgData11BdDesignAddERK10AuBdDesign", 0 }, { "_ZN4DaBdC1Ev", 0 },
			{ "_ZNK10AuBdDesign12ReportDesignER10AuBdReport", 0 },
			{ "_ZNK9AuScParts11HullExtentsER7AuPointS1_", 0 } };
	if(!FindSymbols(c.base, s, 5))
		return 1;
	AuDesign* design = reinterpret_cast<AuDesign* (*)(const QString&, quint8)>(s[0].at)(QString::fromUtf8(file), 0x24);
	if(!design)
		return printf("BAD  no blueprint %s\n", file), 1;
	static quint32 number = 1000;
	design->SetId(++number);
	reinterpret_cast<void (*)(void*, const void*)>(s[1].at)(data, design);
	DaBd* bd = static_cast<DaBd*>(calloc(1, 64 << 10));
	reinterpret_cast<void (*)(void*)>(s[2].at)(bd);
	reinterpret_cast<void (*)(const void*, void*)>(s[3].at)(design, &bd->m_Design);
	bd->SetId(AuId(number));
	g_house = bd;
	const bool loaded = g_loaded(bd);
	const double radius = loaded ? g_radius(bd) : 0;
	AuPoint low, high;
	reinterpret_cast<void (*)(const void*, AuPoint&, AuPoint&)>(s[4].at)(&design->Parts(), low, high);
	const auto ground = g_ground;
	static double floor;
	floor = low.z;
	g_ground = [](void* result, const DaWorldLL*, const AuPoint& p) { new(result) AuPoint(p.x, p.y, floor); };
	g_list = [](const DaAtom*, DaAtomList& atoms) { atoms.append(g_house); };
	City city;
	city.up = { 0, 0, 1 };
	city.here = { 0, 0, floor };
	city.world = number;
	city.houses.push_back({ number, { 0, 0, 0 }, -1 });
	// A square of roads: one side goes along the edge of the building, the others are free; and one straight through it.
	const double e = high.x, far = std::max(high.x, high.y) + 300;
	city.roads = { { { e, -far, floor }, { e, far, floor }, 50 }, { { e, -far, floor }, { far, -far, floor }, 50 }, { { far, -far, floor }, { far, far, floor }, 50 },
			{ { e, far, floor }, { far, far, floor }, 50 }, { { -far, 0, floor }, { e, 0, floor }, 50 } };
	const roads::P at[] = { { e + 60, -far - 60, floor }, { e + 60, far + 60, floor }, { -far, 60, floor } };
	for(int i = 0; i < 3; i++)
	{
		city.sites.push_back({ unsigned(i), at[i], 30, i ? 30 : 1, 5, 5 });
		(i ? city.others : city.homes).push_back(i);
		city.doors.push_back(at[i]);
		city.hasDoor.push_back(true);
	}
	const double start = Now();
	MapCity(city);
	AllWalls(0);
	const double took = Now() - start;
	// Every ready way once more, foot by foot, with the client's own answer.
	int through = 0, ready = 0, feet = 0;
	DaVehicle* who = NewVehicle(kWallVehicle + 1);
	for(int drive = 0; drive < 2; drive++)
		for(int i : drive ? g_walks->readyDrives : g_walks->ready)
		{
			const roads::Walk& w = (drive ? g_walks->drives : g_walks->all)[i].walk;
			ready++;
			for(double a = 0; a + 3 < w.Feet(); a += 3)
			{
				AuPoint hit, normal, one = Game(w.Place(a)), other = Game(w.Place(a + 3));
				bool stopped = false;
				for(const double z : { 1.3, 4.5 })
				{
					one.z = other.z = floor + z;
					stopped = stopped || g_wall(bd, one, other, hit, normal, who) || g_wall(bd, other, one, hit, normal, who);
				}
				through += stopped;
				feet += 3;
			}
		}
	AuPoint hit, normal;
	int wall = 0;
	for(int i = -4; i <= 4; i++)
	{
		// In steps, as something moves: the client's answer to one very long step is not to be trusted.
		const double y = (low.y + high.y) / 2 + i * (high.y - low.y) / 12;
		bool stopped = false;
		for(double x = low.x - 20; x < high.x + 20 && !stopped; x += 7)
			stopped = g_wall(bd, AuPoint(x, y, floor + 1.3), AuPoint(x + 7, y, floor + 1.3), hit, normal, who) ||
					g_wall(bd, AuPoint(x, y, floor + 4.5), AuPoint(x + 7, y, floor + 4.5), hit, normal, who);
		wall += stopped;
	}
	const bool good = loaded && wall > 3 && ready >= 4 && !through && g_walks->city.round < kRounds;
	printf("     x %.0f to %.0f, y %.0f to %.0f, z %.0f to %.0f\n", low.x, high.x, low.y, high.y, low.z, high.z);
	printf("%s %s: %d parts, radius %.0f ft, floor %.1f; %d ways ready, %d ft of them, %d times through a wall; 9 straight through it: %d stopped; %d rounds, %.1f s\n", good ? "ok  " : "BAD ",
			strrchr(file, '/') ? strrchr(file, '/') + 1 : file, int(design->Parts().size()), radius, floor, ready, feet, through, wall, g_walks->city.round, took);
	g_ground = ground;
	return !good;
}

// People of the client's own code, sent through a small city for two minutes.
static int People(const Client& c, char** argv)
{
	Symbol s[] = { { "_ZN6DgDataC1Ev", 0 }, { "_ZN8AuGlobalC1ERK7QStringS2_NS_4MODEEP6DgDataP7AuEtherN9QSettings6FormatE", 0 }, { "gp_AuGlobal", 0 },
			{ "_ZN9AuSpecies12RandomVerminERK6AuDice", 0 }, { "_ZN9AuSpeciesC1Ev", 0 },
			{ "_ZN8AuGlobal13SetModelCacheEP14AuGLModelCache", 0 } };
	if(!FindSymbols(c.base, s, 6) || !g_npcCtor)
		return 1;
	static int one = 1;
#ifndef _WIN32
	new QCoreApplication(one, argv);
#else
	(void)one;
#endif
	void* data = calloc(1, 32 << 20);
	void* global = calloc(1, 32 << 20);
	reinterpret_cast<void (*)(void*)>(s[0].at)(data);
	reinterpret_cast<void (*)(void*, const QString&, const QString&, int, void*, void*, int)>(s[1].at)(global, "TrafficTest", "TrafficTest", 9, data, 0, 1);
	*reinterpret_cast<void**>(s[2].at) = global;
	reinterpret_cast<void (*)(void*, AuGLModelCache*)>(s[5].at)(global, new AuGLModelCache);
	const AuDice* dice = new AuDice;
	void* species = calloc(1, 256);
	reinterpret_cast<void (*)(void*)>(s[4].at)(species);
	reinterpret_cast<void (*)(void*, const void*)>(s[3].at)(species, dice);
	// The list of commodities comes from the server: here one with only what can be worn, in the place where the client's items look (the second
	// member of its globals), so that clothes can be made. They have next to no hit points then, which nobody sees.
	QList<void*>& commodities = *reinterpret_cast<QList<void*>*>(static_cast<char*>(global) + 8);
	for(int cid = 0; cid < 1200; cid++)
	{
		DbCommodity* one = static_cast<DbCommodity*>(calloc(1, sizeof(DbCommodity) + 4096));
		one->m_id = COMMODITYID(-1);
		one->m_combits = CB_Cargo;
		one->m_size = QSize(1, 1);
		one->m_bitsWear = cid == CID_VacSuit ? IPOSBIT(IP_ArmorUpperTorso) : cid == CID_VacSuitHelmet ? IPOSBIT(IP_ArmorHead) : IPOSBIT(IP_ClothingUpperTorso);
		commodities.append(one);
	}
	const double before = Now();
	int women = 0, bad = 0;
	const bool many = getenv("MANY");		// As many as can be had, instead of the usual number.
	const int people = many ? kMostPeople : kPeople, rides = many ? kMostRides : kRides;
	for(int i = 0; i < people; i++)
	{
		DaNpc* npc = Make(*static_cast<const AuSpecies*>(species));
		if(!npc)
			return printf("BAD  nobody was made\n"), 1;
		women += g_gender(npc) == Female;
		g_people.push_back(Person());
		g_people.back().npc = npc;
	}
	printf("ok   %d people made, %d of them women, %.1f ms each\n", int(g_people.size()), women, (Now() - before) * 1000 / people);

	// What the client shows of their clothes, in good air and in none.
	{
		Symbol w[] = { { "_ZNK5DaNpc5ArmorEv", 0 }, { "_ZNK5DaNpc6HelmetEv", 0 }, { "_ZNK5DaNpc9WornArmorEv", 0 }, { "_ZNK5DaNpc12WornClothingEv", 0 },
				{ "_ZNK5DaNpc7WornHatEv", 0 } };
		if(!FindSymbols(c.base, w, 5))
			return 1;
		int wrong = 0, shown[2][5];
		for(const Person& p : g_people)
			for(int air = 0; air < 2; air++)
			{
				AuQueryEnvironment* e = const_cast<AuQueryEnvironment*>(g_lockEnvironment(p.npc));
				e->m_Environment = air ? e->m_Environment | EB_Breathable : e->m_Environment & ~EB_Breathable;
				p.npc->UnlockEnvironmentQuery();
				for(int i = 0; i < 5; i++)
					shown[air][i] = reinterpret_cast<int (*)(const DaNpc*)>(w[i].at)(p.npc);
				const int* s = shown[air];
				const bool clothes = s[3] == CID_JeansAndShirt || s[3] == CID_LeatherClothes || s[3] == CID_CapriHalterOutfit;
				wrong += !clothes || (air ? s[0] != s[3] || s[1] || s[2] || s[4] : s[0] != CID_VacSuit || s[1] != CID_VacSuitHelmet || s[2] != CID_VacSuit || s[4] != CID_VacSuitHelmet);
			}
		printf("%s clothes in good air and a suit with its helmet without: %d of %d wrong (shown %d %d %d %d %d and %d %d %d %d %d)\n", wrong ? (bad++, "BAD ") : "ok  ", wrong,
				2 * kPeople, shown[1][0], shown[1][1], shown[1][2], shown[1][3], shown[1][4], shown[0][0], shown[0][1], shown[0][2], shown[0][3], shown[0][4]);
	}
	// What is asked of a world is where the headers say, for every kind of world.
	{
		Symbol t[] = { { "_ZTV12DaWorldGlobe", 0 }, { "_ZNK12DaWorldGlobe23HasBreathableAtmosphereEv", 0 }, { "_ZNK12DaWorldGlobe20MSLAtmosphereDensityEv", 0 },
				{ "_ZTV18DaWorldRingSection", 0 }, { "_ZNK18DaWorldRingSection23HasBreathableAtmosphereEv", 0 }, { "_ZNK18DaWorldRingSection20MSLAtmosphereDensityEv", 0 },
				{ "_ZTV15DaWorldGasGiant", 0 }, { "_ZNK7DaWorld23HasBreathableAtmosphereEv", 0 }, { "_ZNK15DaWorldGasGiant20MSLAtmosphereDensityEv", 0 } };
		int right = 0;
		if(FindSymbols(c.base, t, 9))
			for(int i = 0; i < 9; i += 3)
			{
				const uintptr_t* table = reinterpret_cast<const uintptr_t*>(t[i].at) + 2;
				right += (table[SlotOf(&DaWorld::HasBreathableAtmosphere)] == t[i + 1].at) + (table[SlotOf(&DaWorld::MSLAtmosphereDensity)] == t[i + 2].at);
			}
		printf("%s a world's air: %d of 6 found where expected\n", right == 6 ? "ok  " : (bad++, "BAD "), right);
	}

	City city;
	city.here = { 0, 0, 0 };
	city.up = { 0, 0, 1 };
	city.world = 7;
	for(int i = -5; i <= 5; i++)
	{
		city.roads.push_back({ { i * 200., -1000, 0 }, { i * 200., 1000, 0 }, 50 });
		city.roads.push_back({ { -1000, i * 200., 0 }, { 1000, i * 200., 0 }, 50 });
	}
	for(int i = 0; i < 100; i++)
	{
		(i % 2 ? city.homes : city.others).push_back(i);
		city.sites.push_back({ unsigned(i), { i % 10 * 200. - 900, i / 10 * 200. - 900, 0 }, 60, i % 2 ? 1 : 30, 5, 5 });
		const roads::P at = city.sites.back().at;
		city.hasDoor.push_back(i % 3 != 0);
		city.doors.push_back(i % 3 ? roads::P{ at.x + 45, at.y, 0 } : at);
		g_boxes.push_back({ at.x - 45, at.y - 45, at.x + 45, at.y + 45 });
	}
	g_boxes.push_back({ -40, 98, 40, 102 });		// Across a whole road.
	for(int y = -900; y < 900; y += 130)
		g_boxes.push_back({ 218, double(y), 224, double(y + 6) });
	g_testWall = Hits;
	g_up = AuPoint(0, 0, 1);
	g_ground = [](void* result, const DaWorldLL*, const AuPoint& p) { new(result) AuPoint(p.x, p.y, Hill(p.x, p.y)); };
	MapCity(city);
	AllWalls(0);
	int through = 0;
	for(int drive = 0; drive < 2; drive++)
		for(int i : drive ? g_walks->readyDrives : g_walks->ready)
		{
			const Way& way = (drive ? g_walks->drives : g_walks->all)[i];
			for(double a = way.hidden[0] ? 20 : 0; a + 1 < way.walk.Feet() - (way.hidden[1] ? 20 : 0); a++)
				through += Hits(way.walk.Place(a), way.walk.Place(a + 1));
		}
	printf("%s %d of %d ways for people and %d of %d for vehicles are free, after %d rounds; %d times through a wall\n",
			!through && g_walks->ready.size() > 200 && g_walks->readyDrives.size() > 150 && g_walks->city.round > 0 ? "ok  " : (bad++, "BAD "), int(g_walks->ready.size()),
			int(g_walks->all.size()), int(g_walks->readyDrives.size()), int(g_walks->drives.size()), g_walks->city.round, through);
	bool all = g_walks && g_walks->all.size() > 200, near = true, doors = true;
	int out = 0;
	for(Person& p : g_people)
		if(SetOut(p, city.here, true))
		{
			out++;
			const double far = p.way->Place(p.at).Length();
			near = near && far >= kFirstNearFeet && far <= kFirstFarFeet;
		}
	printf("%s %d ways, %d of %d people on the street at once, all in reach\n", all && near && out > 7 ? "ok  " : (bad++, "BAD "), int(g_walks->all.size()), out, people);
	for(int i = 0; i < 1000; i++)
	{
		Person& p = g_people[i % people];
		p.way = 0;
		if(SetOut(p, city.here, false))
			doors = doors && (p.at == 0 ? g_walks->all[p.number].hidden[0] && p.way->Place(0).Length() <= kNearFeet : p.way->Place(p.at).Length() >= kFarFromFeet);
	}
	printf("%s later ones come from a door nearby, or far away\n", doors ? "ok  " : (bad++, "BAD "));

	// The vehicles: made by the client, and what the hook reads and writes of them is where the headers say.
	bool made = true;
	int smoking = 0;
	Symbol whole[] = { { "_ZNK9DaVehicle12MaxHitPointsEv", 0 } };
	if(!FindSymbols(c.base, whole, 1))
		return 1;
	int air = 0;
	QSet<unsigned int> ids;
	for(int i = 0; i < rides + kFlights; i++)
	{
		Ride r;
		r.kind = KindOf(i);
		r.vehicle = NewVehicle(i);
		const int most = reinterpret_cast<int (*)(const DaVehicle*)>(whole[0].at)(r.vehicle);
		smoking += most < 1 || r.vehicle->CurrentHitPoints() < most / 2;
		made = made && r.vehicle->m_cid == r.kind && r.vehicle->m_Quality == 100 && r.vehicle->m_VhGear == 1 && r.vehicle->m_Switches == DaVehicle::SWITCH_FuelGranted &&
				r.vehicle->CommodityId() == r.kind && !r.vehicle->m_Throttle && !r.vehicle->m_ThrustLong;
		r.vehicle->SetVector(AuPoint(0, 12, 0));
		made = made && r.vehicle->ForwardSpeed() == 12;
		g_rides.push_back(r);
		air += Flies(r);
		ids.insert(r.vehicle->Id().GetID());
	}
	for(const Person& p : g_people)
		ids.insert(p.npc->Id().GetID());
	made = made && air == kFlights && ids.size() == rides + kFlights + people;
	printf("%s %d vehicles made by the client, and read as it wrote them\n", made ? "ok  " : (bad++, "BAD "), int(g_rides.size()));
	printf("%s %d of them smoke\n", smoking ? (bad++, "BAD ") : "ok  ", smoking);

	// A quarter of an hour of traffic on flat ground, without the drawing.
	static roads::P there = { 90, 70, 0 };		// Beside the road.
	g_setPos = [](DaAtom*, const AuAtomPos&, const AuEther*) {};
	g_invalidate = [](const DaAtom*) {};
	// Everybody for ten minutes, each again and again: on the ground or just over it, never in it, and not into a wall.
	{
		static AuPoint put;
		g_setPos = [](DaAtom*, const AuAtomPos& p, const AuEther*) { put = p.Transform().Translation(); };
		DaPerson* player = static_cast<DaPerson*>(calloc(1, sizeof(DaPerson)));
		int under = 0, walls = 0, far = 0, turned = 0, steps = 0;
		double high = 0, step = 0;
		for(int i = 0; i < kPeople; i++)
		{
			Person& p = g_people[i];
			AuPoint was;
			p.way = 0;
			for(double t = 0; t < 600; t += .05)
			{
				if(p.way && p.at >= p.way->Feet() && TurnBack(p))
					turned++;
				else if(!p.way || p.at >= p.way->Feet())
				{
					p.way = 0;
					if(!SetOut(p, city.here, true))
						break;
				}
				const bool fresh = !p.placed;
				Move(p, player, 0, .05);
				const Way& way = p.walks->all[p.number];
				const AuPoint feet = put - g_up * p.npc->GroundHeightAboveCG();
				const double over = feet.z - Hill(feet.x, feet.y);
				under += over < -.05;
				if(!(way.hidden[0] && p.at < way.walk.RoadFrom()) && !(way.hidden[1] && p.at > way.walk.RoadTo()))
					high = qMax(high, over);
				else
					step = qMax(step, over);
				far += !fresh && (feet - was).Length() > 1.5;
				if(!(way.hidden[0] && p.at < 20) && !(way.hidden[1] && p.at > p.way->Feet() - 20) && !fresh)
					walls += Hits(Plain(was), Plain(feet));
				was = feet;
				steps++;
			}
			p.way = 0;
		}
		printf("%s %d steps of people: %d in the ground, %d into a wall, %d jumps, %d turned back; at most %.1f ft over the ground, at a door %.1f\n",
				steps > 200000 && !under && !walls && !far && turned && high < 3 && step < 7 ? "ok  " : (bad++, "BAD "), steps, under, walls, far, turned, high, step);
		g_setPos = [](DaAtom*, const AuAtomPos&, const AuEther*) {};
	}
	g_seat = [](void* result, const DaVehicle*, int) { new(result) AuPoint(0, 0, 0); };
	for(Person& p : g_people)
		p.way = 0;
	int under = 0, walls = 0, set = 0, close = 0, hit = 0, frames = 0, jumps = 0, still = 0;
	double fastest = 0;
	std::vector<roads::P> was(g_rides.size());
	std::vector<double> since(g_rides.size(), 0);
	const double seconds = .05;
	for(double now = 100; now < 1000; now += seconds)
	{
		for(size_t i = 0; i < g_rides.size(); i++)
		{
			Ride& r = g_rides[i];
			if(!r.on && now - r.ended > 3 && SetOffRide(r, there, now < 110, now))
			{
				set++;
				was[i] = r.way ? r.way->Place(r.at) : r.from;
				was[i].z = Hill(was[i].x, was[i].y);
				since[i] = now;
			}
			if(!r.on)
				continue;
			TestDrive(r, there, seconds, now);
			if(!r.on)
				continue;
			const double step = (r.place - was[i]).Length();
			if(!Flies(r))
			{
				under += r.place.z + r.height < Hill(r.place.x, r.place.y) - .4;
				walls += now - since[i] > .1 && Hits(was[i], r.place);
			}
			jumps += now - since[i] > .5 && step > (IsFighter(r) ? 22 : 6.5);
			fastest = qMax(fastest, r.speed);
			was[i] = r.place;
			frames++;
			if(Flies(r))
				continue;
			still += r.speed < .1;
			hit += (r.place - there).Length() < 4;
			for(size_t k = 0; k < i; k++)
				close += g_rides[k].on && !Flies(g_rides[k]) && (g_rides[k].place - r.place).Length() < 5;
		}
	}
	printf("     %d trips, %d arrived, %d frames; waiting %.1f %% of the time, inside each other %.2f %%, through the player %d frames, %d jumps, up to %.0f ft/s\n",
			set, g_rideNotes.ended, frames, 100. * still / frames, 100. * close / frames, hit, jumps, fastest);
	printf("%s of these %d in the ground, %d into a wall\n", under || walls ? (bad++, "BAD ") : "ok  ", under, walls);
	const bool good = set > 60 && g_rideNotes.ended > 40 && !hit && !jumps && close < frames / 50 && still < frames / 3;
	printf("%s a quarter of an hour of traffic\n", good ? "ok  " : (bad++, "BAD "));
	// What the player wants, changed during the game.
	{
		const QString dir = QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + "/openshores-hook-launcher";
		QDir().mkpath(dir);
		bool all = PeopleLimit() == kPeople && RideLimit() == kRides && g_aircraft;
		const auto wish = [&](const char* people, const char* vehicles) {
			static double later = 0;
			QFile::remove(dir + "/settings.ini");
			ReadWishes(Now() + (later += 10));
			{ QSettings w(dir + "/settings.ini", QSettings::IniFormat); w.setValue("options/civilian-traffic/people", people); w.setValue("options/civilian-traffic/vehicles", vehicles); }
			{ QFile f(dir + "/settings.ini"); f.open(QIODevice::ReadWrite); f.setFileTime(QDateTime::currentDateTime().addSecs(int(later)), QFileDevice::FileModificationTime); }
			ReadWishes(Now() + (later += 10)); };
		// More than usual, a share of it on a slow computer, and all again with another wish.
		wish("120", "40");
		bool more = PeopleLimit() == 120 && RideLimit() == 40 && AllowedMs() > 9 && AllowedMs() < 13;
		g_share = 50;
		more = more && PeopleLimit() == 60 && RideLimit() == 20;
		wish("80", "25");
		more = more && g_share == 100 && PeopleLimit() == 80 && RideLimit() == 25;
		wish("9999", "9999");
		more = more && PeopleLimit() == kMostPeople && RideLimit() == kMostRides;
		wish("30", "10");
		more = more && PeopleLimit() == 30 && RideLimit() == 10 && AllowedMs() == kFrameMs;
		printf("%s more people and vehicles when the player wants it, and never above the most\n", more ? "ok  " : (bad++, "BAD "));
		{ QSettings w(dir + "/settings.ini", QSettings::IniFormat); w.setValue("options/civilian-traffic/people", "10"); w.setValue("options/civilian-traffic/vehicles", "0"); w.setValue("options/civilian-traffic/aircraft", "off"); }
		{ QFile f(dir + "/settings.ini"); f.open(QIODevice::ReadWrite); f.setFileTime(QDateTime::currentDateTime().addSecs(9999), QFileDevice::FileModificationTime); }
		ReadWishes(Now() + 1000);
		const roads::P here = { 0, 0, 0 };
		for(Person& p : g_people)
			if(!p.way)
				SetOut(p, here, true);
		const auto walking = [] { int n = 0; for(const Person& p : g_people) n += p.way != 0; return n; };
		const auto farthest = [&] { double d = 0; for(const Person& p : g_people) if(p.way) d = qMax(d, (p.way->Place(p.at) - here).Length()); return d; };
		const int before = walking();
		const double was = farthest();
		int out = 0, flying = 0;
		for(int i = 0; i < kMostPeople && walking() > PeopleLimit(); i++)
			OneLess(here);
		for(Ride& r : g_rides)
			r.on = true;
		for(const Ride& r : g_rides)
			out += !Flies(r);
		for(int i = 0; i < 100; i++)
			out -= OneRideLess(here, out > RideLimit(), 1);
		for(const Ride& r : g_rides)
			flying += r.on;
		const bool good = all && before > 10 && walking() == 10 && farthest() <= was && !out && !flying;
		printf("%s fewer when the player wants it: from %d people to %d, %d vehicles and %d aircraft left\n", good ? "ok  " : (bad++, "BAD "), before, walking(), out, flying);
	}
	g_testWall = nullptr;
	for(int i = 1; argv[i]; i++)
		bad += TestHouse(c, data, argv[i]);
	return bad;
}

static void TestDrive(Ride& r, const roads::P& player, double seconds, double now)
{
	Drive(r, 0, 0, player, seconds, now);
}

static int TestMain(int, char** argv, char**)
{
	Client c;
	ThisClient(c);
	Symbol s[] = { { "_ZN13AuGeoRoadDirtC1ERK10AuGlobeLLFfS2_ffbPK21DeConstructionProcess", 0 } };
	int bad = 1;
	if(FindSymbols(c.base, s, 1))
	{
		typedef void (*Ctor)(void*, const AuGlobeLLF&, float, const AuGlobeLLF&, float, float, bool, const DeConstructionProcess*);
		void* road = calloc(1, 4096);
		void* world = calloc(1, 1 << 16);		// Only its id is asked for.
		const AuGlobeLLF from(.25f, .5f), to(.75f, 1.f);
		reinterpret_cast<Ctor>(s[0].at)(road, from, 120, to, 140, 32, false, 0);
		bad = 0;
		for(int i = 0; i < 10000; i++)			// Often, for what is made and freed on the way.
		{
			AuRoadSegment r;
			const bool ok = Segment(*static_cast<const AuGeologicalFeature*>(road), *static_cast<const DaWorldLL*>(world), r);
			if(!ok || r.m_StartLL != from || r.m_EndLL != to || r.m_StartMSL != 120 || r.m_EndMSL != 140 || r.m_Width != 32 || r.IsBd())
				bad++;
		}
	}
	Symbol k[] = { { "_ZN25AuGeoRoadAsphaltBridgeNetC1Ev", 0 }, { "_ZN26AuGeoRoadConcreteBridgeNetC1Ev", 0 }, { "_ZN25AuGeoRoadAsphaltTunnelNetC1Ev", 0 },
			{ "_ZN26AuGeoRoadConcreteTunnelNetC1Ev", 0 }, { "_ZN13AuGeoRoadDirtC1Ev", 0 } };
	int kinds = 0;
	if(FindSymbols(c.base, k, 5))
		for(int i = 0; i < 5; i++)
		{
			void* road = calloc(1, 4096);
			reinterpret_cast<void (*)(void*)>(k[i].at)(road);
			const int type = static_cast<const AuGeologicalFeature*>(road)->Type();
			kinds += i < 4 ? type == 22 + i : type < 20;
		}
	printf("%s bridges and tunnels are known as such: %d of 5\n", kinds == 5 ? "ok  " : (bad++, "BAD "), kinds);
	printf("%s a road of the client's own code, read 10000 times: %d wrong\n", bad ? "BAD " : "ok  ", bad);
	fflush(stdout);
	bad += People(c, argv);
	fflush(stdout);
	_exit(bad != 0);
}

#ifdef _WIN32
#include "testmain.h"
#else
extern "C" __attribute__((visibility("default"))) int __libc_start_main(int (*main_)(int, char**, char**), int argc, char** argv,
		void (*init)(void), void (*fini)(void), void (*rtld)(void), void* stack)
{
	char exe[4096] = "";
	(void)!readlink("/proc/self/exe", exe, sizeof exe - 1);
	if(!strstr(exe, "/OpenShores"))		// env, on its way to the client.
		return reinterpret_cast<int (*)(int (*)(int, char**, char**), int, char**, void (*)(void), void (*)(void), void (*)(void), void*)>(
				dlsym(RTLD_NEXT, "__libc_start_main"))(main_, argc, argv, init, fini, rtld, stack);
	typedef int (*Start)(int (*)(int, char**, char**), int, char**, void (*)(void), void (*)(void), void (*)(void), void*);
	return reinterpret_cast<Start>(dlsym(RTLD_NEXT, "__libc_start_main"))(TestMain, argc, argv, init, fini, rtld, stack);
}
#endif

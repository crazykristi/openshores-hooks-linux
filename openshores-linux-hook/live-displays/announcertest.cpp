// Runs a voyage and a fight through the announcer: what is said, and when.
#include "announcer.h"
#include "wavfile.h"
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <dlfcn.h>
#include <unistd.h>

static void Tell(const char* format, ...) { va_list a; va_start(a, format); vprintf(format, a); va_end(a); puts(""); }

// Plays through the system's OpenAL into a file (announcertest.sh sets that up).
static int Play()
{
	void* al = dlopen("libopenal.so.1", RTLD_NOW | RTLD_GLOBAL);
	if(!al)
		return puts("BAD   no OpenAL"), 1;
	const auto open = reinterpret_cast<void* (*)(const char*)>(dlsym(al, "alcOpenDevice"));
	const auto create = reinterpret_cast<void* (*)(void*, const int*)>(dlsym(al, "alcCreateContext"));
	const auto use = reinterpret_cast<char (*)(void*)>(dlsym(al, "alcMakeContextCurrent"));
	const auto destroy = reinterpret_cast<void (*)(void*)>(dlsym(al, "alcDestroyContext"));
	const auto close = reinterpret_cast<char (*)(void*)>(dlsym(al, "alcCloseDevice"));
	void* device = open(0);
	void* context = device ? create(device, 0) : 0;
	if(!context || !use(context))
		return puts("BAD   no sound context"), 1;
	double now = 0;
	const auto run = [&](live::Voice v, QStringList lines, double seconds) {
		for(double end = now + seconds; now < end; now += .02, usleep(20000), lines.clear())
			live::Speak(v, lines, now, &Tell); };
	live::Voice v;
	v.name = "tactical";
	run(v, { "weapons", "missile" }, 4);		// The urgent one first, then the other.
	v.name = "ship";
	run(v, { "shields-up" }, 2.5);
	v.name = "comic";
	run(v, { "alert-yellow" }, 1.5);		// A joke, cut off by what can kill.
	run(v, { "hull-10" }, 5);
	// A pack of the player's own (announcertest.sh makes it): with nothing for "missile", which cuts nothing off,
	// and a file that isn't a sound.
	v.name = "pack:Mine";
	v.folder = QString::fromLocal8Bit(qgetenv("PACK"));
	run(v, { "weapons" }, .6);
	run(v, { "missile", "turrets" }, 3);
	run(v, { "shields-up" }, .5);
	v.folder.clear();
	v.name = "off";
	run(v, { "hull-10" }, 1.5);
	use(0);
	destroy(context);
	close(device);
	return 0;
}
int main(int argc, char** argv)
{
	if(argc > 1 && !strcmp(argv[1], "play"))
		return Play();
	if(argc > 3)		// Voice, line and a file for its samples.
	{
		int rate = 0;
		const QByteArray sound = live::Recording(argv[1], argv[2], &rate);
		FILE* f = fopen(argv[3], "wb");
		return !f || fwrite(sound.constData(), 1, size_t(sound.size()), f) != size_t(sound.size()) || fclose(f);
	}
	using namespace live;
	int bad = 0;
	const bool named = IsFor("incoming-fire", "incoming-fire") && IsFor("Incoming_Fire-2", "incoming-fire") && IsFor("hull-10-12", "hull-10") &&
			!IsFor("hull-100", "hull-10") && !IsFor("weapons-damaged", "weapons") && !IsFor("weapons-", "weapons") && !IsFor("weapon", "weapons");
	bad += !named;
	printf("%s  the names of a pack's files\n", named ? "ok  " : "BAD ");
	Announcer a;
	Scene c;
	State s;
	double now = 100;
	c.ship = 1;
	s.lifeSupport = s.powerPlant = s.shieldsUp = true;
	s.shieldUnits = 4;
	s.fuel = 80;
	c.shields = 1;
	s.warp = DriveReady;
	s.damage.systems = 18;
	QStringList all;
	const auto run = [&](const char* what, double seconds, const QStringList& expected) {
		QStringList said;
		for(double end = now + seconds; now < end; now += .4)
			said << a.Look(c, s, now);
		const bool ok = said == expected;
		bad += !ok;
		all << said;
		printf("%s  %s: %s%s\n", ok ? "ok  " : "BAD ", what, said.isEmpty() ? "-" : qPrintable(said.join(", ")), ok ? "" : qPrintable(" (expected " + expected.join(", ") + ")"));
	};
	run("before the design is there", 2, {});
	c.known = true;
	s.damage.hull = 70;				// Hurt before the player came aboard.
	s.damage.hurt << Hurt{ "WEAPON BAY 1", 20, false, QVector3D(), QString() };
	run("coming aboard a damaged ship", 10, { "aboard" });
	run("nothing happens", 60, {});
	c.hostiles = 1;
	run("an enemy on the sensors", 3, { "hostile" });
	c.hit = true;
	run("it fires", 2, { "incoming-fire" });
	c.weapons = true;
	run("the ship fires back", 2, { "weapons" });
	c.turrets = true;
	run("so do the turrets", 2, { "turrets" });
	for(int i = 0; i < 6; i++)		// As in the arena: fire that comes and goes.
	{
		c.hit = c.weapons = i % 2;
		run("on and off", 4, {});
	}
	c.shields = .45; run("shields at 45 %", 2, { "shields-half" });
	c.shields = .52; run("they recover a little", 2, {});
	c.shields = .48; run("and drop again", 2, {});
	c.shields = .1; run("shields at 10 %", 2, { "shields-low" });
	s.shieldsUp = false; run("shields gone", 2, { "shields-down" });
	s.damage.hull = 49; run("hull 49 %", 2, { "hull-50" });
	s.damage.hurt << Hurt{ "MANEUVER DRIVE", 17, false, QVector3D(), QString() };
	run("the drive is hit", 2, { "drive-damaged" });
	s.damage.hull = 24; c.missile = true; run("two at once, the worst first", 2, { "hull-25", "missile" });
	c.missile = false;
	s.damage.hull = 5; s.powerPlant = false; s.damage.airless << "Bridge";
	run("nearly lost", 2, { "hull-10", "decompression", "power-lost" });
	c.hit = c.weapons = c.turrets = false; c.hostiles = 0;
	run("quiet for 12 seconds", 12, {});
	run("and longer", 8, { "combat-over" });
	s.damage.hull = 100; s.damage.hurt.clear(); s.damage.airless.clear(); s.powerPlant = true; s.shieldsUp = true; c.shields = 1;
	run("repaired", 20, { "shields-up" });
	s.damage.hull = 74; run("damaged anew", 2, { "hull-75" });
	s.warp = DriveHot; run("warp", 5, { "warp-on" });
	s.warp = DriveReady; run("out of warp", 5, { "warp-off" });
	s.fuel = 24; run("fuel 24 %", 2, { "fuel-25" });
	s.fuel = 9; run("fuel 9 %", 2, { "fuel-10" });
	s.alert = Red; run("red alert", 2, { "alert-red" });
	s.alert = Green; run("over", 2, { "alert-green" });
	c.ship = 2; s.damage.hull = 40; s.fuel = 5;
	run("another ship, in a bad state", 10, { "aboard" });
	// Every line has its recording in every voice.
	all << "online" << "life-support" << "alert-yellow" << "power-damaged" << "weapons-damaged" << "sensors-damaged" << "ftl-damaged";
	int missing = 0, rate = 0;
	for(const char* v : { "tactical", "overmind", "ship", "droid", "comic", "station", "empire" })
		for(const QString& l : all)
			if(Recording(v, l, &rate).size() < 20000)
			{
				++missing;
				printf("BAD   no recording: %s/%s\n", v, qPrintable(l));
			}
	bad += missing != 0 || rate != 22050;
	printf("%d bad\n", bad);
	return bad != 0;
}

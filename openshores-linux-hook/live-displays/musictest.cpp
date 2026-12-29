// Goes through situations as in a game; musictest.sh listens to what comes out.   musictest FOLDER
#include "music.h"
#include <QCoreApplication>
#include <QElapsedTimer>
#include <cstdarg>
#include <cstdio>
#include <unistd.h>

static QString g_folder;
static float g_volume = 1;
static void Say(const char* format, ...) { va_list a; va_start(a, format); printf("        "); vprintf(format, a); printf("\n"); va_end(a); }
static live::MusicSettings Read() { live::MusicSettings s; s.folder = g_folder; s.volume = g_volume; return s; }

int main(int argc, char** argv)
{
	QCoreApplication app(argc, argv);
	int bad = 0;
	const auto check = [&](bool ok, const char* what) { bad += !ok; printf("%s  %s\n", ok ? "ok  " : "BAD ", what); };
	live::Mood mood;
	live::Scene scene;
	live::State s;
	scene.known = true;
	check(mood.Look(scene, s, 0) == "ship", "quiet aboard: ship");
	s.warp = live::DriveHot; check(mood.Look(scene, s, 1) == "warp", "the warp drive is on: warp");
	scene.hostiles = 1; check(mood.Look(scene, s, 2) == "danger", "an enemy on the sensors: danger");
	scene.hit = true; check(mood.Look(scene, s, 3) == "combat", "hit: combat");
	scene.hit = false; scene.hostiles = 0; s.warp = live::DriveOff; check(mood.Look(scene, s, 20) == "combat" && mood.Look(scene, s, 24) == "ship", "over after a while without shots");
	s.alert = live::Red; check(mood.Look(scene, s, 25) == "danger", "red alert: danger");
	if(argc > 1)
	{
		g_folder = argv[1];
		QElapsedTimer t;
		t.start();
		const struct { double until; const char* what; } plan[] = { { 6, "ship" }, { 12, "combat" }, { 20, "ship" }, { 26, "city" }, { 35, "planet" } };
		for(const auto& p : plan)
			while(t.elapsed() < p.until * 1000)
			{
				live::Situation(p.what, &Read, &Say);
				if(t.elapsed() > 3500 && t.elapsed() < 5000)
					live::Hush();
				usleep(15000);
			}
		QElapsedTimer end;
		end.start();
		fflush(stdout);
	}
	printf("%d bad\n", bad);
	return bad;
}

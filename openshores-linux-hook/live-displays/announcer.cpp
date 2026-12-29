#include "announcer.h"
#include "wavfile.h"

#include <QRandomGenerator>
#include <QSet>
#include <cstring>
#include <dlfcn.h>

// voices/voices.pak, in the library itself: the hook launcher copies only that.
#ifdef _WIN32
__asm__(".section .rdata,\"dr\"\n.balign 16\n.global live_voices\nlive_voices:\n.incbin \"" LIVE_VOICES "\"\n"
		".global live_voices_end\nlive_voices_end:\n.byte 0\n.text\n");
#else
__asm__(".section .rodata\n.balign 16\n.global live_voices\n.hidden live_voices\nlive_voices:\n.incbin \"" LIVE_VOICES "\"\n"
		".global live_voices_end\n.hidden live_voices_end\nlive_voices_end:\n.byte 0\n.previous\n");
#endif
extern "C" const char live_voices[], live_voices_end[];

namespace live {

bool Announcer::May(const QString& line, double now, double pause)
{
	const auto before = m_Said.constFind(line);
	if(before != m_Said.constEnd() && now - *before < pause)
		return false;
	m_Said[line] = now;
	return true;
}

QStringList Announcer::Look(const Scene& scene, const State& s, double now)
{
	QStringList said;
	if(!scene.known)
		return said;
	const Damage& d = s.damage;
	const auto step = [](int percent, std::initializer_list<int> steps) {
		int at = 100;
		for(const int x : steps)
			if(percent <= x)
				at = x;
		return at; };
	const auto shields = [&] { return !s.shieldsUp || scene.shields < 0 ? 100 : step(int(scene.shields * 100), { 50, 20 }); };
	const auto kind = [](const QString& name) -> QString {
		if(name.startsWith("MANEUVER")) return "drive-damaged";
		if(name.startsWith("POWER PLANT")) return "power-damaged";
		if(name.startsWith("WEAPON") || name.startsWith("PDC")) return "weapons-damaged";
		if(name == "SENSORS") return "sensors-damaged";
		if(name.startsWith("FTL")) return "ftl-damaged";
		return QString(); };

	if(scene.ship != m_Then.ship)
	{
		// Another ship: what is so already is no news. Its state takes a moment to arrive.
		m_Then = scene;
		m_Was = s;
		m_Aboard = now;
		m_Fighting = false;
		m_Fought = -1;
		m_Hurt.clear();
		Say(said, "aboard", now, 120);
	}
	if(now - m_Aboard < 3)
	{
		m_Then = scene;
		m_Was = s;
		m_Hull = step(d.hull, { 75, 50, 25, 10 });
		m_Fuel = s.usesFuel ? step(s.fuel, { 25, 10 }) : 100;
		m_Shields = shields();
		for(const Hurt& h : d.hurt)
			m_Hurt << kind(h.name);
		return said;
	}

	// What can kill, first.
	const int hull = step(d.hull, { 75, 50, 25, 10 });
	if(hull < m_Hull)
		Say(said, QString("hull-%1").arg(hull), now, 0);
	if(hull < m_Hull || d.hull > m_Hull + 5)		// Repaired: it may be told of again.
		m_Hull = hull;
	if(d.airless.size() > m_Was.damage.airless.size())
		Say(said, "decompression", now, 45);
	if(m_Was.lifeSupport && !s.lifeSupport)
		Say(said, "life-support", now, 60);
	if(m_Was.powerPlant && !s.powerPlant)
		Say(said, "power-lost", now, 60);
	if(scene.missile && !m_Then.missile)
		Say(said, "missile", now, 12);

	// The fight.
	const bool fighting = scene.hit || scene.weapons || scene.turrets || scene.missile;
	if(scene.hit && !m_Then.hit)
		Say(said, "incoming-fire", now, m_Fighting ? 60 : 5);
	if(m_Was.shieldUnits > 0 && s.shieldUnits > 0 && m_Was.shieldsUp != s.shieldsUp)
	{
		Say(said, s.shieldsUp ? "shields-up" : "shields-down", now, 8);
		m_Shields = shields();
	}
	else if(s.shieldsUp)
	{
		const int left = shields();
		if(left < m_Shields)
			Say(said, left == 50 ? "shields-half" : "shields-low", now, 30);
		if(left < m_Shields || scene.shields * 100 > m_Shields + 10)
			m_Shields = left;
	}
	QSet<QString> hurt;
	for(const Hurt& h : d.hurt)
	{
		const QString what = kind(h.name);
		if(what.isEmpty())
			continue;
		hurt << what;
		if(!m_Hurt.contains(what))
			Say(said, what, now, 60);
	}
	m_Hurt = hurt;
	if(scene.hostiles > m_Then.hostiles && !m_Fighting)
		Say(said, "hostile", now, 60);
	if(scene.weapons && !m_Then.weapons)
		Say(said, "weapons", now, 90);
	if(scene.turrets && !m_Then.turrets)
		Say(said, "turrets", now, 60);
	if(fighting)
	{
		m_Fighting = true;
		m_Fought = now;
	}
	else if(m_Fighting && now - m_Fought > 15)
	{
		m_Fighting = false;
		Say(said, "combat-over", now, 0);
	}

	// The voyage.
	if(s.alert != m_Was.alert)
		m_Settled = now;
	const int fuel = s.usesFuel ? step(s.fuel, { 25, 10 }) : 100;
	if(fuel < m_Fuel)
		Say(said, QString("fuel-%1").arg(fuel), now, 0);
	if(fuel < m_Fuel || s.fuel > m_Fuel + 5)
		m_Fuel = fuel;
	const bool hot = s.warp == DriveHot || s.wormhole == DriveHot, was = m_Was.warp == DriveHot || m_Was.wormhole == DriveHot;
	if(s.warp == DriveHot && m_Was.warp != DriveHot)
		Say(said, "warp-on", now, 10);
	if(was && !hot && m_Was.warp == DriveHot)
		Say(said, "warp-off", now, 10);
	if(s.alert != m_Was.alert)
		Say(said, s.alert == Red ? "alert-red" : s.alert == Yellow ? "alert-yellow" : "alert-green", now, 20);

	m_Then = scene;
	m_Was = s;
	return said;
}

// ------------------------------------------------------------------- playing them
// With the OpenAL that the game has loaded and set up; without it the announcer is silent.

namespace {

struct Clip { const char* data; unsigned int size; };
int g_rate = 0;

const QHash<QString, Clip>& Clips()
{
	static QHash<QString, Clip> clips;
	const size_t all = live_voices_end - live_voices;
	if(!clips.isEmpty() || all < 16 || memcmp(live_voices, "OSVOICE2", 8))
		return clips;
	quint32 head[2];
	memcpy(head, live_voices + 8, sizeof head);
	g_rate = int(head[1]);
	for(quint32 i = 0; i < head[0] && 16 + 40 * size_t(i + 1) <= all; i++)
	{
		const char* entry = live_voices + 16 + 40 * i;
		quint32 at[2];
		memcpy(at, entry + 32, sizeof at);
		if(size_t(at[0]) + at[1] <= all)
			clips.insert(QString::fromLatin1(entry, int(strnlen(entry, 32))), Clip{ live_voices + at[0], at[1] });
	}
	return clips;
}

// IMA ADPCM as in a WAV file, in blocks of 1024 bytes: a sample and a step, then 4 bits for each sample.
QByteArray Unpack(const Clip& c)
{
	static const int steps[89] = { 7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 21, 23, 25, 28, 31, 34, 37, 41, 45, 50, 55, 60, 66, 73, 80, 88, 97, 107, 118, 130, 143,
			157, 173, 190, 209, 230, 253, 279, 307, 337, 371, 408, 449, 494, 544, 598, 658, 724, 796, 876, 963, 1060, 1166, 1282, 1411, 1552, 1707, 1878, 2066, 2272,
			2499, 2749, 3024, 3327, 3660, 4026, 4428, 4871, 5358, 5894, 6484, 7132, 7845, 8630, 9493, 10442, 11487, 12635, 13899, 15289, 16818, 18500, 20350, 22385,
			24623, 27086, 29794, 32767 };
	static const int turns[8] = { -1, -1, -1, -1, 2, 4, 6, 8 };
	QByteArray sound;
	sound.reserve(int(c.size) * 4);
	const auto put = [&](int v) {
		const qint16 s = qint16(v);
		sound.append(reinterpret_cast<const char*>(&s), 2); };
	for(unsigned int at = 0; at + 4 <= c.size; at += 1024)
	{
		const unsigned char* b = reinterpret_cast<const unsigned char*>(c.data) + at;
		const unsigned int end = qMin(1024u, c.size - at);
		int value = qint16(b[0] | b[1] << 8), step = qBound(0, int(b[2]), 88);
		put(value);
		for(unsigned int i = 4; i < end; i++)
			for(const int code : { b[i] & 15, b[i] >> 4 })
			{
				const int size = steps[step];
				const int change = (size >> 3) + (code & 1 ? size >> 2 : 0) + (code & 2 ? size >> 1 : 0) + (code & 4 ? size : 0);
				value = qBound(-32768, code & 8 ? value - change : value + change, 32767);
				step = qBound(0, step + turns[code & 7], 88);
				put(value);
			}
	}
	return sound;
}

// The recordings of a line: names in voices.pak, or files of a pack.
QStringList Takes(const Voice& voice, const QString& line)
{
	QStringList takes;
	if(voice.folder.isEmpty())
	{
		const QString name = voice.name + "/" + line;
		for(QString n = name; Clips().contains(n); n = name + "~" + QString::number(takes.size()))
			takes << n;
		return takes;
	}
	for(const QFileInfo& f : QDir(voice.folder).entryInfoList(QStringList("*.wav"), QDir::Files | QDir::Readable, QDir::Name))
		if(IsFor(f.completeBaseName(), line))
			takes << f.filePath();
	return takes;
}

// One of them, not the one taken last time.
QString Pick(const QStringList& takes)
{
	static QHash<QString, QString> last;
	QStringList others = takes;
	if(takes.size() > 1)
		others.removeAll(last.value(takes.first()));
	const QString take = others[QRandomGenerator::global()->bounded(others.size())];
	last[takes.first()] = take;
	return take;
}

QByteArray Load(const Voice& voice, const QString& take, int* rate, QString* error)
{
	if(voice.folder.isEmpty())
	{
		*rate = g_rate;
		return Unpack(Clips().value(take, Clip{ 0, 0 }));
	}
	QFile f(take);
	QByteArray sound;
	if(f.size() > kMostBytes || !f.open(QIODevice::ReadOnly))
		*error = f.size() > kMostBytes ? "too large" : f.errorString();
	else if(ReadWav(f.readAll(), &sound, rate, error))
		Level(&sound, *rate);
	return sound;
}

struct Sound
{
	void* (*context)() = 0;
	void (*genSources)(int, unsigned int*) = 0;
	void (*genBuffers)(int, unsigned int*) = 0;
	void (*bufferData)(unsigned int, int, const void*, int, int) = 0;
	void (*sourcei)(unsigned int, int, int) = 0;
	void (*sourcef)(unsigned int, int, float) = 0;
	void (*getSourcei)(unsigned int, int, int*) = 0;
	void (*play)(unsigned int) = 0;
	void (*stop)(unsigned int) = 0;
	int (*error)() = 0;
	bool Find()
	{
		const auto get = [](const char* name, void* to) {
			void* at = dlsym(RTLD_DEFAULT, name);
			memcpy(to, &at, sizeof at);
			return at != 0; };
		return get("alcGetCurrentContext", &context) && get("alGenSources", &genSources) && get("alGenBuffers", &genBuffers) && get("alBufferData", &bufferData) &&
				get("alSourcei", &sourcei) && get("alSourcef", &sourcef) && get("alGetSourcei", &getSourcei) && get("alSourcePlay", &play) &&
				get("alSourceStop", &stop) && get("alGetError", &error);
	}
};
enum { kRelative = 0x202, kLooping = 0x1007, kBuffer = 0x1009, kGain = 0x100A, kState = 0x1010, kPlaying = 0x1012, kMono16 = 0x1101 };

struct Waiting { QString line; double since; int rank; };

int RankOf(const QString& line)
{
	static const QStringList first = { "hull-10", "hull-25", "missile", "decompression", "life-support", "power-lost", "incoming-fire", "shields-down", "hull-50", "shields-low" };
	const int at = first.indexOf(line);
	return at < 0 ? first.size() : at;
}

} // namespace

QByteArray Recording(const QString& voice, const QString& line, int* rate)
{
	const Clip c = Clips().value(voice + "/" + line, Clip{ 0, 0 });
	*rate = g_rate;
	return Unpack(c);
}

static bool g_speaking = false;
bool Speaking() { return g_speaking; }

void Speak(const Voice& voice, const QStringList& lines, double now, void (*log)(const char*, ...))
{
	static Sound al;
	static int found = -1;
	static void* context = 0;
	static unsigned int source = 0;
	static QHash<QString, unsigned int> buffers;
	static QList<Waiting> waiting;
	static QString speaking;
	static QSet<QString> silent;		// Files that can't be played: told of once.
	static int saying = 0;
	if(found < 0)
	{
		found = al.Find();
		if(!found)
			log("the announcer is silent: the game has no OpenAL");
	}
	if(!found)
		return;
	if(voice.name == "off" || voice.volume <= 0)
	{
		if(source && context && context == al.context())
			al.stop(source);
		waiting.clear();
		g_speaking = false;
		return;
	}
	void* current = al.context();
	if(!current)
		return;
	if(current != context)
	{
		context = current;
		buffers.clear();
		source = 0;
		al.error();
		al.genSources(1, &source);
		if(al.error() || !source)
		{
			log("the announcer is silent: no sound source is free");
			found = 0;
			return;
		}
		al.sourcei(source, kRelative, 1);		// In the player's head, wherever they look.
		al.sourcei(source, kLooping, 0);
	}
	const QString who = voice.name + "\n" + voice.folder;
	if(speaking != who)
	{
		// Another announcer takes over.
		al.stop(source);
		waiting.clear();
		speaking = who;
	}
	for(const QString& l : lines)
		if(!Takes(voice, l).isEmpty())		// Else it stays silent, and cuts nothing off.
			waiting << Waiting{ l, now, RankOf(l) };
	std::stable_sort(waiting.begin(), waiting.end(), [](const Waiting& a, const Waiting& b) { return a.rank < b.rank; });
	al.sourcef(source, kGain, voice.volume);
	int state = 0;
	al.getSourcei(source, kState, &state);
	g_speaking = state == kPlaying;
	if(state == kPlaying)
	{
		// What can kill cuts off a joke.
		const int kDeadly = 5;
		if(waiting.isEmpty() || waiting.first().rank > kDeadly || saying <= kDeadly)
			return;
		al.stop(source);
	}
	while(!waiting.isEmpty())
	{
		const Waiting w = waiting.takeFirst();
		if(now - w.since > 9)
			continue;
		const QStringList takes = Takes(voice, w.line);
		if(takes.isEmpty())
			continue;
		const QString take = Pick(takes);
		// A pack may be changed during a game.
		const QString name = voice.folder.isEmpty() ? take : take + "\n" + QString::number(QFileInfo(take).lastModified().toMSecsSinceEpoch());
		if(silent.contains(name))
			continue;
		unsigned int& buffer = buffers[name];
		al.error();
		if(!buffer)
		{
			int rate = 0;
			QString error;
			const QByteArray sound = Load(voice, take, &rate, &error);
			if(sound.isEmpty())
			{
				log("the announcer: %s can't be played: %s", qPrintable(QFileInfo(take).fileName()), qPrintable(error));
				silent << name;
				continue;
			}
			al.genBuffers(1, &buffer);
			al.bufferData(buffer, kMono16, sound.constData(), sound.size(), rate);
		}
		saying = w.rank;
		al.sourcei(source, kBuffer, int(buffer));
		al.play(source);
		if(const int error = al.error())
			log("the announcer: OpenAL error 0x%x at %s", error, qPrintable(w.line));
		return;
	}
}

} // namespace live

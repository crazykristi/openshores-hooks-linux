#include "music.h"
#include "wavfile.h"

#include <QDateTime>
#include <QDir>
#include <QHash>
#include <QRandomGenerator>
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstring>
#include <dlfcn.h>
#include <map>
#include <memory>
#include <mutex>
#include <thread>

#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wall"
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wunused-value"
#pragma GCC diagnostic ignored "-Wmaybe-uninitialized"
#define DR_MP3_IMPLEMENTATION
#define DR_MP3_NO_STDIO
#define DRMP3_API static
#include "thirdparty/dr_mp3.h"
#define DR_FLAC_IMPLEMENTATION
#define DR_FLAC_NO_STDIO
#define DRFLAC_API static
#include "thirdparty/dr_flac.h"
#define STB_VORBIS_NO_STDIO
#define STB_VORBIS_NO_PUSHDATA_API
#define STBVDEF static
#include "thirdparty/stb_vorbis.c"
#undef L
#undef C
#undef R
#pragma GCC diagnostic pop

namespace live {

QString Mood::Look(const Scene& scene, const State& s, double now)
{
	if(scene.known && (scene.hit || scene.weapons || scene.turrets || scene.missile))
		m_Fought = now;
	if(now - m_Fought < 20)
		return "combat";
	if(scene.known && (s.alert != Green || scene.hostiles > 0))
		return "danger";
	return s.warp == DriveHot || s.wormhole == DriveHot ? "warp" : "ship";
}

namespace {

typedef void (*LogFn)(const char*, ...);

double Clock() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }

// ------------------------------------------------------------------- a file

// Two channels of 16 bits, bit by bit.
class Track
{
public:
	~Track()
	{
		if(m_Mp3Open)
			drmp3_uninit(&m_Mp3);
		if(m_Flac)
			drflac_close(m_Flac);
		if(m_Ogg)
			stb_vorbis_close(m_Ogg);
	}

	bool Open(const QString& path, QString* error)
	{
		QFile f(path);
		if(f.size() > (qint64(400) << 20))
		{
			*error = "too large";
			return false;
		}
		if(!f.open(QIODevice::ReadOnly))
		{
			*error = f.errorString();
			return false;
		}
		m_Data = f.readAll();
		*error = "not a WAV, MP3, FLAC or Ogg Vorbis file";
		quint32 channels = 0;
		const QByteArray inside = live::Mp3InWav(m_Data);
		if(!inside.isEmpty())
			m_Data = inside;
		if(m_Data.startsWith("RIFF"))
			channels = OpenWav();
		else if(m_Data.startsWith("fLaC"))
		{
			m_Flac = drflac_open_memory(m_Data.constData(), size_t(m_Data.size()), 0);
			if(m_Flac)
			{
				channels = m_Flac->channels;
				rate = int(m_Flac->sampleRate);
				m_Length = qint64(m_Flac->totalPCMFrameCount);
			}
		}
		else if(m_Data.startsWith("OggS"))
		{
			int why = 0;
			m_Ogg = stb_vorbis_open_memory(reinterpret_cast<const unsigned char*>(m_Data.constData()), m_Data.size(), &why, 0);
			if(m_Ogg)
			{
				const stb_vorbis_info info = stb_vorbis_get_info(m_Ogg);
				channels = quint32(info.channels);
				rate = int(info.sample_rate);
				m_Length = stb_vorbis_stream_length_in_samples(m_Ogg);
			}
			else
				*error = "not Ogg Vorbis (Opus can't be read)";
		}
		else if((!inside.isEmpty() || path.endsWith(".mp3", Qt::CaseInsensitive) || m_Data.startsWith("ID3")) && drmp3_init_memory(&m_Mp3, m_Data.constData(), size_t(m_Data.size()), 0))
		{
			m_Mp3Open = true;
			channels = m_Mp3.channels;
			rate = int(m_Mp3.sampleRate);
		}
		if(channels < 1 || channels > 8 || rate < 4000 || rate > 192000)
			return false;
		m_Channels = int(channels);
		Measure();
		return true;
	}

	// How many it got; 0 at the end.
	int Read(qint16* to, int frames)
	{
		if(m_Channels == 2)
			return Raw(to, frames);
		m_Block.resize(frames * m_Channels);
		const int got = Raw(m_Block.data(), frames);
		for(int i = 0; i < got; i++)
		{
			to[2 * i] = m_Block[i * m_Channels];
			to[2 * i + 1] = m_Block[i * m_Channels + (m_Channels > 1)];
		}
		return got;
	}

	int rate = 0;
	float level = 1;		// Makes all about as loud.

private:
	quint32 OpenWav()
	{
		const uchar* f = reinterpret_cast<const uchar*>(m_Data.constData());
		const qint64 size = m_Data.size();
		const auto u16 = [f](qint64 at) { return quint32(f[at] | f[at + 1] << 8); };
		const auto u32 = [&](qint64 at) { return u16(at) | u16(at + 2) << 16; };
		quint32 kind = 0, channels = 0, bits = 0;
		for(qint64 at = 12; at + 8 <= size;)
		{
			const qint64 length = qMin<qint64>(u32(at + 4), size - at - 8);
			if(!memcmp(f + at, "fmt ", 4) && length >= 16)
			{
				kind = u16(at + 8);
				channels = u16(at + 10);
				rate = int(qMin(u32(at + 12), 1000000u));
				bits = u16(at + 22);
				if(kind == 0xFFFE && length >= 26)
					kind = u16(at + 32);
			}
			else if(!memcmp(f + at, "data", 4))
			{
				if(!((kind == 1 && (bits == 16 || bits == 24 || bits == 32)) || (kind == 3 && bits == 32)) || !channels || channels > 8)
					return 0;
				m_Wide = int(bits / 8);
				m_Float = kind == 3;
				m_From = at + 8;
				m_Length = length / (m_Wide * int(channels));
				return m_Length ? channels : 0;
			}
			at += 8 + length + (length & 1);
		}
		return 0;
	}

	int Raw(qint16* to, int frames)
	{
		if(m_Mp3Open)
			return int(drmp3_read_pcm_frames_s16(&m_Mp3, drmp3_uint64(frames), to));
		if(m_Flac)
			return int(drflac_read_pcm_frames_s16(m_Flac, drflac_uint64(frames), to));
		if(m_Ogg)
			return stb_vorbis_get_samples_short_interleaved(m_Ogg, m_Channels, to, frames * m_Channels);
		const int count = int(qMin<qint64>(frames, m_Length - m_At));
		const uchar* p = reinterpret_cast<const uchar*>(m_Data.constData()) + m_From + m_At * m_Wide * m_Channels;
		for(int i = 0; i < count * m_Channels; i++, p += m_Wide)
			if(m_Float)
			{
				float x;
				memcpy(&x, p, 4);
				to[i] = std::isfinite(x) ? qint16(qBound(-32767.f, x * 32767, 32767.f)) : qint16(0);
			}
			else
				to[i] = qint16(p[m_Wide - 2] | p[m_Wide - 1] << 8);		// The highest bytes.
		m_At += count;
		return count;
	}

	bool Seek(qint64 to)
	{
		if(m_Mp3Open)
			return drmp3_seek_to_pcm_frame(&m_Mp3, drmp3_uint64(to));
		if(m_Flac)
			return drflac_seek_to_pcm_frame(m_Flac, drflac_uint64(to));
		if(m_Ogg)
			return to ? stb_vorbis_seek(m_Ogg, unsigned(to)) : stb_vorbis_seek_start(m_Ogg);
		m_At = to;
		return true;
	}

	// Listens to some places of it. An MP3 doesn't tell its length without reading it all: there only its first minute.
	void Measure()
	{
		const int part = rate / 2, places = 10;
		const qint64 length = m_Mp3Open ? qint64(rate) * 60 : m_Length;
		QVector<qint16> block(part * m_Channels);
		double sum = 0;
		qint64 count = 0;
		for(int i = 0; i < places; i++)
		{
			if(length > part && !Seek((length - part) * i / places))
				break;
			const int got = Raw(block.data(), part) * m_Channels;
			for(int k = 0; k < got; k++)
				sum += double(block[k]) * block[k];
			count += got;
		}
		Seek(0);
		const double loud = std::sqrt(sum / qMax<qint64>(1, count)) / 32768;
		level = float(loud > 1e-4 ? qBound(.1, .1 / loud, 1.6) : 1);		// To -20 dB.
	}

	QByteArray m_Data;
	drmp3 m_Mp3;
	bool m_Mp3Open = false, m_Float = false;
	drflac* m_Flac = 0;
	stb_vorbis* m_Ogg = 0;
	int m_Channels = 0, m_Wide = 0;
	qint64 m_From = 0, m_Length = 0, m_At = 0;
	QVector<qint16> m_Block;
};

// ------------------------------------------------------------------- the sound output

struct Al
{
	void* (*open)(const char*) = 0;
	void* (*create)(void*, const int*) = 0;
	char (*use)(void*) = 0;
	void (*destroy)(void*) = 0;
	char (*close)(void*) = 0;
	void (*genSources)(int, unsigned int*) = 0;
	void (*deleteSources)(int, const unsigned int*) = 0;
	void (*genBuffers)(int, unsigned int*) = 0;
	void (*deleteBuffers)(int, const unsigned int*) = 0;
	void (*bufferData)(unsigned int, int, const void*, int, int) = 0;
	void (*queue)(unsigned int, int, const unsigned int*) = 0;
	void (*unqueue)(unsigned int, int, unsigned int*) = 0;
	void (*sourcei)(unsigned int, int, int) = 0;
	void (*sourcef)(unsigned int, int, float) = 0;
	void (*getSourcei)(unsigned int, int, int*) = 0;
	void (*play)(unsigned int) = 0;
	void (*pause)(unsigned int) = 0;
	void (*stop)(unsigned int) = 0;
	bool Find()
	{
		const auto get = [](const char* name, void* to) {
			void* at = dlsym(RTLD_DEFAULT, name);
			memcpy(to, &at, sizeof at);
			return at != 0; };
		return get("alcOpenDevice", &open) && get("alcCreateContext", &create) && get("alcSetThreadContext", &use) && get("alcDestroyContext", &destroy) &&
				get("alcCloseDevice", &close) && get("alGenSources", &genSources) && get("alDeleteSources", &deleteSources) && get("alGenBuffers", &genBuffers) &&
				get("alDeleteBuffers", &deleteBuffers) && get("alBufferData", &bufferData) && get("alSourceQueueBuffers", &queue) &&
				get("alSourceUnqueueBuffers", &unqueue) && get("alSourcei", &sourcei) && get("alSourcef", &sourcef) && get("alGetSourcei", &getSourcei) &&
				get("alSourcePlay", &play) && get("alSourcePause", &pause) && get("alSourceStop", &stop);
	}
};
enum { kRelativeTo = 0x202, kGainOf = 0x100A, kMaxGain = 0x100E, kStateOf = 0x1010, kIsPlaying = 0x1012, kQueued = 0x1015, kProcessed = 0x1016, kStereo16 = 0x1103, kDirect = 0x1033 };

const int kBuffers = 6;
const double kBufferSeconds = .5;		// Three seconds are ready.

// ------------------------------------------------------------------- a situation's music

struct Player
{
	QStringList files, deck;
	QString playing;
	std::unique_ptr<Track> track;
	unsigned int source = 0;
	QVector<unsigned int> all, spare;
	float gain = 0;
	bool paused = true, broken = false;
	double heard = 0;
};

class Music
{
public:
	Music(MusicSettings (*read)(), LogFn log) : m_Read(read), m_Log(log) {}

	void Run(std::atomic<bool>& stop, std::mutex& lock, QString& wanted, double& told, std::atomic<double>& hushed)
	{
		if(!m_Al.Find())
		{
			m_Log("no music: the game's sound library is too old");
			return;
		}
		void *device = 0, *context = 0;
		double last = Clock(), looked = -100, since = 0;
		QString now, next;
		bool failed = false, first = true;
		while(!stop)
		{
			const double t = Clock(), step = t - last;
			last = t;
			if(t - looked > 2)
			{
				looked = t;
				m_Settings = m_Read();
				Look();
			}
			QString asked;
			double at;
			{
				std::lock_guard<std::mutex> hold(lock);
				asked = wanted;
				at = told;
			}
			// What is urgent at once; calmer again only when it stays so.
			const int rank = Rank(asked), was = Rank(now);
			if(asked != next)
			{
				next = asked;
				since = t;
			}
			if(first)
				now = asked;
			first = false;
			if(asked != now && (rank < was ? rank < 2 || t - since > 2 : t - since > 4))
				now = asked;
			const bool on = m_Settings.volume > 0 && t - at < 30 && Any();
			if(on && !device && !failed)
			{
				device = m_Al.open(0);
				context = device ? m_Al.create(device, 0) : 0;
				if(!context || !m_Al.use(context))
				{
					failed = true;
					m_Log("no music: no sound output");
				}
			}
			if(context && !failed)
				Play(on ? Of(now) : QString("-"), now, t, step, t - hushed < .4);
			std::this_thread::sleep_for(std::chrono::milliseconds(context ? 40 : 200));
		}
		for(auto& p : m_Players)
			Close(*p.second);
		if(context)
		{
			m_Al.use(0);
			m_Al.destroy(context);
		}
		if(device)
			m_Al.close(device);
	}

private:
	static int Rank(const QString& s)
	{
		const int at = Situations().indexOf(s);
		return at < 0 ? 99 : at;
	}

	// The files that there are; read again when they change.
	void Look()
	{
		QStringList all = Situations();
		all << QString();
		for(const QString& s : all)
		{
			QStringList files;
			if(!m_Settings.folder.isEmpty())
				for(const QFileInfo& f : QDir(m_Settings.folder + "/" + s).entryInfoList({ "*.mp3", "*.ogg", "*.oga", "*.flac", "*.wav" }, QDir::Files | QDir::Readable, QDir::Name))
					if(!m_Bad.contains(f.filePath() + f.lastModified().toString(Qt::ISODateWithMs)))
						files << f.filePath();
			m_Files[s] = files;
		}
	}

	bool Any() const
	{
		for(const QStringList& f : m_Files)
			if(!f.isEmpty())
				return true;
		return false;
	}

	// Whose music it is: one without any has that for everywhere.
	QString Of(const QString& situation) const { return m_Files.value(situation).isEmpty() ? QString() : situation; }

	Player& For(const QString& s)
	{
		std::unique_ptr<Player>& p = m_Players[s];
		if(!p)
			p.reset(new Player);
		return *p;
	}

	void Close(Player& p)
	{
		if(p.source)
		{
			m_Al.stop(p.source);
			m_Al.deleteSources(1, &p.source);
			m_Al.deleteBuffers(p.all.size(), p.all.constData());
		}
		p = Player();
	}

	bool Next(Player& p)
	{
		for(int tries = 0; tries < 200; tries++)
		{
			for(int i = p.deck.size() - 1; i >= 0; i--)
				if(!p.files.contains(p.deck[i]))
					p.deck.removeAt(i);
			if(p.deck.isEmpty())
			{
				p.deck = p.files;
				for(int i = p.deck.size() - 1; i > 0; i--)
					p.deck.swapItemsAt(i, QRandomGenerator::global()->bounded(i + 1));
				if(p.deck.size() > 1 && p.deck.first() == p.playing)
					p.deck.move(0, p.deck.size() - 1);
			}
			if(p.deck.isEmpty())
				return false;
			const QString path = p.deck.takeFirst();
			QString error;
			std::unique_ptr<Track> track(new Track);
			if(track->Open(path, &error))
			{
				p.track = std::move(track);
				p.playing = path;
				return true;
			}
			m_Log("music: %s can't be played: %s", qPrintable(QFileInfo(path).fileName()), qPrintable(error));
			m_Bad << path + QFileInfo(path).lastModified().toString(Qt::ISODateWithMs);
			p.files.removeAll(path);
			Look();
		}
		return false;
	}

	void Fill(Player& p)
	{
		int done = 0;
		m_Al.getSourcei(p.source, kProcessed, &done);
		while(done-- > 0)
		{
			unsigned int b = 0;
			m_Al.unqueue(p.source, 1, &b);
			p.spare << b;
		}
		for(int filled = 0; !p.spare.isEmpty() && filled < 3; filled++)		// The first ones at once, the others after.
		{
			if(!p.track && !Next(p))
				return;
			const int frames = int(p.track->rate * kBufferSeconds);
			m_Block.resize(frames * 2);
			const int got = p.track->Read(m_Block.data(), frames);
			if(got > 0)
			{
				const float level = p.track->level;
				for(int i = 0; i < got * 2; i++)
					m_Block[i] = qint16(qBound(-32767.f, m_Block[i] * level, 32767.f));
				const unsigned int b = p.spare.takeLast();
				m_Al.bufferData(b, kStereo16, m_Block.constData(), got * 4, p.track->rate);
				m_Al.queue(p.source, 1, &b);
				p.broken = false;
			}
			if(got < frames)
			{
				// One without any sound in it doesn't go round for ever.
				if(got <= 0 && p.broken)
					return;
				p.broken = got <= 0;
				p.track.reset();
			}
		}
	}

	void Play(const QString& whose, const QString& situation, double t, double step, bool hush)
	{
		if(whose != "-")
			For(whose).files = m_Files.value(whose);
		for(auto i = m_Players.begin(); i != m_Players.end();)
		{
			Player& p = *i->second;
			const bool on = i->first == whose;
			// A track that isn't there any more stops; another volume or another folder is followed.
			if(!on && p.gain <= 0)
			{
				if(!p.paused)
				{
					m_Al.pause(p.source);
					p.paused = true;
				}
				if(t - p.heard > 600)
				{
					Close(p);
					i = m_Players.erase(i);
					continue;
				}
				++i;
				continue;
			}
			p.heard = t;
			if(on && !p.playing.isEmpty() && !p.files.contains(p.playing))
			{
				Close(p);
				p.files = m_Files.value(whose);
			}
			if(!p.source)
			{
				m_Al.genSources(1, &p.source);
				p.all.resize(kBuffers);
				m_Al.genBuffers(kBuffers, p.all.data());
				p.spare = p.all;
				m_Al.sourcei(p.source, kRelativeTo, 1);
				m_Al.sourcei(p.source, kDirect, 1);		// Left stays left, as it was recorded.
			}
			const QString was = p.playing;
			Fill(p);
			if(p.playing != was)
				m_Log("music: %s (%s)", qPrintable(QFileInfo(p.playing).fileName()), qPrintable(situation.isEmpty() ? QString("anywhere") : situation));
			// The volume as the ear has it.
			const float full = m_Settings.volume * m_Settings.volume, target = on ? full * (hush ? .4f : 1) : 0;
			const double seconds = !on ? (Rank(whose) < 2 ? 1.2 : 3) : hush ? .5 : Rank(whose) < 2 ? 1 : 3;
			const float change = float(qMin(step, .2) / seconds) * qMax(full, .05f);
			p.gain = p.gain < target ? qMin(target, p.gain + change) : qMax(target, p.gain - change);
			m_Al.sourcef(p.source, kGainOf, p.gain);
			int state = 0, queued = 0;
			m_Al.getSourcei(p.source, kStateOf, &state);
			m_Al.getSourcei(p.source, kQueued, &queued);
			if(state != kIsPlaying && queued)
				m_Al.play(p.source);
			p.paused = false;
			++i;
		}
	}

	MusicSettings (*m_Read)();
	LogFn m_Log;
	Al m_Al;
	MusicSettings m_Settings;
	QHash<QString, QStringList> m_Files;
	QStringList m_Bad;
	std::map<QString, std::unique_ptr<Player>> m_Players;
	QVector<qint16> m_Block;
};

// ------------------------------------------------------------------- its thread

std::atomic<bool> g_stop(false);
std::atomic<double> g_hushed(-100);
std::mutex g_lock, g_endLock;
std::condition_variable g_end;
bool g_ended = false;
QString* g_wanted = 0;
double g_told = 0;

// Before the libraries go down with the game.
void End()
{
	g_stop = true;
	std::unique_lock<std::mutex> hold(g_endLock);
	g_end.wait_for(hold, std::chrono::milliseconds(1500), [] { return g_ended; });
}

} // namespace

void Hush() { g_hushed = Clock(); }

void Situation(const QString& situation, MusicSettings (*read)(), void (*log)(const char*, ...))
{
	{
		std::lock_guard<std::mutex> hold(g_lock);
		if(!g_wanted)
			g_wanted = new QString(situation);
		*g_wanted = situation;
		g_told = Clock();
	}
	static bool started = false;
	if(started)
		return;
	started = true;
	std::thread([read, log] {
		{
			Music music(read, log);
			music.Run(g_stop, g_lock, *g_wanted, g_told, g_hushed);
		}
		std::lock_guard<std::mutex> hold(g_endLock);
		g_ended = true;
		g_end.notify_all();
	}).detach();
	atexit(&End);
}

} // namespace live

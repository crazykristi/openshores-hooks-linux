// Voice packs: a folder with a WAV file for each line, "incoming-fire.wav", and others for the same line,
// "incoming-fire-2.wav". Used by the announcer and by the hook launcher, which makes them. Only Qt.
#ifndef LIVE_WAVFILE_H
#define LIVE_WAVFILE_H

#include <QtCore>
#include <cmath>
#include <cstring>

namespace live {

enum { kMostSeconds = 60, kMostBytes = 60 << 20 };

// "Incoming_fire-2" is one of the files for "incoming-fire".
inline bool IsFor(const QString& stem, const QString& line)
{
	QString s = stem.trimmed().toLower();
	s.replace('_', '-').replace(' ', '-');
	if(!s.startsWith(line))
		return false;
	s = s.mid(line.size());
	if(s.isEmpty())
		return true;
	if(s.size() < 2 || s.size() > 4 || s[0] != '-')
		return false;
	for(int i = 1; i < s.size(); i++)
		if(s[i] < '0' || s[i] > '9')
			return false;
	return true;
}

// Some WAV files have MP3 inside: that, or nothing.
inline QByteArray Mp3InWav(const QByteArray& file)
{
	const uchar* f = reinterpret_cast<const uchar*>(file.constData());
	const qint64 size = file.size();
	const auto u32 = [f](qint64 at) { return quint32(f[at]) | quint32(f[at + 1]) << 8 | quint32(f[at + 2]) << 16 | quint32(f[at + 3]) << 24; };
	if(size < 12 || memcmp(f, "RIFF", 4) || memcmp(f + 8, "WAVE", 4))
		return QByteArray();
	bool mp3 = false;
	for(qint64 at = 12; at + 8 <= size;)
	{
		const qint64 length = qMin<qint64>(u32(at + 4), size - at - 8);
		if(!memcmp(f + at, "fmt ", 4) && length >= 16)
			mp3 = f[at + 8] == 0x55 && !f[at + 9];
		else if(!memcmp(f + at, "data", 4))
			return mp3 ? file.mid(int(at + 8), int(length)) : QByteArray();
		at += 8 + length + (length & 1);
	}
	return QByteArray();
}

// Uncompressed WAV of any kind to one channel of 16 bits.
inline bool ReadWav(const QByteArray& file, QByteArray* sound, int* rate, QString* error)
{
	const uchar* f = reinterpret_cast<const uchar*>(file.constData());
	const qint64 size = file.size();
	const auto u16 = [f](qint64 at) { return quint32(f[at] | f[at + 1] << 8); };
	const auto u32 = [&](qint64 at) { return u16(at) | u16(at + 2) << 16; };
	const auto fail = [error](const char* why) { *error = why; return false; };
	if(size < 12 || memcmp(f, "RIFF", 4) || memcmp(f + 8, "WAVE", 4))
		return fail("not a WAV file");
	quint32 kind = 0, channels = 0, bits = 0;
	for(qint64 at = 12; at + 8 <= size;)
	{
		const qint64 length = qMin<qint64>(u32(at + 4), size - at - 8);
		if(!memcmp(f + at, "fmt ", 4) && length >= 16)
		{
			kind = u16(at + 8);
			channels = u16(at + 10);
			*rate = int(u32(at + 12));
			bits = u16(at + 22);
			if(kind == 0xFFFE && length >= 26)
				kind = u16(at + 32);
		}
		else if(!memcmp(f + at, "data", 4))
		{
			if(!(kind == 1 && (bits == 8 || bits == 16 || bits == 24 || bits == 32)) && !(kind == 3 && bits == 32))
				return fail("a compressed kind of WAV that can't be read");
			if(!channels || channels > 8 || *rate < 4000 || *rate > 192000)
				return fail("a damaged WAV file");
			const int wide = int(bits / 8);
			const qint64 count = length / (wide * int(channels));
			if(!count)
				return fail("there is no sound in it");
			if(count > qint64(kMostSeconds) * *rate)
				return fail("longer than a minute");
			sound->resize(int(count * 2));
			qint16* to = reinterpret_cast<qint16*>(sound->data());
			const uchar* p = f + at + 8;
			for(qint64 i = 0; i < count; i++)
			{
				double sum = 0;
				for(quint32 c = 0; c < channels; c++, p += wide)
				{
					double v = 0;
					if(kind == 3)
					{
						float x;
						memcpy(&x, p, 4);
						v = std::isfinite(x) ? double(x) : 0;
					}
					else if(wide == 1)
						v = (p[0] - 128) / 128.;
					else
					{
						quint32 x = 0;		// The highest bytes of it.
						for(int b = 0; b < wide; b++)
							x |= quint32(p[b]) << (8 * (4 - wide + b));
						v = qint32(x) / 2147483648.;
					}
					sum += v;
				}
				to[i] = qint16(qBound(-32767., std::floor(sum / channels * 32767 + .5), 32767.));
			}
			return true;
		}
		at += 8 + length + (length & 1);
	}
	return fail("there is no sound in it");
}

// As loud as the announcer's own recordings.
inline void Level(QByteArray* sound, int rate)
{
	qint16* s = reinterpret_cast<qint16*>(sound->data());
	const int count = sound->size() / 2, part = qMax(1, rate / 20);
	double peak = 1, loudest = 0, sum = 0;
	QVector<double> parts;
	for(int i = 0; i < count; i += part)
	{
		double square = 0;
		const int end = qMin(count, i + part);
		for(int k = i; k < end; k++)
		{
			square += double(s[k]) * s[k];
			peak = qMax(peak, std::fabs(double(s[k])));
		}
		parts << square / (end - i);
		loudest = qMax(loudest, parts.last());
	}
	int heard = 0;
	for(const double p : parts)
		if(p > loudest * .01)		// Not the pauses.
		{
			sum += p;
			heard++;
		}
	if(!heard || loudest < 4)
		return;
	const double gain = qMin(qMin(4600 / std::sqrt(sum / heard), 31000 / peak), 10.);
	if(std::fabs(gain - 1) > .02)
		for(int i = 0; i < count; i++)
			s[i] = qint16(qBound(-32767., s[i] * gain, 32767.));
}

inline QByteArray MakeWav(const QByteArray& sound, int rate)
{
	QByteArray file;
	QDataStream out(&file, QIODevice::WriteOnly);
	out.setByteOrder(QDataStream::LittleEndian);
	out.writeRawData("RIFF", 4);
	out << quint32(36 + sound.size());
	out.writeRawData("WAVEfmt ", 8);
	out << quint32(16) << quint16(1) << quint16(1) << quint32(rate) << quint32(rate * 2) << quint16(2) << quint16(16);
	out.writeRawData("data", 4);
	out << quint32(sound.size());
	out.writeRawData(sound.constData(), sound.size());
	return file;
}

} // namespace live
#endif

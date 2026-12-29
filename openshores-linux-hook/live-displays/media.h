// The player's own pictures, GIFs and videos on the screens of buildings (#osd1-media). Only Qt, nothing of the game.
// The hook launcher makes a file of each that is easy to read, and a list of them:
//   ~/.cache/openshores-hook-launcher/media/list          one name in each line
//   "OSMEDIA1", width, height, pictures, milliseconds; of each picture where it starts, its length and its
//   time; then the pictures, as JPEG. Numbers are 32 bits, little endian.
#ifndef LIVE_MEDIA_H
#define LIVE_MEDIA_H

#include <QFile>
#include <QHash>
#include <QImage>
#include <QStringList>
#include <QVector>
#include <memory>

namespace live {

const double kApartFeet = 100 / .3048;		// Nearer screens never show the same.

struct Medium
{
	QString name;
	int width = 0, height = 0, count = 0, length = 0;		// 'length' in milliseconds; 0 for a picture.
	std::shared_ptr<QFile> file;
	const uchar* data = 0;									// All of it, mapped.
	qint64 size = 0;

	static std::shared_ptr<const Medium> Open(const QString& path);
	int PictureAt(double seconds) const;		// From its beginning; it goes round.
	QImage Picture(int index) const;			// Upside down as OpenGL has it, RGBA; null when damaged.
};
typedef std::shared_ptr<const Medium> MediumPtr;

QString MediaFolder();
const QVector<MediumPtr>& Media(double now);	// Those in the list, which is looked at now and then.

struct Place { quint32 world; double x, y, z, radius, shape; };		// Feet; the last is width / height, 0 if it doesn't matter.

// How much of a screen of this shape a picture fills, 0 to 1.
double Filled(const Medium& m, double shape);

// What each screen shows: its own shuffled order of what fits its shape (others only when all of those are seen nearby), and never what another one within kApartFeet shows then.
class Shuffle
{
public:
	struct Showing { MediumPtr medium; double since = 0, until = 0; };
	// 'medium' is empty while all that there is can be seen nearby.
	const Showing& At(quint64 screen, const Place& place, const QVector<MediumPtr>& media, double now, double pictureSeconds);

private:
	struct Screen { Place place; Showing showing; QStringList deck; QString last; double asked = 0; };
	QHash<quint64, Screen> m_Screens;
};

// Reads pictures in a thread of its own; one at a time for each screen.
struct Decoded { MediumPtr medium; int index = -1; QImage picture; };
bool Decode(quint64 screen, const MediumPtr& medium, int index);		// False: still busy with the last one.
bool Take(quint64 screen, Decoded* done);

} // namespace live
#endif

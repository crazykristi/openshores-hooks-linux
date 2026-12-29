// The picture on a live display. Only Qt, nothing of the game: the hook and the
// preview (preview.cpp) paint the same thing.
#ifndef LIVE_PANEL_H
#define LIVE_PANEL_H

#include <QColor>
#include <QHash>
#include <QImage>
#include <QString>
#include <QStringList>
#include <QVector3D>
#include <QVector>
#include <memory>

namespace live {

const int kPanelWidth = 756, kPanelHeight = 504;

enum Alert { Green, Yellow, Red };
enum Drive { NoDrive, DriveOff, DriveWarming, DriveReady, DriveHot };

// The own ship's shape and where things are in it, in its design's feet (blueprint.h makes it).
struct Edge { QVector3D from, to; };
struct Box { QVector3D low, high; };
struct Blueprint
{
	QVector<Edge> edges;
	QVector3D low, high;
	QHash<quint32, QVector3D> places;	// Of systems.
	QHash<quint32, QString> stations;
	QHash<QString, QVector<Box>> rooms;
};

struct Hurt
{
	QString name;
	int percent;						// Of the system that is gone; 1 to 100.
	bool placed;
	QVector3D at;
	QString needs;						// Spare parts.
};
struct Damage
{
	std::shared_ptr<const Blueprint> shape;		// None until it is made.
	int hull = 100;						// Percent left of what can be shot away.
	int structure = 100;				// As the game's own screens count it.
	bool fire = false;					// The ship burns.
	int systems = 0;					// How many the ship has.
	QList<Hurt> hurt;					// The worst first.
	QStringList airless;				// Rooms.
	QString needs;						// Spare parts for all of it.
};

struct State
{
	QString name, design, place;
	Alert alert = Green;
	int worstDamage = 0;				// Percent, of the most damaged system.
	bool flight = false;				// Heading and pitch mean something.
	double speed = 0;					// Metres per second.
	double lights = 0;					// The same, in the game's speed of light.
	double heading = 0, pitch = 0;		// Degrees.
	int throttle = 0;					// -10 to 10.
	bool powerPlant = false, lifeSupport = false, gravityDrive = false;
	bool usesFuel = true;
	double capacitor = 0, capacitorMax = 0;
	int fuel = 0;						// Percent.
	double shieldUnits = 0;				// 0: no shields on board.
	double shieldUnitsWorking = 0;
	bool shieldsUp = false;
	double shield[6] = { 0, 0, 0, 0, 0, 0 };	// Front, back, left, right, top, bottom; in units.
	Drive warp = NoDrive, wormhole = NoDrive;
	int warpSetting = 0;
	Damage damage;
};

// The colours of one of the designer's console styles, by its number (its order there:
// curved, angular, slab, upright, lcars, stargate, starwars, holographic).
struct Look
{
	QColor ground, band, line, bright, text, dim, trough, title;
	bool pills = false;				// Rounded blocks of colour, dark lettering on them.
};
Look LookOf(int style, bool holo);

// All that a panel of this kind shows, as text: when it is the same, so is the picture.
QString Key(const QString& kind, const State& s);
QImage Paint(const QString& kind, const State& s, const Look& look);

} // namespace live
#endif

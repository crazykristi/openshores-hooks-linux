// The star map hologram: thin glowing lines over a level plane (HOLOGRAM.md has the
// look). Only Qt, nothing of the game and no OpenGL: this makes the triangles, the hook
// reads the map (hook.cpp) and draws them.
#ifndef LIVE_STARMAP_H
#define LIVE_STARMAP_H

#include "panel.h"
#include <QHash>
#include <QRectF>
#include <QVector3D>
#include <QVector>

namespace live {

// Places are in the hologram's own space: the middle of the view is 0, its edge at 1;
// x to starboard, y to the fore, z up.
struct Star
{
	QVector3D at;
	QString name;
	quint32 id = 0;
	bool explored = false, empty = false, blackHole = false, city = false;
};

struct Lane { QVector3D from, to; bool explored; };		// A wormhole.

// What the sensors see. 'foot' is under it, in the solar system's plane.
struct Contact
{
	enum Kind { Sun, World, Ship, Base, Other };
	enum Stance { None, Own, Friend, Enemy };
	QVector3D at, foot;
	QString name;
	Kind kind = Other;
	Stance stance = None;
	bool locked = false;
};

// What is fired. All relative to the ship, which is the middle of the sensors' hologram.
struct Shot
{
	enum By { Bay, Turret, AtShip, Other };		// The ship's own two, another's at the ship, others' at each other.
	QVector3D from, to;
	By by;
	float age;				// 0 new, 1 gone.
};
struct Rocket { QVector3D at, heading; bool own, incoming; };			// Anything that flies: shells, rockets, missiles.
struct Impact { QVector3D from; bool shield; float age; };				// On the ship; 'from': the direction it came from.

// A line at the foot of the sensors' hologram: a weapon bay, or the turrets together.
struct Status
{
	enum Level { Off, Ready, Active, Bad };
	QString text;
	Level level;
};

// The galaxy itself, as points of light: its arms and its bulge.
struct Dust
{
	QVector3D at;
	QColor color;
	float size, light;			// Of the hologram's radius; 0 to 1.
};

struct Map
{
	QList<Star> stars;
	QList<Lane> lanes;
	bool known = false;				// False: the client has no map of this place.
	bool hasShip = false, hasSelected = false;
	QVector3D ship, selected;
	QString selectedName;
	QList<QVector3D> route;			// From the ship on.
	double parsecs = 0;				// From the middle to the edge.
	QVector<Dust> dust;
	bool galaxy = false;			// The whole galaxy, around its core.
	int names = 1;					// 0 none, 1 the nearest, 2 more.
	bool whole = false;				// All that the client has, not only what is near.
	bool sensors = false;			// The sensors' hologram in place of the star map.
	QList<Contact> contacts;
	float range = 0;				// Of the sensors.
	QVector3D across, along;		// The ship's own x and y as the hologram is turned.
	QString caption;				// In place of the map's radius.
	QList<Shot> shots;
	QList<Rocket> rockets;
	QList<Impact> impacts;
	QList<Status> status;
	bool damaged = false;			// The damage control hologram: 'own' is what it shows.
	Damage own;
	QList<Impact> struck;			// Just now; 'from' is the place, in the design's feet.
	bool weapons = false, turrets = false, underFire = false;		// The words at the reader's side of the pad.
};

struct Vertex { float x, y, z, u, v, r, g, b, a; };		// Colour not yet multiplied by a.

// One picture with all that the triangles use: a glow, a soft line and the names. Its alpha
// is the light, its red the dark edge that goes under it.
struct Atlas
{
	QString key;
	QImage image;
	QHash<QString, QRectF> texts;	// In parts of the picture, y down.
	QHash<QString, double> aspects;
};

// The map with everything 'factor' times as far from 'around', which comes to the middle; what leaves it is dropped.
Map Closer(const Map& map, float factor, const QVector3D& around = QVector3D());

// Points of light from the game's picture of a galaxy, which it also places its stars by: in parsecs around the core, y up in
// the picture. 'core' is how far the galaxy reaches over its plane in the middle.
QVector<Dust> Galaxy(const QImage& picture, double radius, double core);

// The names to show, most important first; and the atlas that has them.
QStringList Names(const Map& map);
Atlas MakeAtlas(const QStringList& texts);

// Triangles in feet around the hologram's middle. 'radius' in feet; the plane lies
// 'floor' feet below the middle, and the light comes from 'source' feet below it. The reader's eye and its right and up, in the same space.
QVector<Vertex> Build(const Map& map, const Atlas& atlas, const Look& look, float radius, float floor, float source, const QVector3D& eye,
		const QVector3D& right, const QVector3D& up, double seconds);

} // namespace live
#endif

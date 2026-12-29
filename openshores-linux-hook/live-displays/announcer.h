// The announcer: what happened aboard, as spoken lines. Only Qt, nothing of the game, so that the
// test can run a whole fight through it. announcer.cpp plays the lines.
#ifndef LIVE_ANNOUNCER_H
#define LIVE_ANNOUNCER_H

#include "panel.h"

#include <QSet>

namespace live {

// What the announcer watches, besides the ship's state.
struct Scene
{
	quint32 ship = 0;
	bool known = false;					// The ship's design is there, and its state means something.
	bool hit = false, weapons = false, turrets = false;		// In the last seconds.
	bool missile = false;				// One is on its way here.
	int hostiles = 0;					// On the sensors.
	double shields = -1;				// 0 to 1, the average of all sides; -1: none, or not known.
};

class Announcer
{
public:
	// The names of the lines that are due now, the most urgent first (voices/make-voices.py has their words).
	QStringList Look(const Scene& scene, const State& s, double now);

private:
	bool May(const QString& line, double now, double pause);
	void Say(QStringList& said, const QString& line, double now, double pause) { if(May(line, now, pause)) said << line; }

	QHash<QString, double> m_Said;
	State m_Was;
	Scene m_Then;
	double m_Aboard = 0, m_Fought = -1, m_Settled = 0;
	int m_Hull = 100, m_Fuel = 100, m_Shields = 100;		// The lowest step told of.
	QSet<QString> m_Hurt;
	bool m_Fighting = false;
};

// ------------------------------------------------------------------- playing them

struct Voice
{
	QString name = "off";				// As in voices.pak: "tactical", "overmind", "ship"; or "pack:..." of the player's own.
	QString folder;						// Where the files of such a pack are (wavfile.h).
	float volume = .8f;
};
// Says the lines one after another through the game's own sound output; call it often. An urgent line goes
// first, and what waited too long is dropped. 'log' gets a line when something is wrong.
void Speak(const Voice& voice, const QStringList& lines, double now, void (*log)(const char*, ...));
bool Speaking();		// The last time that Speak was called.
// For the test: the recording of a line, 16 bits mono, and its rate.
QByteArray Recording(const QString& voice, const QString& line, int* rate);

} // namespace live
#endif

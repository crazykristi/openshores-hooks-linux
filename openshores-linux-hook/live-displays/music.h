// Background music of the player's own, by situation: a folder with a folder for each of them ("combat", "city", ...).
// What lies in the folder itself is for everywhere, and for a situation without music. Only Qt, nothing of the game.
#ifndef LIVE_MUSIC_H
#define LIVE_MUSIC_H

#include "announcer.h"

#include <QStringList>

namespace live {

// The most urgent first; "" is anywhere else.
inline QStringList Situations() { return { "combat", "danger", "warp", "ship", "city", "planet" }; }

// Aboard a ship: which of the first four it is.
class Mood
{
public:
	QString Look(const Scene& scene, const State& s, double now);
private:
	double m_Fought = -1000;
};

struct MusicSettings { QString folder; float volume = 0; };		// 0 is off.

// From the game's own thread, often: where the player is now. The music starts with the first call; it plays from a thread of its own
// with its own sound output. 'read' is called there now and then. Without calls for a while (the menus) it fades out.
void Situation(const QString& situation, MusicSettings (*read)(), void (*log)(const char*, ...));
void Hush();		// Something is being said: softer for a moment.

} // namespace live
#endif

// Advisor voices of Stellaris mods, as voice packs. A mod says in sound/*.asset which file belongs to which event of the
// game; the events have the same names in all mods. Which of them fits which announcement is in the hook's hook.json.
#ifndef STELLARIS_H
#define STELLARIS_H

#include "voicepacks.h"

struct StellarisVoice
{
	QString name, folder;
	QMap<QString, QStringList> events;		// "hostile_fleet_engaged": its files.
};

// The voices of a mod, or of the mods in a folder.
QVector<StellarisVoice> FindStellarisVoices(const QString& folder);
// The best event that the voice has for each announcement. 'loose' gets those whose words may not quite fit.
PackFiles SuggestFrom(const StellarisVoice& voice, const QVector<PackLine>& lines, QSet<QString>* loose);
// Where Steam keeps the mods, or an empty string.
QString StellarisMods();

#endif

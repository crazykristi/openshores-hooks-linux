// The user's own music for a hook, by situation: a folder with a folder for each, which the hook plays from (music.h beside it).
// On a page of the launcher: where it is, how much there is for each, and a button to add more.
#ifndef LAUNCHER_MUSIC_H
#define LAUNCHER_MUSIC_H

#include <QtWidgets>
#include <functional>

struct MusicPlace { QString id, name; };		// An empty id: the folder itself.

// Those that the hook can play, by their beginning; 'others' gets the rest.
QStringList MusicIn(const QString& folder, QStringList* others = nullptr);

class MusicFolders : public QWidget
{
public:
	// 'moved' is told of another folder.
	MusicFolders(const QString& root, const QVector<MusicPlace>& places, std::function<void(const QString&)> moved);
	void SetFolder(const QString& root);
	QString Folder() const { return m_Root; }
	// Copies them in; what couldn't be is in the answer.
	QStringList Add(const QString& place, const QStringList& files);

private:
	void Fill();

	QString m_Root, m_From;
	QVector<MusicPlace> m_Places;
	std::function<void(const QString&)> m_Moved;
	QLabel* m_Folder;
	QVector<QLabel*> m_Counts;
	QFileSystemWatcher m_Watcher;
	QTimer m_Soon;
};

#endif

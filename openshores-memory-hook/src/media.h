// The user's own pictures, GIFs and videos for a hook's screens on buildings: found in a folder and made into files
// that the hook reads easily (media.h beside the hook has their form). Videos need the ffmpeg program.
#ifndef LAUNCHER_MEDIA_H
#define LAUNCHER_MEDIA_H

#include <QtWidgets>
#include <functional>
#include <thread>

enum { kMostMedia = 100, kMostSeconds = 60, kLongSide = 854, kPicturesPerSecond = 20 };
const qint64 kMostSpace = qint64(2) << 30;

struct MediaFile { QString path, state; bool ok = false, busy = false; };

QString MediaCache();
// Makes one file; false with 'error' set. 'stop' ends it early.
bool ConvertMedia(const QString& from, const QString& to, const std::atomic<bool>& stop, QString* error);

// Works in a thread of its own; tells 'changed' in the window's.
class MediaLibrary : public QObject
{
public:
	explicit MediaLibrary(QObject* parent);
	~MediaLibrary() override;
	void SetFolder(const QString& folder);		// And looks through it.
	QString Folder() const { return m_Folder; }
	void Look();
	const QVector<MediaFile>& Files() const { return m_Files; }
	bool Busy() const { return m_Busy; }
	bool WantsFfmpeg() const;					// There are videos, and no ffmpeg to read them.
	std::function<void()> changed;

private:
	void Halt();

	QString m_Folder;
	QVector<MediaFile> m_Files;
	QFileSystemWatcher m_Watcher;
	QTimer m_Soon;
	std::thread m_Thread;
	std::atomic<bool> m_Stop{ false };
	bool m_Busy = false;
	int m_Round = 0;
};

QString MediaState(const MediaLibrary& library);		// How many are ready.

class MediaDialog : public QDialog
{
public:
	MediaDialog(QWidget* parent, MediaLibrary& library, std::function<void(const QString&)> moved);
	~MediaDialog() override;

private:
	void Fill();
	MediaLibrary& m_Library;
	QLineEdit* m_Folder;
	QListWidget* m_List;
	QLabel* m_State;
	QPushButton* m_Get;
	std::function<void()> m_Before;		// Who was told until now.
};

#endif

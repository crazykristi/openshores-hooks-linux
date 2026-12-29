// Voice packs of the user's own for a hook's announcer: a folder with a WAV file for each line (wavfile.h, beside
// the hook that plays them). Here they are found, made from other sound files, and saved.
#ifndef VOICEPACKS_H
#define VOICEPACKS_H

#include <QtWidgets>
#include <functional>

struct PackLine { QString id, name, group; QStringList stellaris; };		// The last: events of Stellaris that fit, the best first (stellaris.h).
typedef QMap<QString, QStringList> PackFiles;		// The files for each line.

QStringList FindPacks(const QString& root);
PackFiles FilesOf(const QString& folder, const QVector<PackLine>& lines);
// WAV, MP3, FLAC or Ogg Vorbis to one channel of 16 bits.
bool Decode(const QString& path, QByteArray* sound, int* rate, QString* error);
// Files that somebody put there as MP3, FLAC or Ogg get a WAV beside them, which is all the hook reads.
QStringList PreparePack(const QString& folder, const QVector<PackLine>& lines);
// Saves a pack as root/name. 'was' is the pack's folder until now, or empty. What it no longer uses goes to the trash.
bool SavePack(const QString& root, const QString& name, const QString& was, PackFiles files, const QVector<PackLine>& lines, QString* error);

class PackEditor : public QDialog
{
public:
	PackEditor(QWidget* parent, const QString& root, const QString& name, const QVector<PackLine>& lines);
	QString Name() const { return m_Name->text().trimmed(); }
	void Set(const QString& line, const QStringList& files);
	// Fills a new one in; 'loose' are marked, to be listened to.
	void Suggest(const QString& name, const PackFiles& files, const QSet<QString>& loose);
	bool Save();

protected:
	void reject() override;

private:
	void Show(const QString& line);
	void Play(const QString& line);

	QString m_Root, m_Was, m_From;
	QVector<PackLine> m_Lines;
	PackFiles m_Files;
	QLineEdit* m_Name;
	QLabel* m_Count;
	QHash<QString, QLabel*> m_Labels;
	QHash<QString, QVector<QPushButton*>> m_Buttons;
	QHash<QString, int> m_Next;
	QSet<QString> m_Loose;
	bool m_Changed = false;
};

class PacksDialog : public QDialog
{
public:
	// 'moved' is told of another folder.
	PacksDialog(QWidget* parent, const QString& root, const QVector<PackLine>& lines, std::function<void(const QString&)> moved);
	QString Made() const { return m_Made; }		// A new pack, to be used.
	QString Renamed(const QString& name) const { return m_Renamed.value(name, name); }

private:
	void Fill(const QString& select = QString());
	void Edit(const QString& name);
	void Import();

	QString m_Root, m_Made;
	QHash<QString, QString> m_Renamed;
	QVector<PackLine> m_Lines;
	std::function<void(const QString&)> m_Moved;
	QLineEdit* m_Folder;
	QListWidget* m_List;
	QString m_ImportFrom;
	QPushButton *m_Edit, *m_Delete;
};

#endif

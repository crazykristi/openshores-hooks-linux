#include "music.h"
#include "fit.h"
#include "folderpicker.h"

QStringList MusicIn(const QString& folder, QStringList* others)
{
	QStringList good;
	for(const QFileInfo& i : QDir(folder).entryInfoList({ "*.mp3", "*.ogg", "*.oga", "*.flac", "*.wav", "*.opus", "*.m4a", "*.aac", "*.wma" }, QDir::Files, QDir::Name))
	{
		QFile f(i.filePath());
		const QByteArray start = f.open(QIODevice::ReadOnly) ? f.read(128) : QByteArray();
		const QString kind = i.suffix().toLower();
		const bool fits = kind == "mp3" ? start.startsWith("ID3") || (start.size() > 1 && uchar(start[0]) == 0xFF && (uchar(start[1]) & 0xE0) == 0xE0)
				: kind == "flac" ? start.startsWith("fLaC") : kind == "wav" ? start.startsWith("RIFF") : (kind == "ogg" || kind == "oga") && start.startsWith("OggS") && start.contains("vorbis");
		if(fits)
			good << i.filePath();
		else if(others)
			*others << i.fileName();
	}
	return good;
}

MusicFolders::MusicFolders(const QString& root, const QVector<MusicPlace>& places, std::function<void(const QString&)> moved)
	: m_Root(root), m_Places(places), m_Moved(moved)
{
	auto layout = new QVBoxLayout(this);
	layout->setContentsMargins(0, 0, 0, 0);
	m_Folder = new ShortLabel;
	m_Folder->setObjectName("music-folder");
	auto change = new QPushButton("Change…"), open = new QPushButton("Open");
	change->setAccessibleName("Change the music folder");
	open->setAccessibleName("Open the music folder");
	connect(change, &QPushButton::clicked, this, [this] {
		const QString path = PickFolder(this, "Choose the folder with your music", m_Root);
		if(path.isEmpty())
			return;
		m_Moved(path);
		SetFolder(path);
	});
	connect(open, &QPushButton::clicked, this, [this] {
		for(const MusicPlace& p : m_Places)		// To put something in.
			QDir().mkpath(m_Root + "/" + p.id);
		Fill();
		QDesktopServices::openUrl(QUrl::fromLocalFile(m_Root));
	});
	auto row = new QHBoxLayout;
	row->addWidget(m_Folder, 1);
	row->addWidget(change);
	row->addWidget(open);
	layout->addLayout(row);
	auto grid = new QGridLayout;
	grid->setColumnStretch(0, 1);
	for(int i = 0; i < places.size(); i++)
	{
		auto name = new QLabel(places[i].name);
		name->setWordWrap(true);
		auto count = new QLabel;
		auto add = new QPushButton("Add…");
		add->setObjectName("music-add-" + places[i].id);
		add->setAccessibleName("Add music: " + places[i].name);
		const QString id = places[i].id;
		connect(add, &QPushButton::clicked, this, [this, id] {
			const QStringList files = QFileDialog::getOpenFileNames(this, "Choose music to copy here", m_From.isEmpty() ? QStandardPaths::writableLocation(QStandardPaths::MusicLocation) : m_From,
					"Music (*.mp3 *.ogg *.oga *.flac *.wav);;All files (*)");
			if(files.isEmpty())
				return;
			m_From = QFileInfo(files.first()).path();
			const QStringList bad = Add(id, files);
			if(!bad.isEmpty())
				Tell(this, "Music", "These were not added:", bad);
		});
		grid->addWidget(name, i, 0);
		grid->addWidget(count, i, 1);
		grid->addWidget(add, i, 2);
		m_Counts << count;
	}
	layout->addLayout(grid);
	m_Soon.setSingleShot(true);
	m_Soon.setInterval(400);
	connect(&m_Soon, &QTimer::timeout, this, [this] { Fill(); });
	connect(&m_Watcher, &QFileSystemWatcher::directoryChanged, this, [this] { m_Soon.start(); });
	Fill();
}

void MusicFolders::SetFolder(const QString& root)
{
	m_Root = root;
	Fill();
}

QStringList MusicFolders::Add(const QString& place, const QStringList& files)
{
	const QString to = QDir::cleanPath(m_Root + "/" + place);
	QStringList bad;
	if(!QDir().mkpath(to))
		return { to + ": this folder can't be made" };
	QApplication::setOverrideCursor(Qt::WaitCursor);
	for(const QString& f : files)
	{
		const QString name = QFileInfo(f).fileName();
		if(QFileInfo::exists(to + "/" + name))
			bad << name + ": there is one with this name already";
		else if(!QFile::copy(f, to + "/" + name))
			bad << name + ": it couldn't be copied";
		else if(!MusicIn(to).contains(to + "/" + name))
		{
			QFile::remove(to + "/" + name);		// The copy.
			bad << name + ": not an MP3, FLAC, Ogg Vorbis or WAV file";
		}
	}
	QApplication::restoreOverrideCursor();
	Fill();
	return bad;
}

void MusicFolders::Fill()
{
	m_Folder->setText(m_Root);
	m_Folder->setToolTip(m_Root);
	if(!m_Watcher.directories().isEmpty())
		m_Watcher.removePaths(m_Watcher.directories());
	for(int i = 0; i < m_Places.size(); i++)
	{
		const QString folder = QDir::cleanPath(m_Root + "/" + m_Places[i].id);
		QStringList others;
		const int n = MusicIn(folder, &others).size();
		m_Counts[i]->setText((n == 1 ? QString("1 track") : n ? QString("%1 tracks").arg(n) : QString("none")) + (others.isEmpty() ? "" : QString(", %1 unusable").arg(others.size())));
		m_Counts[i]->setToolTip(others.isEmpty() ? QString() : "Can't be played:\n" + others.mid(0, 20).join('\n'));
		if(QFileInfo(folder).isDir())
			m_Watcher.addPath(folder);
	}
}

#include "media.h"
#include "ffmpeg.h"
#include "fit.h"
#include "folderpicker.h"

static const QStringList kFilms = { "mp4", "m4v", "mkv", "webm", "mov", "avi", "ogv", "mpg", "mpeg" };
static const QStringList kPictures = { "png", "jpg", "jpeg", "gif", "webp", "bmp" };

QString MediaCache() { return QStandardPaths::writableLocation(QStandardPaths::GenericCacheLocation) + "/openshores-hook-launcher/media"; }

namespace {

// Writes the pictures as they come, and their table at the end.
class Writer
{
public:
	explicit Writer(const QString& path) : m_Out(path) {}
	bool Open(QString* error)
	{
		// The table's place is kept free for as many as there can be.
		m_Ok = m_Out.open(QIODevice::WriteOnly) && m_Out.write(QByteArray(24 + 12 * kMost, 0)) > 0;
		if(!m_Ok)
			*error = m_Out.errorString();
		return m_Ok;
	}
	bool Full() const { return m_Table.size() >= kMost; }
	void Add(const QByteArray& jpeg, int time)
	{
		if(Full())
			return;
		m_Table << Entry{ quint32(m_Out.pos()), quint32(jpeg.size()), quint32(time) };
		m_Ok = m_Ok && m_Out.write(jpeg) == jpeg.size();
	}
	int Count() const { return m_Table.size(); }
	bool Finish(int width, int height, int length, QString* error)
	{
		QByteArray head;
		QDataStream s(&head, QIODevice::WriteOnly);
		s.setByteOrder(QDataStream::LittleEndian);
		s.writeRawData("OSMEDIA1", 8);
		s << quint32(width) << quint32(height) << quint32(m_Table.size()) << quint32(m_Table.size() > 1 ? qMax(1, length) : 0);
		for(const Entry& e : m_Table)
			s << e.at << e.size << e.time;
		if(m_Ok && m_Out.seek(0) && m_Out.write(head) == head.size() && m_Out.commit())
			return true;
		*error = "couldn't be written: " + m_Out.errorString();
		return false;
	}

private:
	enum { kMost = kMostSeconds * 50 };
	struct Entry { quint32 at, size, time; };
	QSaveFile m_Out;
	QVector<Entry> m_Table;
	bool m_Ok = false;
};

QByteArray Jpeg(const QImage& image, int quality)
{
	QByteArray data;
	QBuffer buffer(&data);
	buffer.open(QIODevice::WriteOnly);
	image.save(&buffer, "JPG", quality);
	return data;
}

QImage OnBlack(const QImage& image, const QSize& size)
{
	QImage flat(size, QImage::Format_RGB32);
	flat.fill(Qt::black);
	QPainter p(&flat);
	p.setRenderHint(QPainter::SmoothPixmapTransform);
	p.drawImage(QRect(QPoint(0, 0), size), image);
	return flat;
}

bool FromPicture(const QString& from, const QString& to, const std::atomic<bool>& stop, QString* error)
{
	QImageReader reader(from);
	reader.setDecideFormatFromContent(true);
	reader.setAutoTransform(true);
	const QSize whole = reader.size();
	if(!reader.canRead() || !whole.isValid())
	{
		*error = "not a picture that can be read";
		return false;
	}
	if(qint64(whole.width()) * whole.height() > 100000000)
	{
		*error = "larger than 100 megapixels";
		return false;
	}
	const bool moves = reader.supportsAnimation() && reader.imageCount() != 1;
	Writer out(to);
	if(!out.Open(error))
		return false;
	QSize size;
	int time = 0;
	const int most = moves ? kLongSide : 1600;
	while(!stop && time < kMostSeconds * 1000 && !out.Full())
	{
		const QImage image = reader.read();
		if(image.isNull())
			break;
		if(!size.isValid())
		{
			size = image.size();
			if(size.width() > most || size.height() > most)
				size.scale(most, most, Qt::KeepAspectRatio);
			size = size.expandedTo(QSize(2, 2));
		}
		QImage smooth = image;
		if(image.width() > size.width() * 2)		// Shrunk well first.
			smooth = image.scaled(size, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
		out.Add(Jpeg(OnBlack(smooth, size), moves ? 82 : 90), time);
		if(!moves)
			break;
		const int delay = reader.nextImageDelay();
		time += delay < 20 ? 100 : delay;			// As browsers do.
	}
	if(stop)
		return false;
	if(!out.Count())
	{
		*error = "damaged: " + reader.errorString();
		return false;
	}
	return out.Finish(size.width(), size.height(), qMin(time, kMostSeconds * 1000), error);
}

bool FromFilm(const QString& from, const QString& to, const std::atomic<bool>& stop, QString* error)
{
	const QString ffmpeg = FfmpegPath();
	if(ffmpeg.isEmpty())
	{
#ifdef _WIN32
		*error = "videos need ffmpeg: see \"Download ffmpeg…\" below";
#else
		*error = "videos need ffmpeg: install it with your system's software manager";
#endif
		return false;
	}
	Writer out(to);
	if(!out.Open(error))
		return false;
	QProcess p;
	QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
	env.remove("LD_PRELOAD");
	p.setProcessEnvironment(env);
	p.setProcessChannelMode(QProcess::SeparateChannels);
	const QString fit = QString("scale=iw*sar:ih,setsar=1,fps=%1,scale=w='min(%2,iw)':h='min(%2,ih)':force_original_aspect_ratio=decrease:force_divisible_by=2,format=yuvj420p")
			.arg(kPicturesPerSecond).arg(kLongSide);
	// Only this file: one that points elsewhere, or to the network, is refused.
	p.start(ffmpeg, { "-v", "error", "-nostdin", "-protocol_whitelist", "file,pipe", "-t", QString::number(kMostSeconds), "-i", "file:" + from, "-map", "0:v:0", "-an", "-sn",
			"-vf", fit, "-c:v", "mjpeg", "-q:v", "6", "-threads", "2", "-f", "image2pipe", "pipe:1" });
	QByteArray data;
	QSize size;
	int from0 = 0;
	bool ended = false;
	while(!ended && !stop)
	{
		if(!p.waitForReadyRead(200) && p.state() == QProcess::NotRunning)
			ended = true;
		data += p.readAllStandardOutput();
		// Within a JPEG, FF D9 is only its end.
		for(int end; (end = data.indexOf("\xff\xd9", from0)) >= 0;)
		{
			const QByteArray jpeg = data.left(end + 2);
			data.remove(0, end + 2);
			from0 = 0;
			if(!size.isValid())
				size = QImage::fromData(jpeg, "JPG").size();
			if(size.isValid())
				out.Add(jpeg, out.Count() * 1000 / kPicturesPerSecond);
		}
		from0 = qMax(0, data.size() - 1);
		if(data.size() > (64 << 20))
			break;
	}
	if(p.state() != QProcess::NotRunning)
	{
		p.kill();
		p.waitForFinished(3000);
	}
	if(stop)
		return false;
	if(!out.Count() || !size.isValid())
	{
		*error = "not a video that ffmpeg can read";
		return false;
	}
	return out.Finish(size.width(), size.height(), out.Count() * 1000 / kPicturesPerSecond, error);
}

// The same file under another name, or twice, is one thing.
QString KeyOf(const QString& path)
{
	QFile f(path);
	if(!f.open(QIODevice::ReadOnly))
		return {};
	QCryptographicHash hash(QCryptographicHash::Sha1);
	hash.addData("1 " + QByteArray::number(f.size()));
	hash.addData(f.read(1 << 20));
	if(f.size() > (2 << 20))
	{
		f.seek(f.size() - (1 << 20));
		hash.addData(f.read(1 << 20));
	}
	return QString::fromLatin1(hash.result().toHex()) + ".osm";
}

bool WriteList(const QStringList& names)
{
	QSaveFile list(MediaCache() + "/list");
	const QByteArray text = names.join('\n').toLatin1() + '\n';
	return list.open(QIODevice::WriteOnly) && list.write(text) == text.size() && list.commit();
}

} // namespace

bool ConvertMedia(const QString& from, const QString& to, const std::atomic<bool>& stop, QString* error)
{
	return kFilms.contains(QFileInfo(from).suffix().toLower()) ? FromFilm(from, to, stop, error) : FromPicture(from, to, stop, error);
}

MediaLibrary::MediaLibrary(QObject* parent) : QObject(parent)
{
	// A file may still be growing.
	m_Soon.setSingleShot(true);
	m_Soon.setInterval(1500);
	connect(&m_Soon, &QTimer::timeout, this, [this] { Look(); });
	connect(&m_Watcher, &QFileSystemWatcher::directoryChanged, this, [this] { m_Soon.start(); });
}

MediaLibrary::~MediaLibrary() { Halt(); }

void MediaLibrary::Halt()
{
	m_Stop = true;
	if(m_Thread.joinable())
		m_Thread.join();
	m_Stop = false;
}

void MediaLibrary::SetFolder(const QString& folder)
{
	if(!m_Watcher.directories().isEmpty())
		m_Watcher.removePaths(m_Watcher.directories());
	m_Folder = folder;
	Look();
}

void MediaLibrary::Look()
{
	Halt();
	const int round = ++m_Round;
	if(QFileInfo(m_Folder).isDir())
		m_Watcher.addPath(m_Folder);
	m_Files.clear();
	QStringList filters;
	for(const QString& k : kPictures + kFilms)
		filters << "*." + k;
	for(const QFileInfo& f : QDir(m_Folder).entryInfoList(filters, QDir::Files, QDir::Name | QDir::IgnoreCase))
	{
		MediaFile m;
		m.path = f.filePath();
		m.busy = m_Files.size() < kMostMedia;
		m.state = m.busy ? "waiting" : QString("not used: only the first %1 files are").arg(kMostMedia);
		m_Files << m;
	}
	m_Busy = true;
	if(changed)
		changed();
	const QVector<MediaFile> files = m_Files;
	m_Thread = std::thread([this, files, round] {
		const auto tell = [this, round](int at, const QString& state, bool ok, bool busy) {
			QMetaObject::invokeMethod(this, [=] {
				if(round != m_Round || at >= m_Files.size())
					return;
				m_Files[at].state = state;
				m_Files[at].ok = ok;
				m_Files[at].busy = busy;
				if(changed)
					changed();
			}, Qt::QueuedConnection); };
		const QString cache = MediaCache();
		QDir().mkpath(cache);
		QVector<QString> keys(files.size());
		QStringList names;
		qint64 space = 0;
		// What is ready already comes at once.
		for(int i = 0; i < files.size() && !m_Stop; i++)
		{
			if(!files[i].busy)
				continue;
			keys[i] = KeyOf(files[i].path);
			const QFileInfo made(cache + "/" + keys[i]);
			if(!keys[i].isEmpty() && made.isFile() && !names.contains(keys[i]) && space + made.size() <= kMostSpace)
			{
				names << keys[i];
				space += made.size();
			}
		}
		if(!m_Stop)
			WriteList(names);
		for(int i = 0; i < files.size() && !m_Stop; i++)
		{
			if(!files[i].busy)
				continue;
			const QString to = cache + "/" + keys[i];
			QString error;
			if(keys[i].isEmpty())
				error = "can't be read";
			else if(keys.indexOf(keys[i]) < i)
				error = "the same as " + QFileInfo(files[keys.indexOf(keys[i])].path).fileName();
			else if(!names.contains(keys[i]))
			{
				tell(i, "being prepared…", false, true);
				if(space >= kMostSpace)
					error = "not used: together they would take more than 2 GB";
				else if(ConvertMedia(files[i].path, to, m_Stop, &error))
				{
					space += QFileInfo(to).size();
					names << keys[i];
					WriteList(names);
				}
			}
			if(m_Stop)
				return;
			tell(i, error.isEmpty() ? QString("ready") : error, error.isEmpty(), false);
		}
		if(m_Stop)
			return;
		// What was made of files that are gone. A running game keeps what it has open.
		for(const QString& old : QDir(cache).entryList({ "*.osm" }, QDir::Files))
			if(!names.contains(old))
				QFile::remove(cache + "/" + old);
		QMetaObject::invokeMethod(this, [=] {
			if(round != m_Round)
				return;
			m_Busy = false;
			if(changed)
				changed();
		}, Qt::QueuedConnection);
	});
}

bool MediaLibrary::WantsFfmpeg() const
{
	return !m_Busy && std::any_of(m_Files.begin(), m_Files.end(), [](const MediaFile& f) { return !f.ok && kFilms.contains(QFileInfo(f.path).suffix().toLower()); })
			&& FfmpegPath().isEmpty();
}

MediaDialog::MediaDialog(QWidget* parent, MediaLibrary& library, std::function<void(const QString&)> moved) : QDialog(parent), m_Library(library)
{
	setWindowTitle("Building screens");
	m_Folder = new QLineEdit(library.Folder());
	m_Folder->setReadOnly(true);
	auto browse = new QPushButton("Change…"), open = new QPushButton("Open"), close = new QPushButton("Close");
	connect(browse, &QPushButton::clicked, this, [this, moved] {
		const QString path = PickFolder(this, "Choose the folder with your pictures and videos", m_Library.Folder());
		if(path.isEmpty())
			return;
		m_Folder->setText(path);
		moved(path);
		m_Library.SetFolder(path);
	});
	connect(open, &QPushButton::clicked, this, [this] {
		const bool there = QFileInfo(m_Library.Folder()).isDir();
		QDir().mkpath(m_Library.Folder());
		if(!there)
			m_Library.Look();
		QDesktopServices::openUrl(QUrl::fromLocalFile(m_Library.Folder()));
	});
	connect(close, &QPushButton::clicked, this, [this] { accept(); });
	auto row = new QHBoxLayout;
	row->addWidget(new QLabel("Folder"));
	row->addWidget(m_Folder, 1);
	row->addWidget(browse);
	row->addWidget(open);
	auto hint = new QLabel(QString("Put pictures, GIFs and videos in this folder. Each screen picks from them in its own shuffled order, "
			"those of its own shape first. Only you see them. At most %1 files are used, and the first %2 seconds of a video, without sound.").arg(kMostMedia).arg(kMostSeconds));
	hint->setWordWrap(true);
	m_List = new QListWidget;
	m_List->setSelectionMode(QAbstractItemView::NoSelection);
	m_State = new QLabel;
	m_State->setWordWrap(true);
	m_List->setTextElideMode(Qt::ElideMiddle);
	m_List->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
	auto bottom = new QHBoxLayout;
	bottom->addWidget(m_State, 1);
	m_Get = new QPushButton("Download ffmpeg…");
	connect(m_Get, &QPushButton::clicked, this, [this] {
		if(AskForFfmpeg(this))
			m_Library.Look();
	});
	bottom->addWidget(m_Get);
	bottom->addWidget(close);
	auto layout = new QVBoxLayout(this);
	layout->addLayout(row);
	layout->addWidget(hint);
	layout->addWidget(m_List, 1);
	layout->addLayout(bottom);
	FitToScreen(this, QSize(fontMetrics().height() * 36, fontMetrics().height() * 24));
	m_Before = m_Library.changed;
	m_Library.changed = [this] {
		Fill();
		if(m_Before)
			m_Before();
	};
	Fill();
}

MediaDialog::~MediaDialog() { m_Library.changed = m_Before; }

QString MediaState(const MediaLibrary& library)
{
	const QVector<MediaFile>& files = library.Files();
	const int ready = int(std::count_if(files.begin(), files.end(), [](const MediaFile& f) { return f.ok; }));
	return files.isEmpty() ? QString("There is nothing in this folder yet.")
			: QString("%1 of %2 ready%3").arg(ready).arg(files.size()).arg(library.Busy() ? ". Keep this launcher open until it's done." : "");
}

void MediaDialog::Fill()
{
	const int at = m_List->verticalScrollBar()->value();
	m_List->clear();
	for(const MediaFile& f : m_Library.Files())
		m_List->addItem(QFileInfo(f.path).fileName() + "  –  " + f.state);
	m_List->verticalScrollBar()->setValue(at);
	m_State->setText(MediaState(m_Library));
#ifdef _WIN32
	m_Get->setVisible(m_Library.WantsFfmpeg());
#else
	m_Get->hide();
#endif
}

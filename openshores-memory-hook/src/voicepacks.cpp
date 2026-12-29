#include "voicepacks.h"
#include "fit.h"
#include "stellaris.h"
#include "folderpicker.h"
#include "wavfile.h"

#ifdef _WIN32
#include <windows.h>
#undef PlaySound
#else
#include <dlfcn.h>
#endif

#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wall"
#pragma GCC diagnostic ignored "-Wextra"
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wunused-value"
#pragma GCC diagnostic ignored "-Wmaybe-uninitialized"
#define DR_MP3_IMPLEMENTATION
#define DR_MP3_NO_STDIO
#define DRMP3_API static
#include "thirdparty/dr_mp3.h"
#define DR_FLAC_IMPLEMENTATION
#define DR_FLAC_NO_STDIO
#define DRFLAC_API static
#include "thirdparty/dr_flac.h"
#define STB_VORBIS_NO_STDIO
#define STB_VORBIS_NO_PUSHDATA_API
#define STBVDEF static
#include "thirdparty/stb_vorbis.c"
#undef L
#undef C
#undef R
#pragma GCC diagnostic pop

static const QStringList kKinds = { "wav", "mp3", "flac", "ogg", "oga" };		// Of two with the same name the first counts.

QStringList FindPacks(const QString& root)
{
	return root.isEmpty() ? QStringList() : QDir(root).entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name | QDir::IgnoreCase);
}

static QFileInfoList SoundsIn(const QString& folder)
{
	QStringList filters;
	for(const QString& k : kKinds)
		filters << "*." + k;
	return QDir(folder).entryInfoList(filters, QDir::Files);
}

PackFiles FilesOf(const QString& folder, const QVector<PackLine>& lines)
{
	PackFiles files;
	const QFileInfoList all = SoundsIn(folder);
	for(const PackLine& line : lines)
	{
		QMap<QPair<int, QString>, QFileInfo> found;		// In the order of their numbers.
		for(const QFileInfo& f : all)
			if(live::IsFor(f.completeBaseName(), line.id))
			{
				const auto key = qMakePair(f.completeBaseName().size() > line.id.size() ? f.completeBaseName().mid(line.id.size() + 1).toInt() : 0, f.completeBaseName());
				if(!found.contains(key) || kKinds.indexOf(f.suffix().toLower()) < kKinds.indexOf(found[key].suffix().toLower()))
					found[key] = f;
			}
		for(const QFileInfo& f : found)
			files[line.id] << f.absoluteFilePath();
	}
	return files;
}

// Reads blocks of 16 bits until the end, and makes one channel of them.
template<class Read> static bool Mono(Read read, int channels, int rate, QByteArray* sound, QString* error)
{
	if(channels < 1 || channels > 8 || rate < 4000 || rate > 192000)
	{
		*error = "a damaged sound file";
		return false;
	}
	QVector<qint16> block(4096 * channels);
	for(;;)
	{
		const int got = int(read(block.data(), 4096));
		if(got <= 0)
			break;
		for(int i = 0; i < got; i++)
		{
			int sum = 0;
			for(int c = 0; c < channels; c++)
				sum += block[i * channels + c];
			const qint16 v = qint16(sum / channels);
			sound->append(reinterpret_cast<const char*>(&v), 2);
		}
		if(sound->size() / 2 > live::kMostSeconds * rate)
		{
			*error = "longer than a minute";
			return false;
		}
	}
	if(sound->isEmpty())
		*error = "there is no sound in it";
	return !sound->isEmpty();
}

bool Decode(const QString& path, QByteArray* sound, int* rate, QString* error)
{
	QFile f(path);
	sound->clear();
	if(!f.open(QIODevice::ReadOnly))
	{
		*error = f.errorString();
		return false;
	}
	if(f.size() > live::kMostBytes)
	{
		*error = "too large";
		return false;
	}
	QByteArray data = f.readAll();
	const QByteArray inside = live::Mp3InWav(data);
	if(!inside.isEmpty())
		data = inside;
	bool ok = false;
	if(data.startsWith("RIFF"))
		ok = live::ReadWav(data, sound, rate, error);
	else if(data.startsWith("fLaC"))
	{
		if(drflac* flac = drflac_open_memory(data.constData(), size_t(data.size()), nullptr))
		{
			*rate = int(flac->sampleRate);
			ok = Mono([&](qint16* to, int n) { return drflac_read_pcm_frames_s16(flac, drflac_uint64(n), to); }, flac->channels, *rate, sound, error);
			drflac_close(flac);
		}
		else
			*error = "a damaged FLAC file";
	}
	else if(data.startsWith("OggS"))
	{
		int why = 0;
		if(stb_vorbis* ogg = stb_vorbis_open_memory(reinterpret_cast<const unsigned char*>(data.constData()), data.size(), &why, nullptr))
		{
			const stb_vorbis_info info = stb_vorbis_get_info(ogg);
			*rate = int(info.sample_rate);
			ok = Mono([&](qint16* to, int n) { return stb_vorbis_get_samples_short_interleaved(ogg, info.channels, to, n * info.channels); }, info.channels, *rate, sound, error);
			stb_vorbis_close(ogg);
		}
		else
			*error = "not Ogg Vorbis (Opus can't be read)";
	}
	else
	{
		drmp3 mp3;
		const bool named = !inside.isEmpty() || path.endsWith(".mp3", Qt::CaseInsensitive);
		if((named || data.startsWith("ID3")) && drmp3_init_memory(&mp3, data.constData(), size_t(data.size()), nullptr))
		{
			*rate = int(mp3.sampleRate);
			ok = Mono([&](qint16* to, int n) { return drmp3_read_pcm_frames_s16(&mp3, drmp3_uint64(n), to); }, int(mp3.channels), *rate, sound, error);
			drmp3_uninit(&mp3);
		}
		else
			*error = "not a WAV, MP3, FLAC or Ogg Vorbis file";
	}
	if(ok)
		live::Level(sound, *rate);
	else
		sound->clear();
	return ok;
}

static bool Write(const QString& path, const QByteArray& wav, QString* error)
{
	QSaveFile f(path);
	if(f.open(QIODevice::WriteOnly) && f.write(wav) == wav.size() && f.commit())
		return true;
	*error = QString("%1 couldn't be written: %2").arg(path, f.errorString());
	return false;
}

QStringList PreparePack(const QString& folder, const QVector<PackLine>& lines)
{
	QStringList problems;
	for(const QFileInfo& f : SoundsIn(folder))
	{
		const bool used = std::any_of(lines.begin(), lines.end(), [&](const PackLine& l) { return live::IsFor(f.completeBaseName(), l.id); });
		const QFileInfo wav(f.path() + "/" + f.completeBaseName() + ".wav");
		if(!used || f.suffix() == "wav" || (wav.exists() && wav.lastModified() >= f.lastModified()))
			continue;
		QByteArray sound;
		QString error;
		int rate = 0;
		if(!Decode(f.filePath(), &sound, &rate, &error) || !Write(wav.filePath(), live::MakeWav(sound, rate), &error))
			problems << f.fileName() + ": " + error;
	}
	return problems;
}

// To the trash; on a drive without one, to the folder "old" in the pack, where nothing looks for sounds.
static bool Discard(const QString& path)
{
	if(QFile::moveToTrash(path))
		return true;
	const QFileInfo f(path);
	const QString old = f.path() + "/old";
	if(!QDir().mkpath(old))
		return false;
	QString to = old + "/" + f.fileName();
	for(int i = 2; QFileInfo::exists(to); i++)
		to = QString("%1/%2 (%3).%4").arg(old, f.completeBaseName()).arg(i).arg(f.suffix());
	return QFile::rename(path, to);
}

bool SavePack(const QString& root, const QString& name, const QString& was, PackFiles files, const QVector<PackLine>& lines, QString* error)
{
	if(name.isEmpty() || name.startsWith('.') || name.contains('/') || name.toUtf8().size() > 200)
	{
		*error = "Give the pack a name, without a slash and not beginning with a dot.";
		return false;
	}
	const QString folder = QDir(root).absoluteFilePath(name);
	const QString before = was.isEmpty() ? QString() : QDir(was).absolutePath();
	if(folder != before && QFileInfo::exists(folder))
	{
		*error = QString("There is already a pack called “%1”.").arg(name);
		return false;
	}
	// Everything is read before anything is changed.
	struct Out { QString file; QByteArray wav; };
	QVector<Out> out;
	QStringList problems;
	QSet<QString> stems, sources;
	for(const PackLine& line : lines)
	{
		int number = 0;
		for(const QString& source : files.value(line.id))
		{
			const QString stem = ++number == 1 ? line.id : line.id + "-" + QString::number(number);
			stems << stem;
			sources << source;
			if(!before.isEmpty() && source == before + "/" + stem + ".wav")
				continue;		// It is there already.
			QByteArray sound;
			QString why;
			int rate = 0;
			if(Decode(source, &sound, &rate, &why))
				out << Out{ stem + ".wav", live::MakeWav(sound, rate) };
			else
				problems << QString("%1 (%2): %3").arg(QFileInfo(source).fileName(), line.name, why);
		}
	}
	if(!problems.isEmpty())
	{
		*error = "Nothing was saved. These files can't be used:\n" + problems.join('\n');
		return false;
	}
	if(!QDir().mkpath(root) || (folder != before && !before.isEmpty() && !QDir().rename(before, folder)) || !QDir().mkpath(folder))
	{
		*error = "The folder couldn't be made:\n" + folder;
		return false;
	}
	for(const Out& o : out)
	{
		const QString path = folder + "/" + o.file;
		if(QFileInfo::exists(path) && !sources.contains(before + "/" + o.file) && !Discard(path))
		{
			*error = "The old file couldn't be moved away:\n" + path;
			return false;
		}
		if(!Write(path, o.wav, error))
			return false;
	}
	for(const QFileInfo& f : SoundsIn(folder))
	{
		const bool ours = std::any_of(lines.begin(), lines.end(), [&](const PackLine& l) { return live::IsFor(f.completeBaseName(), l.id); });
		if(ours && !stems.contains(f.completeBaseName()) && !Discard(f.filePath()))
		{
			*error = "This file is no longer used, but couldn't be moved away:\n" + f.filePath();
			return false;
		}
	}
	return true;
}

// ---------------------------------------------------------------------------- listening

// Through OpenAL, which the game needs too.
static QString PlaySound(const QByteArray& sound, int rate)
{
#ifdef _WIN32
	static HMODULE al = LoadLibraryA("OpenAL32.dll");
#else
	static void* al = dlopen("libopenal.so.1", RTLD_NOW);
#endif
	static unsigned int source = 0, buffer = 0;
	if(!al)
		return "OpenAL isn't installed.";
#ifdef _WIN32
	const auto get = [](const char* name) { return reinterpret_cast<void*>(GetProcAddress(al, name)); };
#else
	const auto get = [](const char* name) { return dlsym(al, name); };
#endif
	if(!source)
	{
		void* device = reinterpret_cast<void* (*)(const char*)>(get("alcOpenDevice"))(nullptr);
		void* context = device ? reinterpret_cast<void* (*)(void*, const int*)>(get("alcCreateContext"))(device, nullptr) : nullptr;
		if(!context || !reinterpret_cast<char (*)(void*)>(get("alcMakeContextCurrent"))(context))
			return "There is no sound output.";
		reinterpret_cast<void (*)(int, unsigned int*)>(get("alGenSources"))(1, &source);
	}
	const auto set = reinterpret_cast<void (*)(unsigned int, int, int)>(get("alSourcei"));
	reinterpret_cast<void (*)(unsigned int)>(get("alSourceStop"))(source);
	set(source, 0x1009, 0);
	if(buffer)
		reinterpret_cast<void (*)(int, const unsigned int*)>(get("alDeleteBuffers"))(1, &buffer);
	reinterpret_cast<void (*)(int, unsigned int*)>(get("alGenBuffers"))(1, &buffer);
	reinterpret_cast<void (*)(unsigned int, int, const void*, int, int)>(get("alBufferData"))(buffer, 0x1101, sound.constData(), sound.size(), rate);
	set(source, 0x1009, int(buffer));
	reinterpret_cast<void (*)(unsigned int)>(get("alSourcePlay"))(source);
	return {};
}

// ---------------------------------------------------------------------------- the windows

PackEditor::PackEditor(QWidget* parent, const QString& root, const QString& name, const QVector<PackLine>& lines)
	: QDialog(parent), m_Root(root), m_Was(name.isEmpty() ? QString() : root + "/" + name), m_Lines(lines)
{
	setWindowTitle(name.isEmpty() ? "New voice pack" : "Edit voice pack");
	m_Name = new QLineEdit(name);
	m_Name->setObjectName("pack-name");
	m_Name->setPlaceholderText("For example: My ship's crew");
	connect(m_Name, &QLineEdit::textEdited, this, [this] { m_Changed = true; });
	auto form = new QFormLayout;
	form->addRow("Name", m_Name);
	auto hint = new QLabel("Choose a sound for each announcement: WAV, MP3, FLAC or Ogg Vorbis, at most a minute long. "
			"With several files, one is picked at random each time. Announcements without a file stay silent.");
	hint->setWordWrap(true);

	auto inside = new QWidget;
	auto grid = new QGridLayout(inside);
	grid->setColumnStretch(0, 1);
	QString group;
	for(const PackLine& line : lines)
	{
		int row = grid->rowCount();
		if(line.group != group)
		{
			group = line.group;
			auto title = new QLabel("<b>" + group.toHtmlEscaped() + "</b>");
			grid->addWidget(title, row++, 0, 1, 5);
		}
		auto file = new ShortLabel;
		auto choose = new QPushButton("Choose…"), play = new QPushButton("Play"), clear = new QPushButton("Clear");
		choose->setObjectName("choose-" + line.id);
		for(QPushButton* b : { choose, play, clear })
		{
			b->setAutoDefault(false);
			b->setAccessibleName(b->text() + " " + line.name);
		}
		const QString id = line.id;
		connect(choose, &QPushButton::clicked, this, [this, id] {
			const QStringList files = QFileDialog::getOpenFileNames(this, "Choose one or more sounds", m_From, "Sounds (*.wav *.mp3 *.flac *.ogg *.oga *.WAV *.MP3 *.FLAC *.OGG);;All files (*)");
			if(files.isEmpty())
				return;
			m_From = QFileInfo(files.first()).path();
			// Told now, not only when everything is saved.
			QStringList good, bad;
			for(const QString& f : files)
			{
				QByteArray sound;
				QString why;
				int rate = 0;
				if(Decode(f, &sound, &rate, &why))
					good << f;
				else
					bad << QFileInfo(f).fileName() + ": " + why;
			}
			if(!bad.isEmpty())
				Tell(this, "Can't be used", QString(), bad);
			if(!good.isEmpty())
				Set(id, good);
		});
		connect(play, &QPushButton::clicked, this, [this, id] { Play(id); });
		connect(clear, &QPushButton::clicked, this, [this, id] { Set(id, {}); });
		auto what = new QLabel(line.name);
		what->setWordWrap(true);
		auto text = new QVBoxLayout;
		text->setSpacing(0);
		text->addWidget(what);
		text->addWidget(file);
		grid->addLayout(text, row, 0);
		grid->addWidget(choose, row, 2);
		grid->addWidget(play, row, 3);
		grid->addWidget(clear, row, 4);
		m_Labels[id] = file;
		m_Buttons[id] = { play, clear };
	}
	auto scroll = new QScrollArea;
	scroll->setWidget(inside);
	scroll->setWidgetResizable(true);
	m_Count = new QLabel;
	m_Count->setWordWrap(true);
	auto buttons = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel);
	connect(buttons, &QDialogButtonBox::accepted, this, [this] {
		if(Save())
			accept();
	});
	connect(buttons, &QDialogButtonBox::rejected, this, [this] { reject(); });
	auto bottom = new QHBoxLayout;
	bottom->addWidget(m_Count, 1);
	bottom->addWidget(buttons);
	auto layout = new QVBoxLayout(this);
	layout->addLayout(form);
	layout->addWidget(hint);
	layout->addWidget(scroll, 1);
	layout->addLayout(bottom);
	if(!m_Was.isEmpty())
		m_Files = FilesOf(m_Was, lines);
	for(const PackLine& line : lines)
		Show(line.id);
	FitToScreen(this, QSize(fontMetrics().height() * 42, fontMetrics().height() * 38));
}

void PackEditor::Set(const QString& line, const QStringList& files)
{
	m_Files[line] = files;
	m_Loose.remove(line);
	m_Next.remove(line);
	m_Changed = true;
	Show(line);
}

void PackEditor::Suggest(const QString& name, const PackFiles& files, const QSet<QString>& loose)
{
	m_Name->setText(name);
	for(auto f = files.begin(); f != files.end(); ++f)
		Set(f.key(), f.value());
	m_Loose = loose;
	for(const PackLine& l : m_Lines)
		Show(l.id);
}

void PackEditor::Show(const QString& line)
{
	const QStringList files = m_Files.value(line);
	QStringList names;
	for(const QString& f : files)
		names << QFileInfo(f).fileName();
	QLabel* label = m_Labels[line];
	label->setText(files.isEmpty() ? "silent" : files.size() == 1 ? names.first()
			: QString("%1 files").arg(files.size()));
	if(m_Loose.contains(line))
		label->setText(label->text() + "  (loose fit)");
	label->setToolTip(names.join('\n'));
	label->setEnabled(!files.isEmpty());
	for(QPushButton* b : m_Buttons[line])
		b->setEnabled(!files.isEmpty());
	int filled = 0;
	for(const PackLine& l : m_Lines)
		filled += !m_Files.value(l.id).isEmpty();
	m_Count->setText(QString("%1 of %2 announcements have a sound").arg(filled).arg(m_Lines.size()));
}

void PackEditor::Play(const QString& line)
{
	const QStringList files = m_Files.value(line);
	if(files.isEmpty())
		return;
	const QString file = files[m_Next[line]++ % files.size()];		// The next one each time.
	QByteArray sound;
	QString error;
	int rate = 0;
	if(Decode(file, &sound, &rate, &error))
		error = PlaySound(sound, rate);
	if(!error.isEmpty())
		QMessageBox::warning(this, "Can't be played", QFileInfo(file).fileName() + ": " + error);
}

bool PackEditor::Save()
{
	QString error;
	if(SavePack(m_Root, Name(), m_Was, m_Files, m_Lines, &error))
		return true;
	// It may have got as far as the new name.
	const QString now = m_Root + "/" + Name();
	if(!m_Was.isEmpty() && !QFileInfo::exists(m_Was) && QFileInfo::exists(now))
	{
		for(QStringList& files : m_Files)
			for(QString& f : files)
				if(f.startsWith(m_Was + "/"))
					f = now + f.mid(m_Was.size());
		m_Was = now;
	}
	QMessageBox::warning(this, "The voice pack isn't saved", error);
	return false;
}

void PackEditor::reject()
{
	if(!m_Changed || QMessageBox::question(this, "Voice pack", "Close without saving your changes?", QMessageBox::Discard | QMessageBox::Cancel, QMessageBox::Cancel) == QMessageBox::Discard)
		QDialog::reject();
}

PacksDialog::PacksDialog(QWidget* parent, const QString& root, const QVector<PackLine>& lines, std::function<void(const QString&)> moved)
	: QDialog(parent), m_Root(root), m_Lines(lines), m_Moved(moved)
{
	setWindowTitle("Voice packs");
	m_Folder = new QLineEdit(root);
	m_Folder->setReadOnly(true);
	auto browse = new QPushButton("Change…"), open = new QPushButton("Open");
	connect(browse, &QPushButton::clicked, this, [this] {
		const QString path = PickFolder(this, "Choose the folder with your voice packs", m_Root);
		if(path.isEmpty())
			return;
		m_Root = path;
		m_Folder->setText(path);
		m_Moved(path);
		Fill();
	});
	connect(open, &QPushButton::clicked, this, [this] {
		QDir().mkpath(m_Root);
		QDesktopServices::openUrl(QUrl::fromLocalFile(m_Root));
	});
	auto row = new QHBoxLayout;
	row->addWidget(new QLabel("Folder"));
	row->addWidget(m_Folder, 1);
	row->addWidget(browse);
	row->addWidget(open);
	auto hint = new QLabel("Each pack is a folder in here. To add somebody else's pack, copy its folder here. "
			"Import makes one from an advisor voice in a Stellaris mod.");
	hint->setWordWrap(true);
	m_List = new QListWidget;
	m_List->setTextElideMode(Qt::ElideMiddle);
	m_List->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
	auto make = new QPushButton("New…"), import = new QPushButton("Import…");
	import->setObjectName("import");
	import->setToolTip("Makes a pack of an advisor voice from a Stellaris mod.");
	connect(import, &QPushButton::clicked, this, [this] { Import(); });
	m_Edit = new QPushButton("Edit…");
	m_Delete = new QPushButton("Delete");
	auto close = new QPushButton("Close");
	connect(make, &QPushButton::clicked, this, [this] { Edit(QString()); });
	connect(m_Edit, &QPushButton::clicked, this, [this] { Edit(m_List->currentItem()->data(Qt::UserRole).toString()); });
	connect(m_List, &QListWidget::itemDoubleClicked, this, [this](QListWidgetItem* i) { Edit(i->data(Qt::UserRole).toString()); });
	connect(m_Delete, &QPushButton::clicked, this, [this] {
		const QString name = m_List->currentItem()->data(Qt::UserRole).toString();
		if(QMessageBox::question(this, "Voice packs", QString("Move the pack “%1” and everything in its folder to the trash?").arg(name)) != QMessageBox::Yes)
			return;
		if(!QFile::moveToTrash(m_Root + "/" + name))
			QMessageBox::warning(this, "Voice packs", "This drive has no trash. Delete the folder yourself, with the Open button.");
		Fill();
	});
	connect(close, &QPushButton::clicked, this, [this] { accept(); });
	connect(m_List, &QListWidget::currentRowChanged, this, [this](int at) {
		m_Edit->setEnabled(at >= 0);
		m_Delete->setEnabled(at >= 0);
	});
	auto side = new QVBoxLayout;
	side->addWidget(make);
	side->addWidget(import);
	side->addWidget(m_Edit);
	side->addWidget(m_Delete);
	side->addStretch();
	side->addWidget(close);
	auto middle = new QHBoxLayout;
	middle->addWidget(m_List, 1);
	middle->addLayout(side);
	auto layout = new QVBoxLayout(this);
	layout->addLayout(row);
	layout->addWidget(hint);
	layout->addLayout(middle, 1);
	FitToScreen(this, QSize(fontMetrics().height() * 34, fontMetrics().height() * 20));
	Fill();
}

void PacksDialog::Fill(const QString& select)
{
	m_List->clear();
	for(const QString& name : FindPacks(m_Root))
	{
		const int filled = FilesOf(m_Root + "/" + name, m_Lines).size();
		auto item = new QListWidgetItem(QString("%1  (%2 of %3)").arg(name).arg(filled).arg(m_Lines.size()), m_List);
		item->setData(Qt::UserRole, name);
		if(name == select)
			m_List->setCurrentItem(item);
	}
	m_Edit->setEnabled(m_List->currentRow() >= 0);
	m_Delete->setEnabled(m_List->currentRow() >= 0);
}

// A name that a folder can have, and that isn't taken.
static QString FreeName(const QString& root, QString name)
{
	name.replace('/', '-');
	while(name.startsWith('.'))
		name.remove(0, 1);
	name = name.trimmed().left(60);
	if(name.isEmpty())
		name = "Stellaris";
	QString free = name;
	for(int i = 2; QFileInfo::exists(root + "/" + free); i++)
		free = QString("%1 (%2)").arg(name).arg(i);
	return free;
}

void PacksDialog::Import()
{
	if(m_ImportFrom.isEmpty())
		m_ImportFrom = StellarisMods();
	const QString folder = PickFolder(this, "Choose a Stellaris mod with an advisor voice, or a folder with several", m_ImportFrom);
	if(folder.isEmpty())
		return;
	m_ImportFrom = folder;
	QApplication::setOverrideCursor(Qt::WaitCursor);
	const QVector<StellarisVoice> all = FindStellarisVoices(folder);
	QApplication::restoreOverrideCursor();
	QVector<StellarisVoice> voices;
	QStringList names;
	for(const StellarisVoice& v : all)
	{
		const int fits = SuggestFrom(v, m_Lines, nullptr).size();
		if(!fits)
			continue;
		voices << v;
		names << QString("%1  (%2 of %3)").arg(v.name).arg(fits).arg(m_Lines.size());
	}
	if(voices.isEmpty())
	{
		QMessageBox::information(this, "Import", "No sounds were found here that fit an announcement. A Stellaris mod with an advisor voice has a folder “sound” with an .asset file in it.");
		return;
	}
	int chosen = 0;
	if(voices.size() > 1)
	{
		const QString every = QString("All %1, each as a pack").arg(voices.size());
		bool ok = false;
		const QString answer = QInputDialog::getItem(this, "Import", "Which voice? Behind each: how many announcements it has something for.", QStringList(names) << every, 0, false, &ok);
		if(!ok)
			return;
		chosen = answer == every ? -1 : names.indexOf(answer);
	}
	if(chosen < 0)
	{
		QStringList problems;
		QApplication::setOverrideCursor(Qt::WaitCursor);
		for(const StellarisVoice& v : voices)
		{
			QString error;
			if(!SavePack(m_Root, FreeName(m_Root, v.name), QString(), SuggestFrom(v, m_Lines, nullptr), m_Lines, &error))
				problems << v.name + ": " + error;
		}
		QApplication::restoreOverrideCursor();
		Fill();
		if(!problems.isEmpty())
			Tell(this, "Import", QString(), problems);
		return;
	}
	QSet<QString> loose;
	const PackFiles files = SuggestFrom(voices[chosen], m_Lines, &loose);
	PackEditor editor(this, m_Root, QString(), m_Lines);
	editor.Suggest(FreeName(m_Root, voices[chosen].name), files, loose);
	if(editor.exec() != QDialog::Accepted)
		return;
	m_Made = editor.Name();
	Fill(m_Made);
}

void PacksDialog::Edit(const QString& name)
{
	PackEditor editor(this, m_Root, name, m_Lines);
	if(editor.exec() != QDialog::Accepted)
		return;
	if(name.isEmpty())
		m_Made = editor.Name();
	else if(name != editor.Name())
	{
		for(QString& now : m_Renamed)
			if(now == name)
				now = editor.Name();
		m_Renamed[name] = editor.Name();
		if(m_Made == name)
			m_Made = editor.Name();
	}
	Fill(editor.Name());
}

// OpenShores Hook Launcher: choose the game, its hooks and -exp, and start it.
//
// A hook is a folder with a hook.json and a library, which the game gets through
// LD_PRELOAD (see README.md). Nothing in the game's own folder is changed.
// voicepacks.cpp: sounds of the user's own for a hook's announcer; media.cpp: pictures and videos for its screens; music.cpp: music by situation.
// Uses the system's Qt 5, which the game needs as well.

#include "fit.h"
#include "media.h"
#include "ffmpeg.h"
#include "music.h"
#include "voicepacks.h"

#include <QtWidgets>
#include <cerrno>
#include <csignal>
#ifdef _WIN32
#include <windows.h>
#undef interface
#endif

// Something to choose for a hook. The hook reads the choice from settings.ini itself:
// options/<the hook's folder>/<id>.
struct Option
{
	QString id, name, chosen;
	QString page, group, help;		// Where it is in the window: a tab, a box in it, and a line of explanation.
	QVector<QPair<QString, QString>> choices;		// Value and name.
	QComboBox* box = nullptr;
	// Voice packs of the user's own, as more choices: "pack:<name>". options/<hook>/<packs> is the folder they are in.
	QString packs;
	QVector<PackLine> lines;
	// A folder with the user's own pictures and videos: options/<hook>/<media>.
	QString media;
	// A folder with music, and a folder in it for each situation: options/<hook>/<music>.
	QString music;
	QVector<MusicPlace> places;
};

struct Hook
{
	QVector<Option> options;
	QString id, name, description, library, log;
	QJsonObject json;
	bool isDefault = true;
	QCheckBox* box = nullptr;
	QLabel* state = nullptr;
	qint64 logStart = 0;
	bool launched = false;
};

static QString DataDir() { return QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + "/openshores-hook-launcher"; }
static QString UserHooks() { return DataDir() + "/hooks"; }

static QString StateDir()
{
#ifdef _WIN32
	return QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation);
#endif
	const QString state = qEnvironmentVariable("XDG_STATE_HOME");
	return state.isEmpty() ? QDir::homePath() + "/.local/state" : state;
}

static QJsonObject ReadJson(const QString& path, QString* error = nullptr)
{
	QFile f(path);
	QJsonParseError parse;
	if(!f.open(QIODevice::ReadOnly))
	{
		if(error)
			*error = f.errorString();
		return {};
	}
	const QJsonDocument doc = QJsonDocument::fromJson(f.readAll(), &parse);
	if(error && !doc.isObject())
		*error = parse.error ? parse.errorString() : QString("not a JSON object");
	return doc.object();
}

// The hooks in the AppImage (or the source folder), then the user's own. A user's
// hook replaces a bundled one with the same folder name.
static QVector<Hook> FindHooks(QStringList& problems)
{
	QMap<QString, Hook> found;
	const QString app = QCoreApplication::applicationDirPath();
#ifdef _WIN32
	const QString bundled = app + "/hooks";
#else
	const QString bundled = app + "/../share/openshores-hooks";
#endif
	for(const QString& root : { bundled, UserHooks() })
		for(const QFileInfo& folder : QDir(root).entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot))
		{
			const QString json = folder.filePath() + "/hook.json";
			QString error;
			const QJsonObject o = ReadJson(json, &error);
			Hook h;
			h.id = folder.fileName();
			h.json = o;
			h.name = o["name"].toString(h.id);
			h.description = o["description"].toString();
			h.library = folder.filePath() + "/" + o["library"].toString();
			h.log = o["log"].toString();
			h.isDefault = o["default"].toBool(true);
			for(const QJsonValue& v : o["options"].toArray())
			{
				const QJsonObject option = v.toObject();
				Option made;
				made.id = option["id"].toString();
				made.name = option["name"].toString(made.id);
				made.chosen = option["default"].toString();
				made.page = option["page"].toString(h.name);
				made.group = option["group"].toString(h.name);
				made.help = option["help"].toString();
				for(const QJsonValue& c : option["choices"].toArray())
					made.choices << qMakePair(c.toObject()["value"].toString(), c.toObject()["name"].toString());
				const QJsonObject packs = option["packs"].toObject();
				made.packs = packs["folder"].toString();
				made.media = option["media"].toString();
				made.music = option["music"].toObject()["folder"].toString();
				for(const QJsonValue& p : option["music"].toObject()["places"].toArray())
					made.places << MusicPlace{ p.toObject()["id"].toString(), p.toObject()["name"].toString() };
				for(const QJsonValue& l : packs["lines"].toArray())
				{
					PackLine line{ l.toObject()["id"].toString(), l.toObject()["name"].toString(), l.toObject()["group"].toString(), {} };
					for(const QJsonValue& e : l.toObject()["stellaris"].toArray())
						line.stellaris << e.toString();
					made.lines << line;
				}
				if(!made.id.isEmpty() && !made.choices.isEmpty())
					h.options << made;
			}
			if(error.isEmpty() && !QFileInfo(h.library).isFile())
				error = "its library is missing";
			if(error.isEmpty())
				found[h.id] = h;
			else
				problems << QString("%1: %2").arg(json, error);
		}
	return found.values().toVector();
}

static QString CacheDir() { return QStandardPaths::writableLocation(QStandardPaths::GenericCacheLocation) + "/openshores-hook-launcher"; }

// This program, as it can be started again: the AppImage, whose mount is gone later.
static QString Myself()
{
#ifdef _WIN32
	const QString image = qEnvironmentVariable("OPENSHORES_HOOK_STARTER");		// It finds the libraries for this program.
#else
	const QString image = qEnvironmentVariable("APPIMAGE");
#endif
	return image.isEmpty() ? QCoreApplication::applicationFilePath() : image;
}

// For the settings in the game: what there is to choose.
static bool TellGame(const QVector<Hook>& hooks)
{
	QJsonArray all;
	for(const Hook& h : hooks)
	{
		QJsonObject o = h.json;
		o["id"] = h.id;
		o["name"] = h.name;
		o["launched"] = h.launched;
		all << o;
	}
	QSaveFile f(CacheDir() + "/ingame.json");
	return QDir().mkpath(CacheDir()) && f.open(QIODevice::WriteOnly) && f.write(QJsonDocument(QJsonObject{ { "launcher", Myself() }, { "hooks", all } }).toJson()) > 0 && f.commit();
}

// The program itself, or the folder of an install.
static QString ResolveGame(QString path)
{
	path = path.trimmed();
	if(path.startsWith("~/"))
		path = QDir::homePath() + path.mid(1);
	for(const char* inside : { "/bin/OpenShores", "/OpenShores", "/OpenShores.exe" })
		if(QFileInfo(path).isDir() && QFileInfo(path + inside).isFile())
			return QDir::cleanPath(path + inside);
	return path;
}

static QStringList FindGames()
{
	const QString data = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation);
	// Where OpenShores' own launcher installed it, then its usual place.
	QString installed = ReadJson(data + "/OpenShores-Launcher/config.json")["installPath"].toString();
#ifdef _WIN32
	if(installed.isEmpty())
		installed = ReadJson(qEnvironmentVariable("APPDATA") + "/OpenShores-Launcher/config.json")["installPath"].toString();
#endif
	QStringList games;
	for(const QString& folder : { installed, data + "/OpenShores" })
	{
		const QString game = ResolveGame(folder);
		if(!folder.isEmpty() && QFileInfo(game).isFile() && !games.contains(game))
			games << game;
	}
	return games;
}

static QString CheckGame(const QString& game)
{
	QFile f(game);
	if(!QFileInfo(game).isFile())
		return "There is no OpenShores program here:\n" + game;
#ifdef _WIN32
	if(!f.open(QIODevice::ReadOnly) || f.read(2) != "MZ")
		return "This isn't a Windows program:\n" + game;
#else
	if(!f.open(QIODevice::ReadOnly) || f.read(4) != QByteArray("\x7f" "ELF"))
		return "This isn't a Linux program:\n" + game;
#endif
	if(!QFileInfo(game).isExecutable())
		return "This file isn't marked as executable:\n" + game;
	return {};
}

static bool KnowsExp(const QString& game)
{
	QFile f(game);
	return !QFileInfo(game).isFile() || !f.open(QIODevice::ReadOnly) || f.readAll().contains(QByteArray("-exp\0", 5));
}

// A copy of the library that stays when this program (and its AppImage's mount) is
// gone. Renamed into place, so a game that still uses the old copy keeps it.
static QString CacheLibrary(const Hook& h, QString& error)
{
#ifdef _WIN32
	// Here it is in a folder that stays, and a library in use can't be replaced.
	if(h.library.contains(';'))
		error = "A hook's path can't have a semicolon in it:\n" + h.library;
	return QDir::cleanPath(h.library);
#endif
	const QString dir = CacheDir();
	const QString target = dir + "/" + h.id + ".so";
	if(target.contains(' ') || target.contains(':'))
	{
		error = "A hook's path can't have a space or colon in it:\n" + target;
		return {};
	}
	QFile from(h.library);
	QSaveFile to(target);
	if(!QDir().mkpath(dir) || !from.open(QIODevice::ReadOnly) || !to.open(QIODevice::WriteOnly)
			|| to.write(from.readAll()) != from.size() || !to.commit())
	{
		error = QString("The hook “%1” couldn't be copied to\n%2").arg(h.name, target);
		return {};
	}
	return target;
}

class Window : public QWidget
{
public:
	Window() : m_Settings(QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation)
			+ "/openshores-hook-launcher/settings.ini", QSettings::IniFormat), m_Lock(CacheDir() + "/window.lock")
	{
		QDir().mkpath(CacheDir());
		m_Lock.setStaleLockTime(0);
		m_Lock.tryLock();
		setWindowTitle("OpenShores Hook Launcher");

		m_Tabs = new QTabWidget;
		m_Tabs->setObjectName("tabs");

		// Play: the game, and what is on.
		QVBoxLayout* play = Page("Play");
		m_Game = new QComboBox;
		m_Game->setObjectName("game");
		m_Game->setEditable(true);
		m_Game->setInsertPolicy(QComboBox::NoInsert);
		Narrow(m_Game);
		m_Game->addItems(FindGames());
		if(m_Settings.contains("game"))
			m_Game->setEditText(m_Settings.value("game").toString());
		auto browse = new QPushButton("Browse…");
		connect(browse, &QPushButton::clicked, this, [this] { Browse(); });
		auto gameRow = new QHBoxLayout;
		gameRow->addWidget(m_Game, 1);
		gameRow->addWidget(browse);
		Group(play, "Game")->addLayout(gameRow);

		QVBoxLayout* features = Group(play, "Hooks");
		QStringList problems;
		m_Hooks = FindHooks(problems);
		for(Hook& h : m_Hooks)
			AddHook(features, h);
		if(m_Hooks.isEmpty())
			features->addWidget(Text("No hooks found."));
		if(!problems.isEmpty())
			features->addWidget(Text("Skipped:\n" + Breakable(problems.join('\n'))));
		// The options, each on its own subject's page.
		for(Hook& h : m_Hooks)
			for(Option& o : h.options)
				AddOption(h, o);

		QVBoxLayout* advanced = Page("Advanced");
		QVBoxLayout* start = Group(advanced, "How the game starts");
		m_Exp = new QCheckBox("Experimental graphics (-exp)");
		m_Exp->setObjectName("exp");
		m_Exp->setChecked(m_Settings.value("exp", false).toBool());
		m_ExpNote = Text("This game build doesn't know -exp and will ignore it. Update the game first.");
		m_Env = new QLineEdit(m_Settings.value("env").toString());
		m_Env->setObjectName("env");
#ifdef _WIN32
		m_Env->setPlaceholderText("Optional");
#else
		m_Env->setPlaceholderText("Optional, for example DRI_PRIME=1");
#endif
		auto envLabel = new QLabel("Environment variables");
		envLabel->setBuddy(m_Env);
		start->addWidget(m_Exp);
		start->addWidget(m_ExpNote);
		start->addWidget(envLabel);
		start->addWidget(m_Env);
		start->addWidget(Text("NAME=value, separated by spaces. Put one with a space in double quotes: \"NAME=a b\"."));
		QVBoxLayout* files = Group(advanced, "Files");
		auto folder = new QPushButton("Open hooks folder");
		connect(folder, &QPushButton::clicked, this, [] {
			QDir().mkpath(UserHooks());
			QDesktopServices::openUrl(QUrl::fromLocalFile(UserHooks()));
		});
		auto output = new QPushButton("Open game messages");
		connect(output, &QPushButton::clicked, this, [this] { OpenLog(Output(), "They are kept when the game is first started from here."); });
		files->addWidget(Text("Put hooks of your own in the hooks folder, then start this launcher again. The game messages are what the game itself said since it was last started from here."));
		files->addWidget(folder, 0, Qt::AlignLeft);
		files->addWidget(output, 0, Qt::AlignLeft);
		for(QVBoxLayout* page : m_Pages)
			page->addStretch();

		m_Status = Text(QString());
		m_Status->setObjectName("status");
		m_Launch = new QPushButton("Launch");
		m_Launch->setObjectName("launch");
		m_Launch->setDefault(true);
		connect(m_Launch, &QPushButton::clicked, this, [this] { Launch(); });
		auto bottom = new QHBoxLayout;
		bottom->addWidget(m_Status, 1);
		bottom->addWidget(m_Launch);

		auto layout = new QVBoxLayout(this);
		layout->addWidget(m_Tabs, 1);
		layout->addLayout(bottom);

		connect(m_Game, &QComboBox::editTextChanged, this, [this] { GameChanged(); });
		GameChanged();
		m_Timer.setInterval(1000);
		connect(&m_Timer, &QTimer::timeout, this, [this] { Watch(); });
		// What is changed in the game is followed here.
		m_Seen = Stamp();
		auto follow = new QTimer(this);
		connect(follow, &QTimer::timeout, this, [this] { Follow(); });
		follow->start(1000);
		FitToScreen(this, m_Settings.value("window", QSize(fontMetrics().height() * 32, fontMetrics().height() * 30)).toSize());
	}

protected:
	void closeEvent(QCloseEvent* e) override
	{
		Save();
		e->accept();
	}

private:
	// A tab that scrolls when the window is small; made when it is first asked for.
	QVBoxLayout* Page(const QString& name)
	{
		if(m_Pages.contains(name))
			return m_Pages[name];
		auto inside = new QWidget;
		auto scroll = new QScrollArea;
		scroll->setWidget(inside);
		scroll->setWidgetResizable(true);
		scroll->setFrameShape(QFrame::NoFrame);
		// The tab's own background, not that of a list.
		scroll->viewport()->setAutoFillBackground(false);
		inside->setAutoFillBackground(false);
		m_Tabs->addTab(scroll, QString(name).replace("&", "&&"));
		return m_Pages[name] = new QVBoxLayout(inside);
	}

	static QVBoxLayout* Group(QVBoxLayout* page, const QString& name)
	{
		auto box = new QGroupBox(QString(name).replace("&", "&&"));
		page->addWidget(box);
		return new QVBoxLayout(box);
	}

	QString Stamp() const
	{
		const QFileInfo f(m_Settings.fileName());
		return QString("%1 %2").arg(f.lastModified().toMSecsSinceEpoch()).arg(f.size());
	}

	void Follow()
	{
		const QString stamp = Stamp();
		if(stamp == m_Seen)
			return;
		m_Seen = stamp;
		m_Settings.sync();
		for(Hook& h : m_Hooks)
		{
			h.box->setChecked(m_Settings.value("hooks/" + h.id, h.box->isChecked()).toBool());
			for(Option& o : h.options)
			{
				const QString root = "options/" + h.id + "/", chosen = m_Settings.value(root + o.id, o.box->currentData()).toString();
				if(chosen != o.box->currentData().toString())
				{
					FillOption(h, o, chosen);
					Prepare(h, o);
				}
				if(!o.media.isEmpty() && m_Media->Folder() != m_Settings.value(root + o.media, m_Media->Folder()).toString())
					m_Media->SetFolder(m_Settings.value(root + o.media).toString());
				if(!o.music.isEmpty() && m_Music->Folder() != m_Settings.value(root + o.music, m_Music->Folder()).toString())
					m_Music->SetFolder(m_Settings.value(root + o.music).toString());
			}
		}
	}

	static QLabel* Text(const QString& text)
	{
		auto label = new QLabel(text);
		label->setTextFormat(Qt::PlainText);
		label->setWordWrap(true);
		return label;
	}

	// Its longest entry doesn't decide how wide the window must be.
	static void Narrow(QComboBox* box)
	{
		box->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
		box->setMinimumContentsLength(16);
		box->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
	}

	void OpenLog(const QString& log, const QString& when)
	{
		if(QFileInfo(log).isFile())
			QDesktopServices::openUrl(QUrl::fromLocalFile(log));
		else
			QMessageBox::information(this, "Nothing there yet", when);
	}

	void AddHook(QVBoxLayout* list, Hook& h)
	{
		h.box = new QCheckBox(h.name);
		h.box->setObjectName("hook-" + h.id);
		h.box->setChecked(m_Settings.value("hooks/" + h.id, h.isDefault).toBool());
		connect(h.box, &QCheckBox::toggled, this, [this, key = "hooks/" + h.id](bool on) {
			m_Settings.setValue(key, on);
			m_Settings.sync();
		});
		h.state = new QLabel;
		h.state->setObjectName("state-" + h.id);
		h.state->setTextFormat(Qt::PlainText);
		auto row = new QHBoxLayout;
		row->addWidget(h.box);
		row->addStretch();
		row->addWidget(h.state);
		if(!h.log.isEmpty())
		{
			auto button = new QPushButton("Log");
			button->setAccessibleName("Log of " + h.name);
			connect(button, &QPushButton::clicked, this, [this, log = StateDir() + "/" + h.log] { OpenLog(log, "The hook makes its log when the game first starts with it."); });
			row->addWidget(button);
		}
		list->addLayout(row);
		auto text = Text(h.description);
		text->setIndent(24);
		list->addWidget(text);
	}

	void AddOption(Hook& h, Option& o)
	{
		QVBoxLayout* page = Page(o.page);
		const QString note = h.id + "/" + o.page;
		if(!m_Notes.contains(note))
		{
			auto label = m_Notes[note] = Text(QString("“%1” is off, so this does nothing now. Turn it on under Play.").arg(h.name));
			page->addWidget(label);
			label->setVisible(!h.box->isChecked());
			connect(h.box, &QCheckBox::toggled, label, [label](bool on) { label->setVisible(!on); });
		}
		const QString place = o.page + "/" + o.group;
		if(!m_Groups.contains(place))
			m_Groups[place] = Group(page, o.group);
		QVBoxLayout* group = m_Groups[place];

		o.box = new QComboBox;
		o.box->setObjectName("option-" + h.id + "-" + o.id);
		Narrow(o.box);
		const QString key = "options/" + h.id + "/" + o.id;
		FillOption(h, o, m_Settings.value(key, o.chosen).toString());
		// Written at once: a running game follows.
		connect(o.box, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this, key, box = o.box] {
			m_Settings.setValue(key, box->currentData());
			m_Settings.sync();
		});
		if(!o.packs.isEmpty())
			connect(o.box, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this, &h, &o] { Prepare(h, o); });
		auto label = new QLabel(o.name);
		label->setBuddy(o.box);
		auto row = new QHBoxLayout;
		row->addWidget(label);
		row->addWidget(o.box, 1);
		group->addLayout(row);
		if(!o.packs.isEmpty())
		{
			auto button = new QPushButton("Voice packs…");
			button->setObjectName("packs-" + h.id + "-" + o.id);
			connect(button, &QPushButton::clicked, this, [this, &h, &o] { Packs(h, o); });
			row->addWidget(button);
		}
		if(!o.help.isEmpty())
			group->addWidget(Text(o.help));
		if(!o.music.isEmpty())
		{
			const QString where = "options/" + h.id + "/" + o.music;
			Group(page, "Your music")->addWidget(m_Music = new MusicFolders(m_Settings.value(where, DataDir() + "/music").toString(), o.places, [this, where](const QString& folder) {
				m_Settings.setValue(where, folder);
				m_Settings.sync();
			}));
		}
		if(o.media.isEmpty())
			return;
		const QString where = "options/" + h.id + "/" + o.media;
		m_Media = new MediaLibrary(this);
		auto state = new ShortLabel;
		state->setObjectName("media-state");
		auto button = new QPushButton("Pictures and videos…");
		button->setObjectName("media-" + h.id + "-" + o.id);
		auto files = new QHBoxLayout;
		files->addWidget(state, 1);
		files->addWidget(button);
		group->addLayout(files);
		m_Media->changed = [this, state] {
			state->setText(MediaState(*m_Media));
			state->setToolTip(m_Media->Folder());
#ifdef _WIN32
			// Once: after a no there is still the button beside the videos.
			if(m_Media->WantsFfmpeg() && !m_Settings.value("ffmpeg-asked", false).toBool())
			{
				m_Settings.setValue("ffmpeg-asked", true);
				m_Settings.sync();
				QTimer::singleShot(0, this, [this] {
					if(AskForFfmpeg(QApplication::activeModalWidget() ? QApplication::activeModalWidget() : this))
						m_Media->Look();
				});
			}
#endif
		};
		m_Media->SetFolder(m_Settings.value(where, DataDir() + "/media").toString());
		m_Media->changed();
		connect(button, &QPushButton::clicked, this, [this, where] {
			MediaDialog dialog(this, *m_Media, [this, where](const QString& folder) {
				m_Settings.setValue(where, folder);
				m_Settings.sync();
			});
			dialog.exec();
		});
	}

	QString PackKey(const Hook& h, const Option& o) const { return "options/" + h.id + "/" + o.packs; }
	QString PackRoot(const Hook& h, const Option& o) const { return m_Settings.value(PackKey(h, o), DataDir() + "/voices").toString(); }

	void FillOption(const Hook& h, Option& o, const QString& chosen)
	{
		const QSignalBlocker quiet(o.box);
		o.box->clear();
		for(const auto& c : o.choices)
			o.box->addItem(c.second, c.first);
		if(!o.packs.isEmpty())
		{
			const QStringList packs = FindPacks(PackRoot(h, o));
			if(!packs.isEmpty())
				o.box->insertSeparator(o.box->count());
			for(const QString& p : packs)
				o.box->addItem(p, "pack:" + p);
			// Its folder may be on a drive that isn't there now.
			if(chosen.startsWith("pack:") && o.box->findData(chosen) < 0)
				o.box->addItem(chosen.mid(5) + " (not found)", chosen);
		}
		o.box->setCurrentIndex(qMax(0, o.box->findData(chosen)));
	}

	void Prepare(const Hook& h, const Option& o)
	{
		const QString chosen = o.box->currentData().toString();
		if(!chosen.startsWith("pack:"))
			return;
		const QStringList problems = PreparePack(PackRoot(h, o) + "/" + chosen.mid(5), o.lines);
		if(!problems.isEmpty())
			Tell(this, "Voice pack", "These announcements stay silent:", problems);
	}

	void Packs(const Hook& h, Option& o)
	{
		PacksDialog dialog(this, PackRoot(h, o), o.lines, [&](const QString& folder) {
			m_Settings.setValue(PackKey(h, o), folder);
			m_Settings.sync();
		});
		dialog.exec();
		QString chosen = o.box->currentData().toString();
		if(!dialog.Made().isEmpty())
			chosen = "pack:" + dialog.Made();
		else if(chosen.startsWith("pack:"))
			chosen = "pack:" + dialog.Renamed(chosen.mid(5));
		FillOption(h, o, chosen);
		m_Settings.setValue("options/" + h.id + "/" + o.id, o.box->currentData());
		m_Settings.sync();
		Prepare(h, o);
	}

	void GameChanged() { m_ExpNote->setVisible(!KnowsExp(ResolveGame(m_Game->currentText()))); }

	void Browse()
	{
		const QString path = QFileDialog::getOpenFileName(this, "Choose the OpenShores program",
				QFileInfo(ResolveGame(m_Game->currentText())).path(), "OpenShores (OpenShores OpenShores.exe);;All files (*)");
		if(!path.isEmpty())
			m_Game->setEditText(path);
	}

	void Save()
	{
		Follow();		// Never back over what was changed in the game.
		m_Settings.setValue("game", m_Game->currentText().trimmed());
		m_Settings.setValue("env", m_Env->text());
		m_Settings.setValue("exp", m_Exp->isChecked());
		if(!isMaximized() && !isFullScreen())
			m_Settings.setValue("window", size());
		for(const Hook& h : m_Hooks)
		{
			m_Settings.setValue("hooks/" + h.id, h.box->isChecked());
			for(const Option& o : h.options)
				m_Settings.setValue("options/" + h.id + "/" + o.id, o.box->currentData());
		}
		m_Settings.sync();
	}

	void Fail(const QString& why) { QMessageBox::warning(this, "OpenShores can't start", Breakable(why)); }

	void Launch()
	{
		const QString game = QFileInfo(ResolveGame(m_Game->currentText())).absoluteFilePath();
		QString error = CheckGame(game);
		if(!error.isEmpty())
			return Fail(error);

		QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
		// The AppImage's own variables and a leftover preload (Steam's overlay) aren't for the game.
		for(const char* name : { "LD_PRELOAD", "APPDIR", "APPIMAGE", "ARGV0", "OWD" })
			env.remove(name);
		// The game steers by moving the pointer back to the middle of its window. A Wayland window
		// can't do that, and the view keeps turning; through X11 (XWayland) it can.
#ifndef _WIN32
		if(!env.value("DISPLAY").isEmpty())
			env.insert("QT_QPA_PLATFORM", "xcb");
#endif
		for(const QString& item : QProcess::splitCommand(m_Env->text()))
		{
			const int at = item.indexOf('=');
			if(at < 1)
				return Fail(QString("In the environment field, “%1” isn't NAME=value.").arg(item));
			env.insert(item.left(at), item.mid(at + 1));
		}
		QStringList preload;
		for(Hook& h : m_Hooks)
		{
			h.launched = h.box->isChecked();
			h.state->clear();
			if(!h.launched)
				continue;
			preload << CacheLibrary(h, error);
			if(!error.isEmpty())
				return Fail(error);
			for(const Option& o : h.options)
				if(!o.packs.isEmpty())
				{
					// All of them: another can be chosen in the game.
					for(const QString& p : FindPacks(PackRoot(h, o)))
						if("pack:" + p != o.box->currentData().toString())
							PreparePack(PackRoot(h, o) + "/" + p, o.lines);
					Prepare(h, o);
				}
			h.logStart = QFileInfo(StateDir() + "/" + h.log).size();
		}
#ifdef _WIN32
		// Qt in the game loads our plugin, and that the hooks. Others, like Drydock's, stay.
		env.remove("OPENSHORES_HOOKS");
		if(!preload.isEmpty())
		{
			const auto add = [&](const char* name, const QString& what, const char* between) {
				const QString now = env.value(name);
				if(!now.split(between).contains(what))
					env.insert(name, now.isEmpty() ? what : what + between + now); };
			env.insert("OPENSHORES_HOOKS", preload.join(';'));
			add("QT_PLUGIN_PATH", QDir::toNativeSeparators(QCoreApplication::applicationDirPath() + "/plugins"), ";");
			add("QT_QPA_GENERIC_PLUGINS", "openshoreshooks", ",");
		}
#else
		if(env.contains("LD_PRELOAD"))		// From the environment field.
			preload << env.value("LD_PRELOAD");
		if(!preload.isEmpty())
			env.insert("LD_PRELOAD", preload.join(':'));
#endif

		Save();
		if(!TellGame(m_Hooks))
			return Fail("There is no room, or no permission, to write in\n" + CacheDir());
		QDir().mkpath(DataDir());
		QProcess p;
		p.setProgram(game);
		if(m_Exp->isChecked())
			p.setArguments({ "-exp" });
		p.setProcessEnvironment(env);
		p.setWorkingDirectory(QFileInfo(game).path());
		p.setStandardInputFile(QProcess::nullDevice());
		p.setProcessChannelMode(QProcess::MergedChannels);
		p.setStandardOutputFile(Output());
		p.setStandardErrorFile(Output(), QIODevice::Append);
		// Detached: the game stays open when this window is closed.
		if(!p.startDetached(&m_Pid))
			return Fail("The game couldn't be started:\n" + p.errorString());
		m_Launch->setEnabled(false);
		m_Status->setText("OpenShores is running.");
		m_Started.start();
		m_Timer.start();
	}

	static QString Output() { return DataDir() + "/game-output.log"; }

	void Watch()
	{
		for(Hook& h : m_Hooks)
			if(h.launched && !h.log.isEmpty())
				ShowState(h);
#ifdef _WIN32
		if(HANDLE process = OpenProcess(SYNCHRONIZE, FALSE, DWORD(m_Pid)))
		{
			const bool runs = WaitForSingleObject(process, 0) == WAIT_TIMEOUT;
			CloseHandle(process);
			if(runs)
				return;
		}
#else
		if(kill(pid_t(m_Pid), 0) == 0 || errno == EPERM)
			return;
#endif
		m_Timer.stop();
		m_Launch->setEnabled(true);
		m_Status->setText(m_Started.elapsed() > 10000 ? "OpenShores has closed."
				: "OpenShores closed right after it started. See “Open game messages” under Advanced.");
	}

	// What the hook wrote since the launch: "] on: ..." or "] off: ...".
	void ShowState(Hook& h)
	{
		QFile f(StateDir() + "/" + h.log);
		if(!f.open(QIODevice::ReadOnly))
			return;
		f.seek(f.size() >= h.logStart ? h.logStart : 0);
		for(const QString& line : QString::fromUtf8(f.read(65536)).split('\n'))
		{
			const int off = line.indexOf("] off: ");
			if(off >= 0)
			{
				h.state->setText("Off for this game");
				h.state->setToolTip(line.mid(off + 7));
			}
			else if(line.contains("] on: "))
			{
				h.state->setText("On");
				h.state->setToolTip({});
			}
		}
	}

	QSettings m_Settings;
	QComboBox* m_Game;
	QCheckBox* m_Exp;
	QLabel *m_ExpNote, *m_Status;
	QLineEdit* m_Env;
	QTabWidget* m_Tabs;
	QMap<QString, QVBoxLayout*> m_Pages, m_Groups;
	QMap<QString, QLabel*> m_Notes;
	QPushButton* m_Launch;
	QVector<Hook> m_Hooks;
	QTimer m_Timer;
	QElapsedTimer m_Started;
	MediaLibrary* m_Media = nullptr;
	MusicFolders* m_Music = nullptr;
	QString m_Seen;
	QLockFile m_Lock;		// While this window is there, it prepares the pictures.
	qint64 m_Pid = 0;
};

// Asked for by the settings in the game: prepares the pictures and videos, without a window. An open window does it by itself.
static int PrepareMedia()
{
	QDir().mkpath(CacheDir());
	QLockFile window(CacheDir() + "/window.lock"), turn(CacheDir() + "/media.lock");
	window.setStaleLockTime(0);
	turn.setStaleLockTime(0);
	if(!window.tryLock())
		return 0;
	window.unlock();
	if(!turn.tryLock(600000))
		return 1;
	QStringList problems;
	QString folder;
	const QSettings settings(QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + "/openshores-hook-launcher/settings.ini", QSettings::IniFormat);
	for(const Hook& h : FindHooks(problems))
		for(const Option& o : h.options)
			if(!o.media.isEmpty())
				folder = settings.value("options/" + h.id + "/" + o.media, DataDir() + "/media").toString();
	if(folder.isEmpty())
		return 1;
	MediaLibrary library(nullptr);
	library.changed = [&] { if(!library.Busy()) QCoreApplication::quit(); };
	library.SetFolder(folder);
	return library.Busy() ? QCoreApplication::exec() : 0;
}

#ifndef LAUNCHER_TEST
int main(int argc, char** argv)
{
	if(argc > 1 && !qstrcmp(argv[1], "--prepare-media"))
	{
		QCoreApplication app(argc, argv);
		return PrepareMedia();
	}
	QApplication app(argc, argv);
	app.setApplicationName("OpenShores Hook Launcher");
	app.setDesktopFileName("openshores-hook-launcher");
	#ifdef _WIN32
	app.setWindowIcon(QIcon(QCoreApplication::applicationDirPath() + "/openshores-hook-launcher.png"));
#else
	app.setWindowIcon(QIcon(QCoreApplication::applicationDirPath() + "/../share/icons/hicolor/256x256/apps/openshores-hook-launcher.png"));
#endif
	Window w;
	w.show();
	return app.exec();
}
#endif

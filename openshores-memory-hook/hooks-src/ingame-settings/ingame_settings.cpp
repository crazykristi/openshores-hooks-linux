// The hooks' settings inside the game: a tab "Hooks" in the game's own Settings window, and a key that opens it.
// Only Qt, no functions or addresses of the client: its window is known by the name of its class. The launcher writes
// what there is to choose (ingame.json in its cache) when it starts the game; choices go to its settings.ini, where the
// hooks see them by themselves.
#include <QtWidgets>
#include <cstdarg>
#include <cstdio>
#include <unistd.h>

namespace {

QString Cache() { return QStandardPaths::writableLocation(QStandardPaths::GenericCacheLocation) + "/openshores-hook-launcher"; }
QString Data() { return QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + "/openshores-hook-launcher"; }
QString SettingsFile() { return QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + "/openshores-hook-launcher/settings.ini"; }

void Log(const QString& text)
{
	const QString state = QString::fromLocal8Bit(qgetenv("XDG_STATE_HOME"));
#ifdef _WIN32
	const QString usual = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation);
#else
	const QString usual = QDir::homePath() + "/.local/state";
#endif
	const QString dir = (state.isEmpty() ? usual : state) + "/openshores-ingame-settings";
	QDir().mkpath(dir);
	QFile f(dir + "/hook.log");
	if(f.open(QIODevice::Append))
		f.write(QString("%1 [%2] %3\n").arg(QDateTime::currentDateTime().toString("yyyy-MM-dd HH:mm:ss")).arg(getpid()).arg(text).toUtf8());
}

QVariant Read(const QString& key, const QVariant& usual) { return QSettings(SettingsFile(), QSettings::IniFormat).value(key, usual); }
void Write(const QString& key, const QVariant& value)
{
	QSettings s(SettingsFile(), QSettings::IniFormat);
	if(s.value(key) == value)
		return;
	s.setValue(key, value);
	s.sync();
	if(s.status() != QSettings::NoError)
		Log("the settings can't be written: " + SettingsFile());
}

// Another program, without the hooks in it.
bool Start(const QString& program, const QStringList& arguments)
{
	QProcess p;
	QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
	env.remove("LD_PRELOAD");
	p.setProcessEnvironment(env);
	p.setProgram(program);
	p.setArguments(arguments);
	return p.startDetached();
}

bool OpenFolder(const QString& folder)
{
#ifdef _WIN32
	return QDesktopServices::openUrl(QUrl::fromLocalFile(folder));
#else
	return Start("xdg-open", QStringList(folder));
#endif
}

QString PickFolder(QWidget* parent, const QString& title, QString from)
{
	// Not the desktop's own window: KDE's doesn't take the folder that is clicked.
	QFileDialog dialog(parent, title);
	dialog.setOption(QFileDialog::DontUseNativeDialog);
	dialog.setFileMode(QFileDialog::Directory);
	dialog.setOption(QFileDialog::ShowDirsOnly);
	while(!QFileInfo(from).isDir() && QFileInfo(from).path() != from)
		from = QFileInfo(from).path();
	dialog.setDirectory(from);
	return dialog.exec() == QDialog::Accepted ? dialog.selectedFiles().value(0) : QString();
}

QLabel* Text(const QString& text)
{
	QLabel* l = new QLabel(text);
	l->setTextFormat(Qt::PlainText);
	l->setWordWrap(true);
	return l;
}

// Turning the wheel over it scrolls the page, unless it was clicked.
class ChoiceBox : public QComboBox
{
protected:
	void wheelEvent(QWheelEvent* e) override
	{
		if(hasFocus())
			QComboBox::wheelEvent(e);
		else
			e->ignore();
	}
};

class Page : public QScrollArea
{
public:
	Page()
	{
		setObjectName("hooks-page");
		QWidget* inside = new QWidget;
		m_Layout = new QVBoxLayout(inside);
		setWidget(inside);
		setWidgetResizable(true);
		setFrameShape(QFrame::NoFrame);
		viewport()->setAutoFillBackground(false);
		inside->setAutoFillBackground(false);

		QFile f(Cache() + "/ingame.json");
		if(f.open(QIODevice::ReadOnly))
			m_All = QJsonDocument::fromJson(f.readAll()).object();
		const QJsonArray hooks = m_All["hooks"].toArray();
		if(hooks.isEmpty())
			m_Layout->addWidget(Text("Start the game from the OpenShores Hook Launcher to see its settings here."));
		else
			m_Layout->addWidget(Text("Changes work at once, and are the launcher's settings as well."));
		for(const QJsonValue& h : hooks)
			if(h.toObject()["launched"].toBool())
				for(const QJsonValue& o : h.toObject()["options"].toArray())
					AddOption(h.toObject()["id"].toString(), o.toObject());
		if(!hooks.isEmpty())
		{
			QVBoxLayout* group = Group("When the game starts next");
			for(const QJsonValue& v : hooks)
			{
				const QJsonObject h = v.toObject();
				const QString key = "hooks/" + h["id"].toString();
				QCheckBox* box = new QCheckBox(h["name"].toString());
				box->setObjectName("hooks-" + h["id"].toString());
				box->setToolTip("<html>" + h["description"].toString().toHtmlEscaped() + "</html>");
				box->setChecked(Read(key, h["default"].toBool(true)).toBool());
				connect(box, &QCheckBox::toggled, box, [key](bool on) { Write(key, on); });
				group->addWidget(box);
			}
		}
		m_Layout->addStretch();
	}
	// No wider than it must be: the game's window takes the size of its largest tab.
	QSize sizeHint() const override { return QSize(fontMetrics().averageCharWidth() * 70, fontMetrics().height() * 24); }

private:
	QVBoxLayout* Group(const QString& name)
	{
		if(!m_Groups.contains(name))
		{
			QGroupBox* box = new QGroupBox(QString(name).replace("&", "&&"));
			m_Layout->addWidget(box);
			m_Groups[name] = new QVBoxLayout(box);
			// The game's style lets the title reach into the box.
			QMargins room = m_Groups[name]->contentsMargins();
			room.setTop(qMax(room.top(), fontMetrics().height() * 2 / 3));
			m_Groups[name]->setContentsMargins(room);
		}
		return m_Groups[name];
	}

	void AddOption(const QString& hook, const QJsonObject& o)
	{
		const QString root = "options/" + hook + "/", key = root + o["id"].toString();
		QVBoxLayout* group = Group(o["group"].toString());
		QComboBox* box = new ChoiceBox;
		box->setObjectName("hooks-" + hook + "-" + o["id"].toString());
		box->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
		box->setMinimumContentsLength(16);
		box->setFocusPolicy(Qt::StrongFocus);
		for(const QJsonValue& c : o["choices"].toArray())
			box->addItem(c.toObject()["name"].toString(), c.toObject()["value"].toString());
		const QString chosen = Read(key, o["default"].toString()).toString();
		if(o.contains("packs"))
		{
			const QString folder = Read(root + o["packs"].toObject()["folder"].toString(), Data() + "/voices").toString();
			for(const QString& p : QDir(folder).entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name | QDir::IgnoreCase))
				box->addItem(p, "pack:" + p);
			if(chosen.startsWith("pack:") && box->findData(chosen) < 0)
				box->addItem(chosen.mid(5) + " (not found)", chosen);
		}
		box->setCurrentIndex(qMax(0, box->findData(chosen)));
		connect(box, static_cast<void (QComboBox::*)(int)>(&QComboBox::currentIndexChanged), box, [key, box] { Write(key, box->currentData()); });
		QHBoxLayout* row = new QHBoxLayout;
		QLabel* name = new QLabel(o["name"].toString());
		name->setBuddy(box);
		row->addWidget(name);
		row->addWidget(box, 1);
		group->addLayout(row);
		if(!o["help"].toString().isEmpty())
			group->addWidget(Text(o["help"].toString()));
		if(o.contains("music"))
			AddFolder(group, root + o["music"].toObject()["folder"].toString(), Data() + "/music", "music", false);
		if(o.contains("media"))
			AddFolder(group, root + o["media"].toString(), Data() + "/media", "media", true);
	}

	void AddFolder(QVBoxLayout* group, const QString& key, const QString& usual, const QString& name, bool prepared)
	{
		QLabel* where = Text(QString());
		where->setObjectName("hooks-folder-" + name);
		const QString launcher = m_All["launcher"].toString();
		const auto tell = [where, key, usual, prepared] {
			const QString folder = Read(key, usual).toString();
			QString text = "Folder: " + QString(folder).replace("/", "/" + QString(QChar(0x200B)));
			QFile list(Cache() + "/media/list");
			if(prepared)
				text += QString("\n%1 ready").arg(list.open(QIODevice::ReadOnly) ? list.readAll().split('\n').size() - 1 : 0);
			if(where->text() != text)
				where->setText(text); };
		const auto prepare = [launcher, prepared] {
			if(prepared && !launcher.isEmpty() && !Start(launcher, QStringList("--prepare-media")))
				Log("the launcher couldn't be started to prepare the files: " + launcher); };
		tell();
		QTimer* again = new QTimer(where);
		connect(again, &QTimer::timeout, where, [where, tell] { if(where->isVisible()) tell(); });
		again->start(1500);
		QPushButton* change = new QPushButton("Change folder…");
		change->setAutoDefault(false);
		connect(change, &QPushButton::clicked, this, [this, key, usual, tell, prepare] {
			const QString folder = PickFolder(window(), "Choose a folder", Read(key, usual).toString());
			if(folder.isEmpty())
				return;
			Write(key, folder);
			tell();
			prepare(); });
		QPushButton* other = new QPushButton(prepared ? "Look for new files" : "Open folder");
		other->setAutoDefault(false);
		connect(other, &QPushButton::clicked, this, [key, usual, prepared, prepare] {
			const QString folder = Read(key, usual).toString();
			if(prepared)
				prepare();
			else if(!QDir().mkpath(folder) || !OpenFolder(folder))
				Log("the folder couldn't be opened"); });
		QHBoxLayout* row = new QHBoxLayout;
		row->addWidget(change);
		row->addWidget(other);
		row->addStretch();
		group->addWidget(where);
		group->addLayout(row);
	}

	QJsonObject m_All;
	QVBoxLayout* m_Layout;
	QHash<QString, QVBoxLayout*> m_Groups;
};

// The game makes its window anew each time that it is opened.
void AddTab(QWidget* window, bool shown)
{
	if(window->property("hooks-tab").isValid())
		return;
	QTabBar* tabs = window->findChild<QTabBar*>(QString(), Qt::FindDirectChildrenOnly);
	QStackedLayout* pages = 0;
	for(QStackedLayout* p : window->findChildren<QStackedLayout*>())
		if(tabs && p->count() == tabs->count() && p->parentWidget() == window)
			pages = p;
	if(!pages)
	{
		if(!shown)
			return;				// Not finished yet.
		window->setProperty("hooks-tab", -1);
		Log("off: the game's Settings window isn't as expected, so it has no tab for the hooks");
		return;
	}
	const int page = pages->addWidget(new Page);
	const int tab = tabs->addTab(tabs->tabIcon(tabs->count() - 1), "Hooks");
	tabs->setTabToolTip(tab, "<html><b>Hooks</b><br>Settings of the OpenShores Hook Launcher.</html>");
	window->setProperty("hooks-tab", page == tab ? tab : -1);
	static bool told = false;
	if(!told)
		Log("the tab is in the Settings window");
	told = true;
}

QWidget* SettingsWindow()
{
	for(QWidget* w : QApplication::topLevelWidgets())
		if(w->isVisible() && w->inherits("AuSettingsDialog"))
			return w;
	return 0;
}

void Toggle()
{
	QWidget* window = SettingsWindow();
	QTabBar* tabs = window ? window->findChild<QTabBar*>(QString(), Qt::FindDirectChildrenOnly) : 0;
	const int tab = window ? window->property("hooks-tab").toInt() : -1;
	if(window && tabs && tab >= 0 && tabs->currentIndex() != tab)
	{
		tabs->setCurrentIndex(tab);
		window->raise();
		window->activateWindow();
		return;
	}
	// The game's own way to open and close it.
	for(QWidget* w : QApplication::topLevelWidgets())
		if(w->metaObject()->indexOfMethod("ToggleSettingsUi()") >= 0)
		{
			QMetaObject::invokeMethod(w, "ToggleSettingsUi", Qt::DirectConnection);
			window = SettingsWindow();
			tabs = window ? window->findChild<QTabBar*>(QString(), Qt::FindDirectChildrenOnly) : 0;
			if(tabs && window->property("hooks-tab").toInt() >= 0)
				tabs->setCurrentIndex(window->property("hooks-tab").toInt());
			return;
		}
	static bool told = false;
	if(!told)
		Log("the key: the game has no window to open yet");
	told = true;
}

// Wide enough for all of the tabs, where the screen is.
void Widen(QWidget* window)
{
	QTabBar* tabs = window->findChild<QTabBar*>(QString(), Qt::FindDirectChildrenOnly);
	if(!tabs || window->property("hooks-tab").toInt() < 0 || !window->screen())
		return;
	const QRect screen = window->screen()->availableGeometry();
	const int wanted = qMin(tabs->sizeHint().width() + window->width() - tabs->width(), screen.width());
	if(wanted <= window->width())
		return;
	window->resize(wanted, window->height());
	if(window->geometry().right() > screen.right())
		window->move(qMax(screen.left(), screen.right() - wanted + 1), window->y());
}

class Watcher : public QObject
{
public:
	explicit Watcher(QObject* parent) : QObject(parent) {}
	bool eventFilter(QObject* o, QEvent* e) override
	{
		switch(e->type())
		{
		case QEvent::Polish:		// Before it gets its size.
		case QEvent::Show:
			if(o->inherits("AuSettingsDialog") && o->isWidgetType())
				{
				QWidget* const window = static_cast<QWidget*>(o);
				AddTab(window, e->type() == QEvent::Show);
				if(e->type() == QEvent::Show)
					QTimer::singleShot(0, window, [window] { Widen(window); });		// Once it has its place.
			}
			break;
		case QEvent::ShortcutOverride:
		case QEvent::KeyPress:
		case QEvent::KeyRelease:
		{
			QKeyEvent* k = static_cast<QKeyEvent*>(e);
			if(k->key() != Qt::Key_F11)
				break;
			const Qt::KeyboardModifiers held = k->modifiers() & (Qt::ControlModifier | Qt::AltModifier | Qt::ShiftModifier | Qt::MetaModifier);
			if(e->type() == QEvent::KeyRelease)
			{
				// Of the key that was ours: the game never saw it go down.
				if(m_Down && !k->isAutoRepeat())
				{
					m_Down = false;
					return true;
				}
				break;
			}
			const QString chosen = Read("options/ingame-settings/hotkey", "Ctrl+F11").toString();
			if(chosen == "off" || QKeySequence(chosen)[0] != int(Qt::Key_F11) + int(held))
				break;
			if(e->type() == QEvent::ShortcutOverride)
			{
				e->accept();
				return true;
			}
			if(!k->isAutoRepeat())
			{
				m_Down = true;
				if(!QApplication::activeModalWidget() && !QApplication::activePopupWidget())
					QTimer::singleShot(0, this, [] { Toggle(); });
			}
			return true;
		}
		default:
			break;
		}
		return false;
	}

private:
	bool m_Down = false;
};

void Begin()
{
	// Programs that the game starts have this library too.
	if(QFileInfo(QCoreApplication::applicationFilePath()).fileName().section(".exe", 0, 0) != "OpenShores")
		return;
	QTimer::singleShot(0, qApp, [] {
		if(!qobject_cast<QApplication*>(qApp))
			return;
		qApp->installEventFilter(new Watcher(qApp));
		Log("on: settings in the game, " + Read("options/ingame-settings/hotkey", "Ctrl+F11").toString()); });
}

} // namespace

Q_COREAPP_STARTUP_FUNCTION(Begin)

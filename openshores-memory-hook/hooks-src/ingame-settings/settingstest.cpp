// The tab and the key, in the client's own program at its login window, without a network or a screen: settingstest.sh FOLDER
#include <QtWidgets>
#include <cstdio>
#include <unistd.h>

Q_GUI_EXPORT void qt_handleKeyEvent(QWindow* window, QEvent::Type t, int k, Qt::KeyboardModifiers mods, const QString& text = QString(), bool autorep = false, ushort count = 1);

static int g_bad = 0;
static void Expect(bool good, const QString& what) { printf("%s %s\n", good ? "ok  " : (g_bad++, "BAD "), qPrintable(what)); fflush(stdout); }

// The client's Settings window; hidden ones are kept until it makes another.
static QDialog* Settings()
{
	QDialog* found = nullptr;
	for(QWidget* w : QApplication::topLevelWidgets())
		if(w->inherits("AuSettingsDialog") && (!found || w->isVisible()))
			found = static_cast<QDialog*>(w);
	return found;
}
static void Wait(int ms) { QElapsedTimer t; for(t.start(); t.elapsed() < ms;) QCoreApplication::processEvents(QEventLoop::AllEvents, 20); }
static void Press(QWidget* to, int key, Qt::KeyboardModifiers held)
{
	QWindow* w = to->window()->windowHandle();
	qt_handleKeyEvent(w, QEvent::KeyPress, key, held);
	qt_handleKeyEvent(w, QEvent::KeyRelease, key, held);
	Wait(150);
}
static QString Chosen(const char* key)
{
	return QSettings(QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + "/openshores-hook-launcher/settings.ini", QSettings::IniFormat).value(key).toString();
}

static void Test()
{
	const QString out = QString::fromLocal8Bit(qgetenv("TEST_OUT"));
	QWidget* frame = nullptr;
	for(QWidget* w : QApplication::topLevelWidgets())
		if(w->inherits("AuDesignerFrame"))
			frame = w;
	Expect(frame && frame->isVisible(), "the client's own window is there");
	if(!frame)
		_exit(1);
	frame->activateWindow();
	Wait(200);

	Press(frame, Qt::Key_F11, Qt::NoModifier);
	Expect(!Settings(), "F11 alone is the game's");
	Press(frame, Qt::Key_F11, Qt::ControlModifier);
	Expect(Settings() && Settings()->isVisible(), "the key opens the client's own Settings window");
	if(!Settings())
		_exit(1);
	QTabBar* tabs = Settings()->findChild<QTabBar*>(QString(), Qt::FindDirectChildrenOnly);
	QScrollArea* page = Settings()->findChild<QScrollArea*>("hooks-page");
	Expect(tabs && page && tabs->tabText(tabs->currentIndex()) == "Hooks" && page->isVisible() && tabs->count() == 9, QString("on the tab Hooks, one of %1").arg(tabs->count()));
	const QSize with = Settings()->size();
	Settings()->grab().save(out + "/tab.png");
	printf("     the window is %d x %d, %d too wide\n", with.width(), with.height(), page->horizontalScrollBar()->maximum());
	const QRect screen = QGuiApplication::primaryScreen()->availableGeometry();
	printf("     the screen is %d x %d, %s\n", screen.width(), screen.height(), qPrintable(QGuiApplication::platformName()));
	Expect(!page->horizontalScrollBar()->maximum(), "nothing is cut off at its side");
	int inside = 0;
	for(int i = 0; i < tabs->count(); i++)
		inside += tabs->rect().contains(tabs->tabRect(i));
	Expect((inside == tabs->count() || screen.width() < 1000) && (with.width() <= screen.width() || screen.width() < 1000), QString("%1 of the tabs are in sight").arg(inside));
	int shown = 0;
	for(int i = 0; i < tabs->count(); i++)
	{
		tabs->setCurrentIndex(i);
		Wait(10);
		QStackedLayout* pages = 0;
		for(QStackedLayout* p : Settings()->findChildren<QStackedLayout*>())
			if(p->count() == tabs->count())
				pages = p;
		shown += pages && pages->currentIndex() == i && (i == tabs->count() - 1) == page->isVisible();
	}
	Expect(shown == tabs->count(), "each tab shows its own page");
	const auto choose = [&](const char* name, const char* value) {
		QComboBox* b = page->findChild<QComboBox*>(name);
		if(b)
			b->setCurrentIndex(b->findData(value));
		return b && b->currentData().toString() == value; };
	Expect(choose("hooks-live-displays-announcer", "overmind") && Chosen("options/live-displays/announcer") == "overmind", "the voice is written at once");
	Expect(choose("hooks-live-displays-announcer", "pack:Mine") && Chosen("options/live-displays/announcer") == "pack:Mine", "and one of the player's own");
	Expect(choose("hooks-live-displays-music", "60") && Chosen("options/live-displays/music") == "60", "the music");
	Expect(!page->findChild<QComboBox*>("hooks-civilian-traffic-people"), "a hook that isn't on in this game has nothing to choose");
	QCheckBox* next = page->findChild<QCheckBox*>("hooks-civilian-traffic");
	Expect(next && !next->isChecked(), "it can be put on for the next time");
	if(next)
		next->click();
	Expect(Chosen("hooks/civilian-traffic") == "true", "and that is written");
	Expect(Chosen("game") == "/kept", "the launcher's other settings stay");

	QComboBox* volume = page->findChild<QComboBox*>("hooks-live-displays-music");
	frame->setFocus();
	const int was = volume->currentIndex();
	QWheelEvent wheel(QPointF(5, 5), volume->mapToGlobal(QPointF(5, 5).toPoint()), QPoint(), QPoint(0, 120), Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
	QApplication::sendEvent(volume, &wheel);
	Expect(volume->currentIndex() == was, "the wheel doesn't change it by accident");

	tabs->setCurrentIndex(0);
	Press(frame, Qt::Key_F11, Qt::ControlModifier);
	Expect(Settings()->isVisible() && tabs->tabText(tabs->currentIndex()) == "Hooks", "on another tab, the key goes to this one");
	Press(Settings(), Qt::Key_F11, Qt::ControlModifier);
	Expect(!Settings()->isVisible(), "and then it closes the window");
	QMetaObject::invokeMethod(frame, "ToggleSettingsUi");
	Wait(100);
	tabs = Settings()->findChild<QTabBar*>(QString(), Qt::FindDirectChildrenOnly);
	Expect(tabs->count() == 9 && tabs->currentIndex() == 0, "opened by the game itself it begins as always, with the tab");
	page = Settings()->findChild<QScrollArea*>("hooks-page");
	Expect(page->findChild<QComboBox*>("hooks-live-displays-announcer")->currentData() == "pack:Mine", "what was chosen is there again");
	choose("hooks-ingame-settings-hotkey", "off");
	QMetaObject::invokeMethod(frame, "ToggleSettingsUi");
	Press(frame, Qt::Key_F11, Qt::ControlModifier);
	Expect(!Settings()->isVisible(), "without a key nothing opens");
	// The launcher is asked to prepare the pictures.
	QMetaObject::invokeMethod(frame, "ToggleSettingsUi");
	Wait(50);
	page = Settings()->findChild<QScrollArea*>("hooks-page");
	for(QPushButton* b : page->findChildren<QPushButton*>())
		if(b->text() == "Look for new files")
			b->click();
	Wait(800);
	QFile called(out + "/called");
	const QString how = called.open(QIODevice::ReadOnly) ? QString::fromLocal8Bit(called.readAll()).trimmed() : "not at all";
	Expect(how == "--prepare-media, preload:", "the launcher is started without the hooks: " + how);
	printf("%d bad\n", g_bad);
	fflush(stdout);
	_exit(g_bad != 0);
}
static void Start()
{
	if(QFileInfo("/proc/self/exe").symLinkTarget().endsWith("/OpenShores"))
		QTimer::singleShot(1500, qApp, [] { Test(); });
}
Q_COREAPP_STARTUP_FUNCTION(Start)

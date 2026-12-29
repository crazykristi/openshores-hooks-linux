// Makes, changes and reads voice packs, and takes pictures of the windows. Run by voicepackstest.sh.
#define LAUNCHER_TEST
#include "main.cpp"
#include "wavfile.h"
#include "stellaris.h"
#include <cstdio>

static int g_bad = 0;
static void Check(bool ok, const QString& what) { g_bad += !ok; printf("%s  %s\n", ok ? "ok  " : "BAD ", qPrintable(what)); }
static QByteArray Bytes(const QString& path) { QFile f(path); f.open(QIODevice::ReadOnly); return f.readAll(); }

int main(int argc, char** argv)
{
	QApplication app(argc, argv);
	const QString in = QString::fromLocal8Bit(argv[1]), root = in + "/packs";		// Sounds made by the script.
	auto first = new Window;
	Window& w = *first;
	auto box = w.findChild<QComboBox*>("option-live-displays-announcer");
	auto button = w.findChild<QPushButton*>("packs-live-displays-announcer");
	delete first;		// It would follow what is done below.
	Check(box && button, "the launcher offers voice packs");
	if(!box || !button)
		return 1;
	QStringList problems;
	QVector<PackLine> lines;
	for(const Hook& h : FindHooks(problems))
		for(const Option& o : h.options)
			if(!o.lines.isEmpty())
				lines = o.lines;
	Check(lines.size() == 31, QString("%1 announcements").arg(lines.size()));
	// Every kind of file.
	for(const char* f : { "a.wav", "a24.wav", "a.mp3", "mp3.wav", "a.flac", "a.ogg" })
	{
		QByteArray sound; QString error; int rate = 0;
		const bool ok = Decode(in + "/" + f, &sound, &rate, &error);
		double sum = 0;
		int crossings = 0, side = 0;		// Not of the noise in an MP3's silent start.
		const qint16* s = reinterpret_cast<const qint16*>(sound.constData());
		for(int i = 1; i < sound.size() / 2; i++)
		{
			sum += double(s[i]) * s[i];
			const int now = s[i] > 500 ? 1 : s[i] < -500 ? -1 : side;
			crossings += side && now != side;
			side = now;
		}
		const double seconds = rate ? sound.size() / 2. / rate : 0, hz = crossings / 2. / qMax(.01, seconds), loud = std::sqrt(sum / qMax(1, sound.size() / 2));
		Check(ok && std::fabs(seconds - 1) < .08 && std::fabs(hz - 500) < 25 && std::fabs(loud - 4600) < 500, QString("%1: %2 s of %3 Hz, loudness %4 %5")
				.arg(f).arg(seconds, 0, 'f', 2).arg(hz, 0, 'f', 0).arg(loud, 0, 'f', 0).arg(error));
	}
	for(const char* f : { "junk.mp3", "junk.wav", "junk.ogg", "junk.flac", "long.wav", "a.opus", "empty.wav", "missing.wav", "cut.mp3", "cut.ogg", "cut.flac" })
	{
		QByteArray sound; QString error; int rate = 0;
		const bool ok = Decode(in + "/" + f, &sound, &rate, &error);
		Check(QString(f).startsWith("cut") || (!ok && !error.isEmpty()), QString("%1: %2").arg(f, ok ? "read as far as it goes" : error));
	}
	// Broken in a thousand ways: none may crash it.
	qsrand(1);
	for(const char* f : { "a.mp3", "a.flac", "a.ogg", "a24.wav" })
	{
		const QByteArray good = Bytes(in + "/" + f);
		for(int i = 0; i < 250; i++)
		{
			QByteArray data = good;
			for(int k = 0; k < 12; k++)
				data[int(quint32(qrand()) % quint32(k < 6 ? qMin(300, data.size()) : data.size()))] = char(qrand());
			QFile out(in + "/broken." + QFileInfo(f).suffix());
			out.open(QIODevice::WriteOnly);
			out.write(data);
			out.close();
			QByteArray sound; QString error; int rate = 0;
			Decode(out.fileName(), &sound, &rate, &error);
		}
	}
	Check(true, "1000 damaged files read without a crash");

	// A new pack, made in its window.
	QString error;
	{
		PackEditor e(nullptr, root, QString(), lines);
		e.findChild<QLineEdit*>("pack-name")->setText("My crew");
		e.Set("incoming-fire", { in + "/a.mp3", in + "/a.ogg" });
		e.Set("weapons", { in + "/a.flac" });
		e.show();
		e.grab().save(in + "/editor.png");
		Check(e.Save(), "a new pack is saved");
	}
	const QString pack = root + "/My crew";
	Check(QDir(pack).entryList(QDir::Files) == QStringList({ "incoming-fire-2.wav", "incoming-fire.wav", "weapons.wav" }), "its files: " + QDir(pack).entryList(QDir::Files).join(", "));
	QByteArray sound; int rate = 0;
	Check(live::ReadWav(Bytes(pack + "/weapons.wav"), &sound, &rate, &error) && rate == 44100, "the hook can read them");
	// Changed: the second becomes the first, something new, one cleared, and a note of the user's stays.
	{ QFile note(pack + "/credits.txt"); note.open(QIODevice::WriteOnly); note.write("me"); }
	const QByteArray second = Bytes(pack + "/incoming-fire-2.wav");
	PackFiles files = FilesOf(pack, lines);
	Check(files.size() == 2 && files["incoming-fire"].size() == 2 && files["incoming-fire"][0].endsWith("fire.wav"), "read again");
	files["incoming-fire"] = QStringList(files["incoming-fire"][1]);
	files.remove("weapons");
	files["turrets"] = QStringList(in + "/a24.wav");
	const bool changed = SavePack(root, "Our crew", pack, files, lines, &error);
	Check(changed, "changed and renamed " + error);
	const QString now = root + "/Our crew";
	Check(!QFileInfo::exists(pack) && QDir(now).entryList(QDir::Files) == QStringList({ "credits.txt", "incoming-fire.wav", "turrets.wav" }), "its files: " + QDir(now).entryList(QDir::Files).join(", "));
	const QByteArray moved = Bytes(now + "/incoming-fire.wav");
	Check(qAbs(moved.size() - second.size()) < 10 && moved.size() > 1000, "the second sound is now the first");
	Check(QDir(qEnvironmentVariable("XDG_DATA_HOME") + "/Trash/files").entryList(QDir::Files).contains("weapons.wav"), "what was cleared is in the trash");
	// The same on a drive without a trash.
	qputenv("XDG_DATA_HOME", "/proc/none");
	files = FilesOf(now, lines);
	files["turrets"] = QStringList(in + "/a.mp3");
	const bool elsewhere = SavePack(root, "Our crew", now, files, lines, &error);
	Check(elsewhere && QFileInfo(now + "/old/turrets.wav").size() > 1000 && QFileInfo(now + "/turrets.wav").size() > 1000, "without a trash the old file goes to \"old\" " + error);
	qputenv("XDG_DATA_HOME", (in + "/home/data").toLocal8Bit());
	files = FilesOf(now, lines);
	files["missile"] = QStringList(in + "/junk.mp3");
	files.remove("turrets");
	const bool saved = SavePack(root, "Our crew", now, files, lines, &error);
	Check(!saved && QFileInfo::exists(now + "/turrets.wav"), "a bad file changes nothing: " + error.section('\n', 1));
	Check(!SavePack(root, "../x", QString(), {}, lines, &error) && !SavePack(root, "Our crew", QString(), {}, lines, &error), "no slash, and no pack over another");
	// A pack that somebody put there by hand.
	const QString theirs = root + "/Theirs";
	QDir().mkpath(theirs);
	QFile::copy(in + "/a.mp3", theirs + "/Hull_25.mp3");
	QFile::copy(in + "/junk.mp3", theirs + "/hull-10.mp3");
	QFile::copy(in + "/a.mp3", theirs + "/music.mp3");
	problems = PreparePack(theirs, lines);
	Check(problems.size() == 1 && problems[0].startsWith("hull-10") && QFileInfo::exists(theirs + "/Hull_25.wav") && !QFileInfo::exists(theirs + "/music.wav"),
			"another's MP3s are made ready: " + problems.join("; "));

	// In the launcher: chosen, written, and kept.
	QSettings settings(QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + "/openshores-hook-launcher/settings.ini", QSettings::IniFormat);
	settings.setValue("options/live-displays/voice-packs", root);
	settings.setValue("options/live-displays/announcer", "pack:Our crew");
	settings.sync();
	{
		Window again;
		auto choice = again.findChild<QComboBox*>("option-live-displays-announcer");
		Check(choice->currentText() == "Our crew" && choice->findData("pack:Theirs") > 0, "the launcher shows the packs");
		choice->setCurrentIndex(choice->findData("overmind"));
		choice->setCurrentIndex(choice->findData("pack:Our crew"));
		again.show();
		again.grab().save(in + "/launcher.png");
		PacksDialog d(&again, root, lines, [](const QString&) {});
		d.show();
		d.grab().save(in + "/packs.png");
		again.close();
	}
	settings.sync();
	Check(settings.value("options/live-displays/announcer") == "pack:Our crew", "and writes the chosen one");
	QDir(root).rename("Our crew", "Gone");
	{
		Window again;
		again.close();
	}
	settings.sync();
	Check(settings.value("options/live-displays/announcer") == "pack:Our crew", "one that isn't there now stays chosen");
	// Everything fits: a small window, large letters, long names; each tab.
	{
		const QFont was = QApplication::font();
		settings.setValue("options/live-displays/announcer", "pack:" + QString("A very long name ").repeated(9));
		settings.setValue("window", QSize(5000, 4000));
		settings.sync();
		const auto cut = [](QWidget* in) {		// What has less room than it needs.
			QStringList bad;
			for(QWidget* c : in->findChildren<QWidget*>())
				if(c->isVisible() && !qobject_cast<QComboBox*>(c->parentWidget()) && (qobject_cast<QLabel*>(c) || qobject_cast<QAbstractButton*>(c) || qobject_cast<QComboBox*>(c) || qobject_cast<QLineEdit*>(c))
						&& (c->width() < c->minimumSizeHint().width() || c->height() < (c->hasHeightForWidth() ? c->heightForWidth(c->width()) : c->minimumSizeHint().height())
							|| !c->parentWidget()->rect().contains(c->geometry())))
					bad << QString("%1 “%2”").arg(c->metaObject()->className(), c->property("text").toString().left(30));
			return bad; };
		for(const int points : { 0, 16 })
		{
			QFont f = was;
			if(points)
				f.setPointSize(points);
			QApplication::setFont(f);
			Window big;
			const QSize room = QGuiApplication::primaryScreen()->availableGeometry().size();
			Check(big.width() <= room.width() && big.height() <= room.height(), QString("letters of %1: the window is %2 x %3 on a screen of %4 x %5").arg(points ? points : was.pointSize())
					.arg(big.width()).arg(big.height()).arg(room.width()).arg(room.height()));
			PacksDialog packs(&big, root, lines, [](const QString&) {});
			PackEditor editor(&big, root, QString(), lines);
			MediaLibrary none(nullptr);
			MediaDialog media(&big, none, [](const QString&) {});
			editor.Suggest(QString("long ").repeated(30), { { "hostile", { "/x/" + QString("long-").repeated(40) + ".wav" } } }, { "hostile" });
			auto tabs = big.findChild<QTabWidget*>("tabs");
			for(const QSize& size : { QSize(points ? 700 : 520, 420), QSize(points ? 780 : 560, 700) })
			{
				big.resize(size);
				big.show();
				for(int i = 0; i < tabs->count(); i++)
				{
					tabs->setCurrentIndex(i);
					QCoreApplication::processEvents();
					const int over = static_cast<QScrollArea*>(tabs->widget(i))->horizontalScrollBar()->maximum();
					const QStringList bad = cut(tabs->widget(i));
					Check(big.size() == size && !over && bad.isEmpty(), QString("%1 at %2 x %3: %4 too wide %5").arg(tabs->tabText(i)).arg(big.width()).arg(big.height()).arg(over).arg(bad.join("; ")));
					big.grab().save(QString("%1/fit-%2-%3-%4.png").arg(in).arg(points).arg(size.height()).arg(i));
				}
			}
			int k = 0;
			for(QDialog* d : std::initializer_list<QDialog*>{ &packs, &editor, &media })
			{
				d->resize(points ? 760 : 560, 420);
				d->show();
				QCoreApplication::processEvents();
				int over = 0;
				for(QScrollArea* a : d->findChildren<QScrollArea*>())
					over = qMax(over, a->horizontalScrollBar()->maximum());
				Check(d->width() <= (points ? 760 : 560) && d->height() <= 480 && !over, QString("%1: %2 x %3, %4 too wide").arg(d->windowTitle()).arg(d->width()).arg(d->height()).arg(over));
				d->grab().save(QString("%1/fit-%2-dialog-%3.png").arg(in).arg(points).arg(k++));
			}
			// Off: said on its pages.
			auto on = big.findChild<QCheckBox*>("hook-live-displays");
			on->setChecked(false);
			for(int i = 0; i < tabs->count(); i++)
				if(tabs->tabText(i) == "Aboard ships")
					tabs->setCurrentIndex(i);
			int told = 0;
			for(QLabel* l : tabs->currentWidget()->findChildren<QLabel*>())
				told += l->isVisible() && l->text().contains("is off");
			on->setChecked(true);
			Check(told == 1, "a hook that is off is told of on its page");
		}
		QApplication::setFont(was);
		settings.remove("window");
	}
	// Voices of Stellaris mods.
	{
		const QVector<StellarisVoice> voices = FindStellarisVoices(in + "/mods");
		Check(voices.size() == 3 && voices[0].name == "Voice: 1/2" && voices[1].name == "one", QString("%1 voices in the mods").arg(voices.size()));
		QSet<QString> loose;
		const auto names = [](const QStringList& files) { QStringList n; for(const QString& f : files) n << QFileInfo(f).fileName(); return n.join(","); };
		const PackFiles one = SuggestFrom(voices.value(1), lines, &loose);
		const PackFiles plain = SuggestFrom(voices.value(2), lines, nullptr);
		Check(plain.size() == 2 && plain.contains("shields-down") && plain.contains("hostile"), "sound files without a list");
		Check(names(one["hostile"]) == "odd1.wav,odd2.wav", "through the mod's list, and nothing outside its folder: " + names(one["hostile"]));
		Check(names(one["weapons"]) == "advisor_notification_hostile_fleet_engaged_01.wav" && one["missile"].size() == 1 && one.size() == 3 && loose.isEmpty(), "by itself, and a file that the list forgot");
		Check(FindStellarisVoices(in + "/mods/one/sound").size() == 1 && FindStellarisVoices(in + "/mods/none").isEmpty(), "the sound folder itself; a mod without a voice");
		Check(SavePack(root, "Mod", QString(), one, lines, &error) && FilesOf(root + "/Mod", lines).size() == 3, "saved as a pack " + error);
		const QString real = qEnvironmentVariable("STELLARIS");
		int failed = 0;
		for(const StellarisVoice& v : real.isEmpty() ? QVector<StellarisVoice>() : FindStellarisVoices(real))
		{
			loose.clear();
			const PackFiles files = SuggestFrom(v, lines, &loose);
			int count = 0;
			printf("        %s: %d events, %d of %d announcements, %d loose\n", qPrintable(v.name), v.events.size(), files.size(), lines.size(), loose.size());
			for(auto f = files.begin(); f != files.end(); ++f)
			{
				count += f->size();
				printf("            %s%s: %s\n", qPrintable(f.key()), loose.contains(f.key()) ? " ~" : "", qPrintable(names(*f)));
			}
			const bool saved = SavePack(root, v.name, QString(), files, lines, &error);
			failed += !saved || QDir(root + "/" + v.name).entryList({ "*.wav" }).size() != count;
			PackEditor e(nullptr, root, QString(), lines);
			e.Suggest(v.name, files, loose);
			e.show();
			e.grab().save(in + "/import.png");
		}
		Check(!failed, "the real ones are saved");
	}
	// Music.
	{
		QString moved;
		MusicFolders m(in + "/music", { { "combat", "In a fight" }, { "city", "In a city" }, { "", "Anywhere" } }, [&](const QString& f) { moved = f; });
		const auto told = [&] { QStringList t; for(QLabel* l : m.findChildren<QLabel*>()) if(l->text().contains("track") || l->text().contains("none")) t << l->text(); return t.join("; "); };
		Check(told() == "none; 1 track, 1 unusable; none", "music by situation: " + told());
		const QStringList bad = m.Add("combat", { in + "/a.flac", in + "/a.ogg", in + "/a.opus", in + "/junk.mp3", in + "/a.flac" });
		Check(bad.size() == 3 && told() == "2 tracks; 1 track, 1 unusable; none" && MusicIn(in + "/music/combat").size() == 2 && QDir(in + "/music/combat").entryList(QDir::Files).size() == 2, "added, but not: " + bad.join("; "));
		QFile::copy(in + "/a.wav", in + "/music/a.wav");
		QElapsedTimer t;
		for(t.start(); t.elapsed() < 3000 && !told().endsWith("1 track");)
			QCoreApplication::processEvents(QEventLoop::AllEvents, 50);
		Check(told().endsWith("1 track"), "a file that is put there is noticed");
		Window again;
		Check(again.findChild<QPushButton*>("music-add-planet") && again.findChild<QComboBox*>("option-live-displays-music")->currentData() == "40", "the launcher has a page for it");
	}
	// Changed in the game while the launcher is open: it follows, and keeps it when it closes.
	{
		const auto wait = [] { QElapsedTimer t; for(t.start(); t.elapsed() < 2300;) QCoreApplication::processEvents(QEventLoop::AllEvents, 50); };
		Window again;
		again.show();
		again.findChild<QCheckBox*>("hook-civilian-traffic")->setChecked(false);
		settings.sync();
		Check(settings.value("hooks/civilian-traffic") == "false", "a hook that is put off is written at once");
		QThread::msleep(20);
		settings.setValue("options/live-displays/announcer", "ship");
		settings.setValue("options/civilian-traffic/people", "10");
		settings.setValue("options/live-displays/music-folder", in + "/music");
		settings.setValue("options/live-displays/media-folder", in + "/nothing");
		settings.setValue("hooks/civilian-traffic", true);
		settings.sync();
		wait();
		const auto shows = [&](const char* o) { return again.findChild<QComboBox*>(o)->currentData().toString(); };
		Check(shows("option-live-displays-announcer") == "ship" && shows("option-civilian-traffic-people") == "10" && again.findChild<QCheckBox*>("hook-civilian-traffic")->isChecked(), "the launcher shows what was chosen in the game");
		const QString file = settings.fileName();
		const QDateTime still = QFileInfo(file).lastModified();
		wait();
		Check(QFileInfo(file).lastModified() == still, "and leaves the file alone");
		settings.setValue("options/live-displays/announcer", "comic");
		settings.sync();
		again.close();			// At once, before it looked.
		settings.sync();
		Check(settings.value("options/live-displays/announcer") == "comic" && settings.value("options/live-displays/music-folder") == in + "/music", "nor writes back over it when it closes");
		QStringList none;
		QVector<Hook> hooks = FindHooks(none);
		hooks[0].launched = true;
		Check(TellGame(hooks) && QJsonDocument::fromJson(Bytes(CacheDir() + "/ingame.json")).object()["hooks"].toArray().size() == hooks.size(), "the game is told what there is to choose");
	}
	// Prepared for the game, without a window.
	{
		settings.setValue("options/live-displays/media-folder", in + "/media");
		settings.sync();
		QFile::remove(MediaCache() + "/list");
		{
			Window open;
			QElapsedTimer t;
			t.start();
			Check(PrepareMedia() == 0 && t.elapsed() < 1000, "an open launcher does it by itself");
		}
		QFile::remove(MediaCache() + "/list");
		Check(PrepareMedia() == 0 && Bytes(MediaCache() + "/list").count('\n') == 5, QString("pictures prepared for the game: %1").arg(Bytes(MediaCache() + "/list").count('\n')));
	}
	// Pictures and videos.
	{
		const auto wait = [](MediaLibrary& l) {
			QElapsedTimer t;
			for(t.start(); l.Busy() && t.elapsed() < 40000;)
				QCoreApplication::processEvents(QEventLoop::WaitForMoreEvents, 50);
			return !l.Busy(); };
		const auto listed = [] { return QString::fromLatin1(Bytes(MediaCache() + "/list")).split('\n', Qt::SkipEmptyParts); };
		MediaLibrary library(nullptr);
		library.SetFolder(in + "/media");
		Check(wait(library), "the pictures and videos are prepared");
		for(const MediaFile& f : library.Files())
			printf("        %s: %s\n", qPrintable(QFileInfo(f.path).fileName()), qPrintable(f.state));
		QMap<QString, QString> states;
		for(const MediaFile& f : library.Files())
			states[QFileInfo(f.path).completeBaseName()] = f.ok ? "ready" : f.state;
		Check(states.size() >= 8 && states["wide film"] == "ready" && states["tall"] == "ready" && states["small"] == "ready" && states["large"] == "ready" && states["clear"] == "ready",
				"films, a GIF and pictures are ready");
		Check(states["twice"].startsWith("the same as") && states["junk"] != "ready" && states["away"] != "ready" && !states.contains("notes"), "not twice the same, nothing damaged, nothing from the network");
		Check(listed().size() == 5 && QDir(MediaCache()).entryList({ "*.osm" }).size() == 5, QString("%1 in the list").arg(listed().size()));
		MediaDialog d(nullptr, library, [](const QString&) {});
		d.show();
		d.grab().save(in + "/media.png");
		// Again: nothing is made anew. Then one goes, and it is noticed.
		const QDateTime made = QFileInfo(MediaCache() + "/" + listed().first()).lastModified();
		library.Look();
		Check(wait(library) && QFileInfo(MediaCache() + "/" + listed().first()).lastModified() == made, "ready ones are kept");
		QFile::rename(in + "/media/small.gif", in + "/small.gif");
		QElapsedTimer t;
		for(t.start(); t.elapsed() < 6000 && (library.Busy() || listed().size() != 4);)
			QCoreApplication::processEvents(QEventLoop::AllEvents, 50);
		Check(listed().size() == 4 && QDir(MediaCache()).entryList({ "*.osm" }).size() == 4, "one that is taken away goes from the list");
		QFile::rename(in + "/small.gif", in + "/media/small.gif");
		library.Look();
		library.Look();			// In the middle of it.
		Check(wait(library) && listed().size() == 5, "and comes back");
	}
	printf("%d bad\n", g_bad);
	return g_bad != 0;
}

#include "privacy.h"
#include <QDateTime>
#include <QFileInfo>
#include <QPainter>
#include <QRegularExpression>
#include <QSettings>
#include <QStandardPaths>
#include <atomic>
#include <dlfcn.h>
#include <time.h>

namespace live
{

bool Hiding()
{
	static std::atomic<bool> hiding(false);
	static std::atomic<long> looked(-100);
	timespec t;
	clock_gettime(CLOCK_MONOTONIC, &t);
	long before = looked.load();
	if(t.tv_sec - before >= 2 && looked.compare_exchange_strong(before, t.tv_sec))
	{
		const QString path = QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + "/openshores-hook-launcher/settings.ini";
		static std::atomic<qint64> changed(-1);
		const qint64 at = QFileInfo(path).lastModified().toMSecsSinceEpoch();
		if(changed.exchange(at) != at)
			hiding = QSettings(path, QSettings::IniFormat).value("options/live-displays/system-names", "shown").toString() == "hide-unnamed";
	}
	return hiding;
}

QString Hidden(const QString& text)
{
	QString s = text;
	if(s.contains('\''))
	{
		static const QRegularExpression name("(?<![A-Za-z0-9])[A-Z0-9]{1,8}'[A-Z0-9]{1,8}'[A-Z0-9]{1,8}'[a-h](?![A-Za-z0-9])");
		if(name.match(s.trimmed()).capturedLength() == s.trimmed().size())
			return QString();
		s.replace(name, "UNNAMED");
	}
	if(s.contains('('))
	{
		static const QRegularExpression sector("\\(-?[0-9.]+(e[-+]?[0-9]+)?, -?[0-9.]+(e[-+]?[0-9]+)?, -?[0-9.]+(e[-+]?[0-9]+)?\\)");
		s.replace(sector, "(-, -, -)");
	}
	return s;
}

} // namespace

// The two functions with which the client paints text, its navigator's screen too. This library is loaded before Qt.
#define EXPORT extern "C" __attribute__((visibility("default")))

#ifndef _WIN32
EXPORT void live_draw_text_in(QPainter* p, const QRect& r, int flags, const QString& text, QRect* bounds) __asm__("_ZN8QPainter8drawTextERK5QRectiRK7QStringPS0_");
#endif
EXPORT void live_draw_text_in(QPainter* p, const QRect& r, int flags, const QString& text, QRect* bounds)
{
	typedef void (*Draw)(QPainter*, const QRect&, int, const QString&, QRect*);
	static const Draw draw = reinterpret_cast<Draw>(dlsym(RTLD_NEXT, "_ZN8QPainter8drawTextERK5QRectiRK7QStringPS0_"));
	if(draw)
		draw(p, r, flags, live::Hiding() ? live::Hidden(text) : text, bounds);
}

#ifndef _WIN32
EXPORT void live_draw_text_at(QPainter* p, const QPointF& at, const QString& text) __asm__("_ZN8QPainter8drawTextERK7QPointFRK7QString");
#endif
EXPORT void live_draw_text_at(QPainter* p, const QPointF& at, const QString& text)
{
	typedef void (*Draw)(QPainter*, const QPointF&, const QString&);
	static const Draw draw = reinterpret_cast<Draw>(dlsym(RTLD_NEXT, "_ZN8QPainter8drawTextERK7QPointFRK7QString"));
	if(draw)
		draw(p, at, live::Hiding() ? live::Hidden(text) : text);
}

#ifdef _WIN32
// There, a name belongs to one library: the client's own calls are sent here instead. Not those of Qt itself, nor of this library.
static const bool s_ours = ReplaceImport("_ZN8QPainter8drawTextERK5QRectiRK7QStringPS0_", reinterpret_cast<void*>(&live_draw_text_in)) &
		ReplaceImport("_ZN8QPainter8drawTextERK7QPointFRK7QString", reinterpret_cast<void*>(&live_draw_text_at));
EXPORT int live_test_imports() { return s_ours; }
#endif

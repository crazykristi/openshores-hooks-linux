// The shuffle over some hours, and reading a file as the launcher makes it:  mediatest [file.osm ...]
#include "media.h"
#include <QCoreApplication>
#include <QElapsedTimer>
#include <QSet>
#include <cmath>
#include <cstdio>
#include <unistd.h>

using namespace live;
static int g_bad = 0;
static void Check(bool ok, const QString& what) { g_bad += !ok; printf("%s  %s\n", ok ? "ok  " : "BAD ", qPrintable(what)); }

static QVector<MediumPtr> Some(int count)
{
	QVector<MediumPtr> media;
	for(int i = 0; i < count; i++)
	{
		auto m = std::make_shared<Medium>();
		m->name = QString("m%1").arg(i);
		m->count = i % 3 ? 100 : 1;
		m->length = i % 3 == 0 ? 0 : i % 3 == 1 ? 1700 : 9000 + 3700 * i;		// Pictures, GIFs and films.
		media << m;
	}
	return media;
}

static void Run(const char* what, const QVector<Place>& places, int count, bool darkAllowed)
{
	const QVector<MediumPtr> media = Some(count);
	Shuffle shuffle;
	int same = 0, dark = 0, again = 0, frames = 0, sights = 0;
	QVector<QStringList> orders(places.size());
	QVector<double> since(places.size(), -1);
	QVector<QHash<QString, int>> shown(places.size());
	for(double now = 100; now < 100 + 3 * 3600; now += .25, frames++)
	{
		QStringList names;
		for(int i = 0; i < places.size(); i++)
		{
			const Shuffle::Showing& s = shuffle.At(quint64(i + 1), places[i], media, now, 10);
			names << (s.medium ? s.medium->name : QString());
			dark += !s.medium;
			sights++;
			if(s.medium && s.since != since[i])
			{
				again += !orders[i].isEmpty() && orders[i].last() == s.medium->name;
				orders[i] << s.medium->name;
				shown[i][s.medium->name]++;
				since[i] = s.since;
			}
		}
		for(int i = 0; i < places.size(); i++)
			for(int k = 0; k < i; k++)
			{
				const Place &a = places[i], &b = places[k];
				const double d = std::sqrt((a.x - b.x) * (a.x - b.x) + (a.y - b.y) * (a.y - b.y) + (a.z - b.z) * (a.z - b.z));
				same += a.world == b.world && d < 100 / .3048 && !names[i].isEmpty() && names[i] == names[k];
			}
	}
	bool different = true, all = true;
	int least = 1 << 30, most = 0;
	for(int i = 0; i < places.size(); i++)
	{
		for(int k = 0; k < i; k++)
			different = different && (count < 4 || orders[i].mid(0, 12) != orders[k].mid(0, 12));
		all = all && (shown[i].size() == count);
		for(const int n : shown[i])
		{
			least = qMin(least, n);
			most = qMax(most, n);
		}
	}
	Check(!same && different && all && (darkAllowed || !dark) && (count < 3 || again < (darkAllowed ? 50 : 1)), QString("%1: %2 screens, %3 things, three hours: %4 times the same nearby, dark %5 %, each shown %6 to %7 times, %8 twice in a row")
			.arg(what).arg(places.size()).arg(count).arg(same).arg(100. * dark / sights, 0, 'f', 1).arg(least).arg(most).arg(again));
}

// Wide, tall and square ones on screens of several shapes.
static void Shapes()
{
	const struct { const char* what; int each[3]; double shape; int screens; double least; bool all; } cases[] = {	// Wide, tall, square.
		{ "many of each, wide screens", { 30, 30, 30 }, 16 / 9., 9, .85, false }, { "many of each, tall screens", { 30, 30, 30 }, 9 / 16., 9, .85, false },
		{ "many of each, square screens", { 30, 30, 30 }, 1, 9, .99, false }, { "only tall ones on wide screens", { 0, 12, 0 }, 16 / 9., 3, 0, true },
		{ "five wide ones for nine wide screens", { 5, 20, 20 }, 16 / 9., 9, .5, false }, { "one wide one and many others", { 1, 0, 9 }, 16 / 9., 1, .5, true } };
	for(const auto& c : cases)
	{
		QVector<MediumPtr> media;
		for(int k = 0; k < 3; k++)
			for(int i = 0; i < c.each[k]; i++)
			{
				auto m = std::make_shared<Medium>();
				m->name = QString("%1%2").arg("wts"[k]).arg(i);
				m->width = k == 1 ? 128 : 256;
				m->height = k == 0 ? 128 : 256;
				m->count = 1;
				media << m;
			}
		Shuffle shuffle;
		QSet<QString> seen;
		double least = 1, sum = 0;
		int shown = 0, dark = 0, same = 0;
		for(double now = 100; now < 100 + 3600; now += 1)
		{
			QSet<QString> names;
			for(int i = 0; i < c.screens; i++)
			{
				const Shuffle::Showing& s = shuffle.At(quint64(i + 1), Place{ 1, i * 20., 0, 0, 10, c.shape }, media, now, 10);
				if(!s.medium)
				{
					dark++;
					continue;
				}
				same += names.contains(s.medium->name);
				names << s.medium->name;
				seen << s.medium->name;
				least = qMin(least, Filled(*s.medium, c.shape));
				sum += Filled(*s.medium, c.shape);
				shown++;
			}
		}
		Check(!dark && !same && least >= c.least && (!c.all || seen.size() == media.size()), QString("%1: %2 % of the screen filled, at least %3 %; %4 of %5 shown, %6 dark, %7 the same")
				.arg(c.what).arg(100 * sum / qMax(1, shown), 0, 'f', 0).arg(100 * least, 0, 'f', 0).arg(seen.size()).arg(media.size()).arg(dark).arg(same));
	}
}

int main(int argc, char** argv)
{
	QCoreApplication app(argc, argv);
	QVector<Place> street, square, far;
	for(int i = 0; i < 20; i++)
		street << Place{ 1, i * 100., 0, 20, 10, 0 };		// Each has three or so at both sides.
	for(int i = 0; i < 4; i++)
		square << Place{ 1, i % 2 * 50., i / 2 * 50., 20, 10, 0 };
	for(int i = 0; i < 4; i++)
		far << Place{ quint32(1 + i % 2), i * 1000., 0, 0, 10, 0 };
	Run("a street", street, 12, false);
	Run("a square", square, 5, false);
	Run("a square with too little to show", square, 3, true);
	Run("far apart", far, 2, false);
	Run("only one thing", far, 1, false);
	Shapes();
	for(int i = 1; i < argc; i++)
	{
		const MediumPtr m = Medium::Open(argv[i]);
		if(!m)
		{
			Check(false, QString("%1 can't be opened").arg(argv[i]));
			continue;
		}
		bool order = m->PictureAt(0) == 0;
		int damaged = 0;
		QElapsedTimer t;
		t.start();
		const int step = qMax(1, m->count / 50);
		int read = 0;
		for(int k = 0; k < m->count; k += step, read++)
			damaged += m->Picture(k).isNull();
		const double each = t.nsecsElapsed() / 1e6 / qMax(1, read);
		for(double s = 0; m->length && s < m->length / 1000.; s += .01)
			order = order && m->PictureAt(s) >= m->PictureAt(qMax(0., s - .01));
		order = order && m->PictureAt(m->length / 1000. + .0005) == 0;
		// Read by the threads.
		int got = 0;
		for(int k = 0; k < qMin(20, m->count); k++)
		{
			Decode(7, m, k);
			Decoded d;
			for(int w = 0; w < 2000 && !Take(7, &d); w++)
				usleep(500);
			got += d.index == k && !d.picture.isNull();
		}
		Check(!damaged && order && got == qMin(20, m->count), QString("%1: %2 x %3, %4 pictures in %5 s, %6 ms each").arg(m->name).arg(m->width).arg(m->height).arg(m->count)
				.arg(m->length / 1000.).arg(each, 0, 'f', 1));
	}
	printf("%d bad\n", g_bad);
	fflush(stdout);
	_exit(g_bad != 0);
}

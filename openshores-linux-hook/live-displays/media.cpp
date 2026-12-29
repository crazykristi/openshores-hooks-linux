#include "media.h"

#include <QDateTime>
#include <QFileInfo>
#include <QRandomGenerator>
#include <QStandardPaths>
#include <algorithm>
#include <cmath>
#include <condition_variable>
#include <cstring>
#include <deque>
#include <mutex>
#include <thread>

namespace live {

MediumPtr Medium::Open(const QString& path)
{
	auto m = std::make_shared<Medium>();
	m->file = std::make_shared<QFile>(path);
	if(!m->file->open(QIODevice::ReadOnly) || m->file->size() < 36)
		return MediumPtr();
	m->size = m->file->size();
	m->data = m->file->map(0, m->size);
	if(!m->data || memcmp(m->data, "OSMEDIA1", 8))
		return MediumPtr();
	quint32 head[4];
	memcpy(head, m->data + 8, sizeof head);
	if(!head[0] || !head[1] || head[0] > 4096 || head[1] > 4096 || !head[2] || head[2] > 100000 || head[3] > 3600000 || 24 + 12 * qint64(head[2]) > m->size ||
			(head[2] > 1 && !head[3]))
		return MediumPtr();
	m->name = QFileInfo(path).fileName();
	m->width = int(head[0]);
	m->height = int(head[1]);
	m->count = int(head[2]);
	m->length = int(head[3]);
	return m;
}

int Medium::PictureAt(double seconds) const
{
	if(count < 2)
		return 0;
	const quint32 at = quint32(std::fmod(qMax(0., seconds) * 1000, double(length)));
	int low = 0, high = count - 1;
	while(low < high)
	{
		const int middle = (low + high + 1) / 2;
		quint32 time;
		memcpy(&time, data + 24 + 12 * middle + 8, 4);
		if(time <= at)
			low = middle;
		else
			high = middle - 1;
	}
	return low;
}

QImage Medium::Picture(int index) const
{
	quint32 where[2];
	if(index < 0 || index >= count)
		return QImage();
	memcpy(where, data + 24 + 12 * index, sizeof where);
	if(qint64(where[0]) + where[1] > size)
		return QImage();
	const QImage image = QImage::fromData(data + where[0], int(where[1]), "JPG");
	if(image.width() != width || image.height() != height)
		return QImage();
	return image.convertToFormat(QImage::Format_RGBA8888);		// Its first line first: Upload turns it over.
}

QString MediaFolder() { return QStandardPaths::writableLocation(QStandardPaths::GenericCacheLocation) + "/openshores-hook-launcher/media"; }

const QVector<MediumPtr>& Media(double now)
{
	static QVector<MediumPtr> media;
	static double looked = -100;
	static QDateTime changed;
	if(now - looked < 3)
		return media;
	looked = now;
	const QDateTime at = QFileInfo(MediaFolder() + "/list").lastModified();
	if(at == changed)
		return media;
	changed = at;
	QVector<MediumPtr> found;
	QFile list(MediaFolder() + "/list");
	if(list.open(QIODevice::ReadOnly))
		for(const QString& name : QString::fromLatin1(list.read(1 << 20)).split('\n'))
		{
			if(name.isEmpty() || name.contains('/') || found.size() >= 1000)
				continue;
			MediumPtr m;
			for(const MediumPtr& old : media)		// What plays goes on.
				if(old->name == name)
					m = old;
			if(!m)
				m = Medium::Open(MediaFolder() + "/" + name);
			if(m)
				found << m;
		}
	media = found;
	return media;
}

double Filled(const Medium& m, double shape)
{
	if(shape <= 0 || m.width <= 0 || m.height <= 0)
		return 1;
	const double r = double(m.width) / m.height / shape;
	return qMin(r, 1 / r);
}

// Those that fill most of the screen. If they are only a few, the next best too: else it would be the same all day.
static QStringList Fitting(const QVector<MediumPtr>& media, double shape)
{
	const double kEnough = .65;
	const int kFew = 4;
	QVector<double> fills;
	for(const MediumPtr& m : media)
		fills << Filled(*m, shape);
	std::sort(fills.begin(), fills.end(), [](double a, double b) { return a > b; });
	const double least = fills.isEmpty() ? 0 : qMin(kEnough, fills[qMin(kFew, fills.size()) - 1] - .01);
	QStringList names;
	for(const MediumPtr& m : media)
		if(Filled(*m, shape) >= least)
			names << m->name;
	return names;
}

const Shuffle::Showing& Shuffle::At(quint64 screen, const Place& place, const QVector<MediumPtr>& media, double now, double pictureSeconds)
{
	const auto known = [&](const QString& name) {
		return std::any_of(media.begin(), media.end(), [&](const MediumPtr& m) { return m->name == name; }); };
	Screen& s = m_Screens[screen];
	s.place = place;
	s.asked = now;
	if(now < s.showing.until && (!s.showing.medium || known(s.showing.medium->name)))
		return s.showing;
	QStringList near;
	bool waiting = false;		// One nearby has nothing to show.
	for(auto o = m_Screens.constBegin(); o != m_Screens.constEnd(); ++o)
	{
		// Also one that isn't in sight now: it goes on until its end.
		const bool empty = !o->showing.medium && now - o->asked < 2;
		if(o.key() == screen || o->place.world != place.world || (!empty && (!o->showing.medium || now >= o->showing.until)))
			continue;
		const double x = o->place.x - place.x, y = o->place.y - place.y, z = o->place.z - place.z;
		if(std::sqrt(x * x + y * y + z * z) - o->place.radius - place.radius < kApartFeet)
		{
			if(empty)
				waiting = true;
			else
				near << o->showing.medium->name;
		}
	}
	const QStringList fitting = Fitting(media, place.shape);
	const auto next = [&]() -> QString {
		for(int pass = 0; pass < (waiting ? 1 : 2); pass++)		// Not twice the same after another, if there is something else; and the other's turn first.
			for(int i = 0; i < s.deck.size(); i++)
				if(known(s.deck[i]) && !near.contains(s.deck[i]) && (pass || s.deck[i] != s.last))
					return s.deck.takeAt(i);
		return QString(); };
	const auto shuffled = [&] {
		QStringList deck;
		for(const QString& name : fitting)
			if(!s.deck.contains(name))
				deck << name;
		for(int i = deck.size() - 1; i > 0; i--)
			deck.swapItemsAt(i, QRandomGenerator::global()->bounded(i + 1));
		return deck; };
	for(int i = s.deck.size() - 1; i >= 0; i--)
		if(!fitting.contains(s.deck[i]))
			s.deck.removeAt(i);
	QString name = s.deck.isEmpty() || (s.deck.size() == 1 && s.deck[0] == s.last) ? QString() : next();
	if(name.isEmpty())
	{
		s.deck << shuffled();
		name = next();
	}
	if(name.isEmpty())		// All that fit are seen nearby: the best of the others, by chance among equals.
	{
		double best = 0;
		int equals = 0;
		for(const MediumPtr& m : media)
		{
			const double fill = Filled(*m, place.shape);
			if(fitting.contains(m->name) || near.contains(m->name) || (waiting && m->name == s.last) || fill < best - .01)
				continue;
			equals = fill > best + .01 ? 1 : equals + 1;
			best = qMax(best, fill);
			if(QRandomGenerator::global()->bounded(equals) == 0)
				name = m->name;
		}
	}
	s.showing = Showing();
	s.showing.since = now;
	s.showing.until = now + .5;		// Nothing is free: again soon.
	for(const MediumPtr& m : media)
		if(m->name == name)
		{
			s.showing.medium = m;
			// A film to its end; a short one, such as a GIF, as many times as fit in the time of a picture.
			const double length = m->length / 1000.;
			s.showing.until = now + (length <= 0 ? pictureSeconds : length * qMax(1., std::ceil(pictureSeconds / length - .01)));
			s.last = name;
		}
	return s.showing;
}

namespace {

struct Reader
{
	std::mutex lock;
	std::condition_variable wake;
	std::deque<std::pair<quint64, Decoded>> wanted;
	QHash<quint64, Decoded> done;
	QHash<quint64, int> busy;

	void Run()
	{
		for(;;)
		{
			std::unique_lock<std::mutex> hold(lock);
			wake.wait(hold, [this] { return !wanted.empty(); });
			std::pair<quint64, Decoded> w = wanted.front();
			wanted.pop_front();
			hold.unlock();
			w.second.picture = w.second.medium->Picture(w.second.index);
			hold.lock();
			done[w.first] = w.second;
		}
	}
};

Reader& TheReader()
{
	static Reader* const reader = [] {		// Never taken down: the game may end at any time.
		Reader* r = new Reader;
		for(int i = 0; i < 2; i++)
			std::thread([r] { r->Run(); }).detach();
		return r; }();
	return *reader;
}

} // namespace

bool Decode(quint64 screen, const MediumPtr& medium, int index)
{
	Reader& r = TheReader();
	std::lock_guard<std::mutex> hold(r.lock);
	if(r.busy.contains(screen))
		return false;
	r.busy.insert(screen, index);
	Decoded d;
	d.medium = medium;
	d.index = index;
	r.wanted.push_back(std::make_pair(screen, d));
	r.wake.notify_one();
	return true;
}

bool Take(quint64 screen, Decoded* done)
{
	Reader& r = TheReader();
	std::lock_guard<std::mutex> hold(r.lock);
	const auto d = r.done.find(screen);
	if(d == r.done.end())
		return false;
	*done = *d;
	r.done.erase(d);
	r.busy.remove(screen);
	return true;
}

} // namespace live

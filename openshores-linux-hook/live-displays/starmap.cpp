#include "starmap.h"
#include <QFont>
#include <QFontMetrics>
#include <QPainter>
#include <QPainterPath>
#include <QRadialGradient>
#include <algorithm>
#include <cmath>
#include <random>
#include <vector>

namespace live {
namespace {

const int kAtlas = 1024, kTextPixels = 26, kPad = 9;		// kPad: round a name, for its dark edge.
const QColor kRed(255, 84, 72), kAmber(255, 190, 90);
const QString kUnderFire("INCOMING FIRE"), kWeapons("WEAPONS ACTIVE"), kTurrets("PDC'S ACTIVE");
const QRectF kGlow(0, 0, 64. / kAtlas, 64. / kAtlas), kLine(72. / kAtlas, 0, 16. / kAtlas, 32. / kAtlas);

struct Builder
{
	QVector<Vertex> out;
	const Atlas& atlas;
	QVector3D eye, right, up;
	QVector<QRectF> written;		// As the reader sees them, at a distance of 1.

	explicit Builder(const Atlas& a) : atlas(a) {}

	void Quad(const QVector3D& a, const QVector3D& b, const QVector3D& c, const QVector3D& d, const QRectF& uv, const QColor& color,
			float from, float to)		// a, b at the start (alpha 'from'), c, d at the end.
	{
		const auto v = [&](const QVector3D& p, double u, double w, float alpha) {
			out << Vertex{ p.x(), p.y(), p.z(), float(u), float(w), float(color.redF()), float(color.greenF()), float(color.blueF()), alpha }; };
		const double l = uv.left(), r = uv.right(), t = uv.top(), m = uv.bottom();
		v(a, l, m, from); v(b, l, t, from); v(c, r, t, to);
		v(c, r, t, to); v(d, r, m, to); v(a, l, m, from);
	}

	// A line turned to the reader, soft at its sides.
	void Line(const QVector3D& a, const QVector3D& b, float width, const QColor& color, float from, float to)
	{
		const QVector3D side = QVector3D::crossProduct(b - a, eye - (a + b) / 2).normalized() * width;		// Half of it is for the dark edge.
		if(!side.isNull())
			Quad(a - side, a + side, b + side, b - side, kLine, color, from, to);
	}

	void Line(const QVector3D& a, const QVector3D& b, float width, const QColor& color, float alpha) { Line(a, b, width, color, alpha, alpha); }

	// Fades away for a reader who walks through it, in a hologram of a room's size.
	float Near(const QVector3D& at, float size) const { return qBound(0.f, (at - eye).length() / size - .5f, 1.f); }

	void Glow(const QVector3D& at, float size, const QColor& color, float alpha)
	{
		alpha *= Near(at, size);
		if(alpha <= 0)
			return;
		const QVector3D x = right * size / 2, y = up * size / 2;
		Quad(at - x - y, at - x + y, at + x + y, at + x - y, kGlow, color, alpha, alpha);
	}

	// A circle in the plane of x and y; of every 'period' pieces the first 'lit' are drawn.
	void Ring(const QVector3D& at, const QVector3D& x, const QVector3D& y, float radius, int pieces, int lit, int period, float width,
			const QColor& color, float alpha, double turn = 0)
	{
		const auto on = [&](int i) {
			const double a = turn + i * 2 * M_PI / pieces;
			return at + (x * float(std::cos(a)) + y * float(std::sin(a))) * radius; };
		for(int i = 0; i < pieces; i++)
			if(i % period < lit)
				Line(on(i), on(i + 1), width, color, alpha);
	}

	// An arc that rises over its ends; dashes run along it when 'flow' is not negative.
	void Arc(const QVector3D& a, const QVector3D& b, float rise, float width, const QColor& color, float alpha, double flow = -1)
	{
		const int pieces = flow < 0 ? 12 : 28;
		const auto on = [&](double t) { return a + (b - a) * float(t) + QVector3D(0, 0, float(4 * t * (1 - t)) * rise); };
		for(int i = 0; i < pieces; i++)
		{
			const double t = double(i) / pieces;
			const float bright = flow < 0 ? 1.f : (std::fmod(t * 7 - flow + 1000, 1.) < .6 ? 1.f : .22f);
			Line(on(t), on(double(i + 1) / pieces), width, color, alpha * bright);
		}
	}

	void Text(const QVector3D& at, const QString& text, float height, const QColor& color, float alpha, bool centred = false)
	{
		const auto uv = atlas.texts.constFind(text);
		if(uv == atlas.texts.constEnd())
			return;
		const QVector3D x = right * float(height * atlas.aspects.value(text)), y = up * height, o = centred ? at - x / 2 : at;
		// Not over another name: the first ones written are the most important.
		const float away = QVector3D::dotProduct(o - eye, QVector3D::crossProduct(up, right));
		if(away < .05f)
			return;
		alpha *= Near(at, height);
		if(alpha <= 0)
			return;
		const float pad = height * .16f;		// The dark edges may touch.
		const QRectF place((QVector3D::dotProduct(o - eye, right) + pad) / away, (QVector3D::dotProduct(o - eye, up) + pad) / away,
				(x.length() - 2 * pad) / away, (height - 2 * pad) / away);
		for(const QRectF& w : written)
			if(w.intersects(place))
				return;
		written << place;
		Quad(o, o + y, o + x + y, o + x, *uv, color, alpha, alpha);
	}
};

QString Reach(const Map& map)
{
	if(!map.caption.isEmpty())
		return map.caption;
	return map.known ? QString("RADIUS %1 PC").arg(map.parsecs, 0, 'f', 1) : QString("NO STAR CHART");
}

} // namespace

QStringList Names(const Map& map)
{
	QStringList names(Reach(map));
	if(map.sensors || map.damaged)
	{
		names << kUnderFire << kWeapons << kTurrets;		// Always: a new atlas in the middle of a fight costs time.
		for(const Status& s : map.status)
			names << s.text;
		for(const QString& room : map.own.airless.mid(0, 12))
			names << room.toUpper();
		for(const Hurt& h : map.own.hurt.mid(0, 16))
			if(h.placed && !names.contains(h.name))
				names << h.name;
	}
	if(map.hasSelected && !map.selectedName.isEmpty())
		names << map.selectedName;
	if(map.sensors)
	{
		for(const Contact& s : map.contacts)
			if(!s.name.isEmpty() && names.size() < 29 + map.status.size() && !names.contains(s.name))
				names << s.name;
		return names;
	}
	if(map.names <= 0)
		return names;
	QList<Star> stars(map.stars);
	std::sort(stars.begin(), stars.end(), [](const Star& a, const Star& b) {
		if(a.city != b.city)
			return a.city;
		if(a.explored != b.explored)
			return a.explored;
		const float l = a.at.lengthSquared(), m = b.at.lengthSquared();
		return l != m ? l < m : a.id < b.id; });
	const int most = map.names > 1 ? 34 : 18;
	for(const Star& s : stars)
	{
		if(names.size() >= most)
			break;
		if(!s.name.isEmpty() && !names.contains(s.name))
			names << s.name;
	}
	return names;
}

Map Closer(const Map& map, float factor, const QVector3D& around)
{
	Map m(map);
	const auto moved = [&](const QVector3D& p) { return (p - around) * factor; };
	const auto kept = [&](const QVector3D& p) { const QVector3D q = moved(p); return q.length() > 1 ? q.normalized() : q; };
	m.stars.clear();
	m.lanes.clear();
	m.dust.clear();
	for(Star s : map.stars)
	{
		s.at = moved(s.at);
		if(s.at.length() <= 1)
			m.stars << s;
	}
	for(const Lane& l : map.lanes)
		if(moved(l.from).length() <= 1)
			m.lanes << Lane{ moved(l.from), kept(l.to), l.explored };
	for(Dust d : map.dust)
	{
		d.at = moved(d.at);
		if(d.at.length() <= 1)
			m.dust << d;
	}
	for(QVector3D& p : m.route)
		p = kept(p);
	m.selected = moved(m.selected);
	m.hasSelected = map.hasSelected && m.selected.length() <= 1;
	m.ship = moved(m.ship);
	m.hasShip = map.hasShip && m.ship.length() <= 1;
	return m;
}

QVector<Dust> Galaxy(const QImage& picture, double radius, double core)
{
	QVector<Dust> dust;
	const int n = 256;
	const QImage small = picture.scaled(n, n, Qt::IgnoreAspectRatio, Qt::SmoothTransformation).convertToFormat(QImage::Format_RGB32);
	if(small.isNull() || radius <= 0)
		return dust;
	// The arms: what is brighter than the rest at the same distance from the core.
	const auto off = [](int i) { return (i + .5) / (n / 2) - 1; };
	std::vector<double> ring(n, 0), count(n, 0);
	for(int y = 0; y < n; y++)
		for(int x = 0; x < n; x++)
		{
			const double r = std::hypot(off(x), off(y));
			if(r < 1)
			{
				ring[int(r * 40)] += QColor(small.pixel(x, y)).valueF();
				count[int(r * 40)]++;
			}
		}
	std::vector<double> upTo(n * n, 0);
	double sum = 0;
	for(int y = 0; y < n; y++)
		for(int x = 0; x < n; x++)
		{
			const double r = std::hypot(off(x), off(y));
			if(r < 1)
			{
				const double v = QColor(small.pixel(x, y)).valueF(), usual = ring[int(r * 40)] / count[int(r * 40)];
				sum += std::pow(v, 1.8) * (.1 + qBound(0., (v / qMax(.02, usual) - .95) * 6, 2.4)) * (1 - .6 * r * r);
			}
			upTo[y * n + x] = sum;
		}
	if(sum <= 0)
		return dust;
	std::mt19937 dice(7);		// Always the same.
	const auto roll = [&dice] { return dice() / 4294967296.; };
	const int clouds = 700, points = 2100;
	for(int i = 0; i < clouds + points; i++)
	{
		const int k = int(std::lower_bound(upTo.begin(), upTo.end(), roll() * sum) - upTo.begin());
		const int px = qMin(k, n * n - 1) % n, py = qMin(k, n * n - 1) / n;
		const double x = off(px) + (roll() - .5) * 2 / n, y = -off(py) + (roll() - .5) * 2 / n;
		QColor c(small.pixel(px, py));
		const double v = c.valueF();
		// As thick as the game makes it there, and thinner towards the top.
		const double thick = qMax(0., 1 - std::hypot(x, y)) * core * v, up = (1 - std::sqrt(roll())) * (roll() < .5 ? -1 : 1);
		c.setHsvF(qMax(0., double(c.hsvHueF())), qMin(1., c.hsvSaturationF() * 1.2), 1);
		const bool cloud = i < clouds;
		dust << Dust{ QVector3D(float(x * radius), float(y * radius), float(thick * up)), c, cloud ? .12f : .016f + .012f * float(roll()),
				float(cloud ? .07 + .17 * v : .35 + .55 * v) };
	}
	// The bulge glows as one.
	const QColor middle(small.pixel(n / 2, n / 2));
	const QColor warm = QColor::fromHsvF(qMax(0., double(middle.hsvHueF())), qMin(.45, double(middle.hsvSaturationF())), 1);
	for(int i = 0; i < 260; i++)
	{
		const double a = roll() * 2 * M_PI, z = roll() * 2 - 1, r = std::pow(roll(), .8) * core * .75, flat = std::sqrt(1 - z * z);
		dust << Dust{ QVector3D(float(r * flat * std::cos(a)), float(r * flat * std::sin(a)), float(r * z * .7)), warm, i < 60 ? .1f : .02f, i < 60 ? .12f : .6f };
	}
	return dust;
}

Atlas MakeAtlas(const QStringList& texts)
{
	Atlas atlas;
	atlas.key = texts.join('\n');
	atlas.image = QImage(kAtlas, kAtlas, QImage::Format_RGBA8888);
	atlas.image.fill(QColor(255, 255, 255, 0));
	QImage edges(kAtlas, kAtlas, QImage::Format_Grayscale8);		// White where the dark edge is.
	edges.fill(Qt::black);
	QPainter e(&edges);
	e.setRenderHint(QPainter::Antialiasing);
	QPainter p(&atlas.image);
	p.setRenderHints(QPainter::Antialiasing | QPainter::TextAntialiasing);
	p.setCompositionMode(QPainter::CompositionMode_Source);
	QRadialGradient glow(32, 32, 31);
	glow.setColorAt(0, QColor(255, 255, 255, 255));
	glow.setColorAt(.16, QColor(255, 255, 255, 235));
	glow.setColorAt(.34, QColor(255, 255, 255, 80));
	glow.setColorAt(1, QColor(255, 255, 255, 0));
	p.fillRect(QRect(0, 0, 64, 64), glow);
	QRadialGradient under(32, 32, 31);
	under.setColorAt(0, QColor(150, 150, 150));
	under.setColorAt(.35, QColor(130, 130, 130));
	under.setColorAt(1, Qt::black);
	e.fillRect(QRect(0, 0, 64, 64), under);
	for(int y = 0; y < 32; y++)
	{
		const double d = (y - 15.5) / 15.5;
		p.fillRect(QRect(66, y, 28, 1), QColor(255, 255, 255, qBound(0, int(255 * std::exp(-d * d * 44)), 255)));
		const int dark = int(120 * std::pow(1 - d * d, 1.5));
		e.fillRect(QRect(66, y, 28, 1), QColor(dark, dark, dark));
	}
	p.setCompositionMode(QPainter::CompositionMode_SourceOver);
	QFont font("DejaVu Sans");
	font.setStyleHint(QFont::SansSerif);
	font.setPixelSize(kTextPixels);
	p.setFont(font);
	p.setPen(Qt::white);
	const QFontMetrics fm(font);
	const int height = fm.height() + 2 * kPad, most = kAtlas / 2 - 12;
	int x = 4, y = 70;
	for(const QString& text : texts)
	{
		if(atlas.texts.contains(text))
			continue;
		const QString shown = fm.elidedText(text, Qt::ElideRight, most - 2 * kPad);
		const int width = fm.horizontalAdvance(shown) + 2 * kPad;
		if(x + width > kAtlas - 4)
		{
			x = 4;
			y += height + 4;
		}
		if(y + height > kAtlas)
			break;
		p.drawText(QRect(x, y, width, height), Qt::AlignCenter | Qt::TextSingleLine, shown);
		QPainterPath path;
		path.addText(x + kPad, y + kPad + fm.ascent(), font, shown);
		for(int i = 0; i < 4; i++)		// Softer outwards.
		{
			const int dark = 70 + i * 45;
			e.setPen(QPen(QColor(dark, dark, dark), 15 - i * 4, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
			e.setBrush(QColor(dark, dark, dark));
			e.drawPath(path);
		}
		atlas.texts.insert(text, QRectF(double(x) / kAtlas, double(y) / kAtlas, double(width) / kAtlas, double(height) / kAtlas));
		atlas.aspects.insert(text, double(width) / height);
		x += width + 8;
	}
	p.end();
	e.end();
	for(int line = 0; line < kAtlas; line++)
	{
		uchar* to = atlas.image.scanLine(line);
		const uchar* from = edges.constScanLine(line);
		for(int i = 0; i < kAtlas; i++)
			to[i * 4] = from[i];
	}
	return atlas;
}

QVector<Vertex> Build(const Map& map, const Atlas& atlas, const Look& look, float R, float floor, float source, const QVector3D& eye,
		const QVector3D& right, const QVector3D& up, double seconds)
{
	Builder b(atlas);
	b.eye = eye;
	b.right = right;
	b.up = up;
	const QVector3D X(1, 0, 0), Y(0, 1, 0), Z(0, 0, 1);
	const float thin = .013f * R, text = .115f * R;		// With the edge round the letters.
	const QColor cool = look.bright, violet(148, 136, 255), white(226, 236, 255);

	// On the plane: dashed rings and spokes, and the fore marked.
	const QVector3D ground(0, 0, -floor + .03f * R);
	b.Ring(ground, X, Y, R * .33f, 60, 2, 4, thin, violet, .7f);
	b.Ring(ground, X, Y, R * .66f, 96, 2, 3, thin, violet, .7f, -seconds * .02);
	b.Ring(ground, X, Y, R * .97f, 144, 5, 6, thin * 1.4f, cool, .95f, seconds * .03);
	b.Ring(ground, X, Y, R * .92f, 180, 1, 5, thin * 2.2f, violet, .8f, seconds * .03);
	for(int i = 0; i < 12; i++)
	{
		const double a = i * M_PI / 6;
		const QVector3D d(float(std::cos(a)), float(std::sin(a)), 0);
		b.Line(ground + d * R * .33f, ground + d * R * .88f, thin, violet, .12f, .6f);
	}
	// Light standing on the outer ring.
	for(int i = 0; i < 48; i++)
	{
		const double a = i * M_PI / 24 + seconds * .03;
		const QVector3D at = ground + QVector3D(float(std::cos(a)), float(std::sin(a)), 0) * R * .97f;
		b.Line(at, at + Z * R * (i % 4 ? .05f : i % 12 ? .12f : .2f), thin * 1.2f, i % 4 ? violet : cool, .75f, 0);
	}
	b.Line(ground + Y * R * .97f, ground + Y * R * 1.06f, thin * 2, white, .8f);
	// Behind the hologram as the reader stands, over the light on the ring.
	QVector3D away(-eye.x(), -eye.y(), 0);
	away = away.length() < .3f * R ? -Y : away.normalized();
	b.Text(ground + away * R * .97f + Z * R * .24f, Reach(map), text * 1.35f, white, 1, true);
	if(map.sensors || map.damaged)
	{
		// Before all names: these may not be hidden by one.
		const float blink = .65f + .35f * float(std::sin(seconds * 9));
		// From the pad's near side upwards: the states, two beside each other, then the alarms.
		QVector3D at = ground - away * R * .8f;
		const float low = text * .85f, high = text * 1.25f, gap = .08f * R;
		const auto wide = [&](const QString& t, float height) { return height * float(atlas.aspects.value(t)); };
		const auto row = [&](const QString& t, const QColor& c, float alpha, const QString& u, const QColor& d, float beta, float height) {
			const float width = wide(t, height) + (u.isEmpty() ? 0 : gap + wide(u, height));
			b.Text(at - right * width / 2, t, height, c, alpha);
			if(!u.isEmpty())
				b.Text(at - right * width / 2 + right * (wide(t, height) + gap), u, height, d, beta);
			at += up * height; };
		const auto colour = [&](const Status& s) { return s.level == Status::Bad ? kRed : s.level == Status::Active ? kAmber : s.level == Status::Ready ? cool : violet; };
		const auto strength = [](const Status& s) { return s.level == Status::Off ? .7f : 1.f; };
		const int lines = map.status.size();
		for(int i = (lines - 1) / 2 * 2; i >= 0 && lines; i -= 2)
		{
			const Status& s = map.status[i];
			if(i + 1 < lines)
				row(s.text, colour(s), strength(s), map.status[i + 1].text, colour(map.status[i + 1]), strength(map.status[i + 1]), low);
			else
				row(s.text, colour(s), strength(s), QString(), cool, 0, low);
		}
		if(map.weapons)
			row(kWeapons, kAmber, 1, map.turrets ? kTurrets : QString(), white, 1, high);
		else if(map.turrets)
			row(kTurrets, white, 1, QString(), white, 0, high);
		if(map.underFire)
			row(kUnderFire, kRed, blink, QString(), white, 0, text * 1.7f);
		if(map.underFire)
			b.Ring(ground, X, Y, R * 1.02f, 96, 1, 1, thin * 2.6f, kRed, blink);
	}
	// Floating: light from the plane up to the rings.
	if(source > floor + .05f)
		for(int i = 0; i < 24; i++)
		{
			const double a = i * M_PI / 12;
			const QVector3D d(float(std::cos(a)), float(std::sin(a)), 0);
			b.Line(QVector3D(0, 0, -source + .03f * R) + d * R * .12f, ground + d * R * .97f, thin, i % 2 ? violet : cool, .5f, .08f);
		}

	if(map.hasSelected)
		b.Text(map.selected * R + up * .13f * R, map.selectedName, text, white, 1, true);
	// The galaxy, under everything that is known of it.
	for(const Dust& d : map.dust)
		b.Glow(d.at * R, d.size * R, QColor::fromRgbF(d.color.redF() * .7 + cool.redF() * .3, d.color.greenF() * .7 + cool.greenF() * .3,
				d.color.blueF() * .7 + cool.blueF() * .3), d.light);
	const bool many = map.whole || map.stars.size() > 500;
	const float size = map.galaxy ? .26f : many ? .55f : 1.f;		// Small among the arms.
	for(const Lane& l : map.lanes)
		b.Arc(l.from * R, l.to * R, (l.to - l.from).length() * .16f * R, thin, violet, l.explored ? .85f : .35f);

	for(const Star& s : map.stars)
	{
		const QVector3D at = s.at * R;
		// The stem: light falling to the plane.
		if(!many || s.city)
		{
			const float fall = at.z() + floor;
			b.Line(at, at - Z * (s.explored ? fall : qMin(.3f * R, fall)), thin, s.explored ? cool : violet, s.explored ? .7f : .4f, 0);
			if(s.explored)
				b.Ring(QVector3D(at.x(), at.y(), ground.z()), X, Y, .022f * R, 12, 1, 1, thin * .8f, cool, .45f);
		}
		if(s.empty)
			b.Glow(at, .045f * R * size, violet, .6f);
		else if(s.explored)
			b.Glow(at, (s.city ? .13f : .1f) * R * size, s.city ? white : cool, 1);
		else
			b.Glow(at, .07f * R * size, violet, map.galaxy ? .5f : many ? .7f : .95f);
		if(s.city)
			b.Ring(at, right, up, .042f * R, 24, 1, 2, thin, cool, .8f);
		if(s.blackHole)
			b.Ring(at, right, up, .06f * R, 32, 3, 4, thin * 1.5f, kRed, .8f, -seconds * .4);
		if(map.names > 0 && atlas.texts.contains(s.name) && !(map.hasSelected && s.name == map.selectedName))
			b.Text(at + right * .035f * R + up * .012f * R, s.name, text * (s.explored ? .85f : .7f), s.explored ? white : QColor(204, 200, 255),
					s.explored ? 1.f : .95f);
	}

	if(map.sensors)
	{
		// The ship's own plane, out to where the sensors reach.
		const QVector3D x = map.across, y = map.along;
		if(map.range > 0 && map.range <= 1)
			b.Ring(QVector3D(), x, y, map.range * R, 120, 3, 4, thin * 1.2f, cool, .8f, seconds * .04);
		const float reach = (map.range > 0 ? qMin(map.range, 1.f) : 1.f) * R;
		b.Ring(QVector3D(), x, y, reach * .5f, 80, 1, 3, thin, violet, .6f);
		b.Line(-x * reach, x * reach, thin * .8f, violet, .4f);
		b.Line(-y * reach, y * reach * .94f, thin * .8f, violet, .4f);
		b.Line(y * reach * .94f, y * reach, thin * 2.2f, white, .9f);		// The bow.
		// The sweep.
		const double turn = -seconds * .9;
		for(int i = 0; i < 14; i++)
		{
			const double a = turn + i * .035;
			b.Line(QVector3D(), (x * float(std::cos(a)) + y * float(std::sin(a))) * reach, thin, cool, 0, .5f * (1 - i / 14.f));
		}
	}
	if(map.damaged && map.own.shape)
	{
		// The ship itself, its bow to the fore; redder as its hull goes.
		const Blueprint& ship = *map.own.shape;
		const QVector3D middle = (ship.low + ship.high) / 2;
		const float scale = .96f * R / qMax(1.f, (ship.high - ship.low).length() / 2);
		const auto on = [&](const QVector3D& p) { return (p - middle) * scale; };
		const float gone = (100 - map.own.hull) / 100.f;
		const QColor hull = QColor::fromRgbF(cool.redF() * (1 - gone) + kRed.redF() * gone, cool.greenF() * (1 - gone) + kRed.greenF() * gone,
				cool.blueF() * (1 - gone) + kRed.blueF() * gone);
		const float faint = ship.edges.size() > 700 ? .4f : .55f, blink = .6f + .4f * float(std::sin(seconds * 6));
		for(const Edge& e : ship.edges)
			b.Line(on(e.from), on(e.to), thin * .7f, hull, faint);
		for(const QString& room : map.own.airless)
		{
			bool named = false;
			for(const Box& r : ship.rooms.value(room))
			{
				const auto at = [&](int i) { return on(QVector3D(i & 1 ? r.high.x() : r.low.x(), i & 2 ? r.high.y() : r.low.y(), i & 4 ? r.high.z() : r.low.z())); };
				for(int i = 0; i < 8; i++)
					for(int k = 1; k < 8; k *= 2)
						if(!(i & k))
							b.Line(at(i), at(i | k), thin * 1.3f, kRed, blink);
				if(!named)
					b.Text((at(0) + at(7)) / 2, room.toUpper(), text * .8f, kRed, 1, true);
				named = true;
			}
		}
		// Every system is a small light; the damaged ones stand out.
		for(const QVector3D& p : ship.places)
			b.Glow(on(p), .03f * R, cool, .45f);
		for(const Hurt& h : map.own.hurt)
		{
			if(!h.placed)
				continue;
			const QColor c = h.percent >= 50 ? kRed : kAmber;
			const QVector3D at = on(h.at);
			b.Glow(at, (h.percent >= 50 ? .15f : .1f) * R, c, h.percent >= 100 ? blink : 1);
			b.Ring(at, right, up, .06f * R, 32, h.percent >= 100 ? 1 : 5, h.percent >= 100 ? 1 : 8, thin * 1.6f, c, 1, seconds * .6);
			b.Line(at, QVector3D(at.x(), at.y(), ground.z()), thin * .9f, c, .5f, .1f);
			b.Text(at + right * .075f * R + up * .015f * R, h.name, text * .85f, c, 1);
		}
		for(const Impact& s : map.struck)
		{
			const QVector3D at = on(s.from);
			b.Glow(at, (.1f + .2f * s.age) * R, s.shield ? cool : kRed, 1 - s.age);
			b.Ring(at, right, up, (.03f + .2f * s.age) * R, 32, 1, 1, thin * 2, s.shield ? cool : kRed, 1 - s.age);
		}
	}
	for(const Contact& s : map.contacts)
	{
		const QVector3D at = s.at * R;
		const QColor color = s.stance == Contact::Enemy ? kRed : s.stance == Contact::Own ? cool : s.stance == Contact::Friend ? QColor(110, 240, 160)
				: s.kind == Contact::Sun ? QColor(255, 214, 130) : QColor(176, 170, 255);
		b.Line(at, s.foot * R, thin * .8f, color, .5f, .1f);
		if(s.kind == Contact::Sun)
			b.Glow(at, .2f * R, color, 1);
		else if(s.kind == Contact::World)
		{
			b.Glow(at, .07f * R, color, .9f);
			b.Ring(at, right, up, .045f * R, 24, 1, 1, thin, color, .9f);
		}
		else if(s.kind == Contact::Ship)
		{
			// A dart.
			const QVector3D tip = at + up * .04f * R, l = at - up * .028f * R - right * .024f * R, r = at - up * .028f * R + right * .024f * R,
					tail = at - up * .012f * R;
			for(const auto& e : { qMakePair(tip, l), qMakePair(l, tail), qMakePair(tail, r), qMakePair(r, tip) })
				b.Line(e.first, e.second, thin * 1.5f, color, 1);
			b.Glow(at, .06f * R, color, .6f);
		}
		else if(s.kind == Contact::Base)
		{
			const QVector3D q = right * .026f * R, w = up * .026f * R;
			for(const auto& e : { qMakePair(at - q - w, at - q + w), qMakePair(at - q + w, at + q + w), qMakePair(at + q + w, at + q - w),
					qMakePair(at + q - w, at - q - w) })
				b.Line(e.first, e.second, thin * 1.5f, color, 1);
		}
		else
			b.Glow(at, .05f * R, color, .9f);
		if(s.locked)
			b.Ring(at, right, up, .075f * R, 32, 5, 8, thin * 1.8f, kRed, 1, -seconds * .8);
		if(!(map.hasSelected && s.name == map.selectedName))
			b.Text(at + right * .05f * R + up * .012f * R, s.name, text * .8f, color, .9f);
	}

	for(const Shot& s : map.shots)
	{
		const QColor color = s.by == Shot::Turret ? white : s.by == Shot::Bay ? kAmber : s.by == Shot::AtShip ? kRed : violet;
		const bool light = s.by == Shot::Turret || s.by == Shot::Other;
		const QVector3D a = s.from * R, c = s.to * R;
		b.Line(a, c, thin * (light ? 1.6f : 2.8f), color, (1 - s.age) * .35f, 1 - s.age);
		// The shot itself runs along it.
		b.Glow(a + (c - a) * qMin(1.f, s.age * 2.5f), (light ? .06f : .1f) * R, color, 1 - s.age);
	}
	for(const Rocket& s : map.rockets)
	{
		const QVector3D at = s.at * R;
		const QColor color = s.incoming ? kRed : s.own ? kAmber : violet;
		b.Glow(at, .065f * R, color, 1);
		b.Line(at - s.heading * .12f * R, at, thin * 1.6f, color, 0, 1);
		if(s.incoming)
		{
			// Where it is going: to the ship.
			for(int i = 0; i < 9; i++)
				b.Line(at * (1 - i / 9.f), at * (1 - (i + .5f) / 9), thin, color, .75f);
			b.Ring(at, right, up, .05f * R, 24, 2, 3, thin * 1.6f, color, 1, seconds * 3);
		}
	}
	for(const Impact& s : map.impacts)
	{
		// A streak out of its direction, a wave round the ship, and that side of the pad alight.
		const float fade = 1 - s.age;
		b.Line(s.from * .8f * R, s.from * .14f * R, thin * 3.2f, kRed, 0, fade);
		b.Glow(s.from * .14f * R, .2f * R, s.shield ? cool : kRed, fade);
		b.Ring(s.from * .14f * R, right, up, (.04f + .22f * s.age) * R, 32, 1, 1, thin * 2, s.shield ? cool : kRed, fade);
		if(s.from.x() * s.from.x() + s.from.y() * s.from.y() > .01f)
		{
			const double middle = std::atan2(s.from.y(), s.from.x());
			for(int i = -6; i < 6; i++)
			{
				const auto on = [&](int k, float r) {
					const double a = middle + k * .07;
					return ground + QVector3D(float(std::cos(a)), float(std::sin(a)), 0) * R * r; };
				const float strong = fade * (1 - std::abs(i + .5f) / 8);
				b.Line(on(i, .97f), on(i + 1, .97f), thin * 7, kRed, strong);
				b.Line(on(i, .97f), on(i, .97f) + Z * .22f * R, thin * 3, kRed, strong, 0);
			}
		}
	}

	for(int i = 0; i + 1 < map.route.size(); i++)
		b.Arc(map.route[i] * R, map.route[i + 1] * R, (map.route[i + 1] - map.route[i]).length() * .22f * R, thin * 1.8f, kRed, .95f, seconds * .6);

	if(map.hasShip)
	{
		// The turning rings round the ship.
		const QVector3D at = map.ship * R, x = QVector3D(.94f, 0, .34f), y = Y, z = QVector3D::crossProduct(x, y);
		b.Glow(at, .13f * R, kRed, 1);
		b.Glow(at, .05f * R, white, 1);
		b.Ring(at, x, y, .11f * R, 40, 7, 10, thin * 1.6f, cool, .9f, seconds * .5);
		b.Ring(at, x, y, .135f * R, 72, 1, 2, thin * 1.6f, cool, .7f, -seconds * .3);
		b.Ring(at + z * .01f * R, x, y, .165f * R, 64, 13, 16, thin, violet, .9f, seconds * .18);
		b.Line(at, QVector3D(at.x(), at.y(), ground.z()), thin * 1.3f, kRed, .7f, .1f);
	}

	if(map.hasSelected)
	{
		// The dotted ring with four ticks, and brackets.
		const QVector3D at = map.selected * R;
		const float r = .1f * R;
		b.Ring(at, right, up, r, 64, 1, 2, thin * 1.8f, white, .95f);
		b.Ring(at, right, up, r * 1.16f, 48, 9, 12, thin, cool, .7f, seconds * .25);
		for(int i = 0; i < 4; i++)
		{
			const QVector3D d = i == 0 ? right : i == 1 ? up : i == 2 ? -right : -up;
			b.Line(at + d * r * .72f, at + d * r * .95f, thin * 1.8f, white, .95f);
		}
	}
	return b.out;
}

} // namespace live

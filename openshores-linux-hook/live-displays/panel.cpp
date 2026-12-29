#include "panel.h"
#include <QFont>
#include <QFontMetrics>
#include <QPainter>
#include <cmath>

namespace live {
namespace {

const QColor kGood(96, 232, 150), kWarn(255, 205, 84), kBad(255, 98, 84);		// The same in every style.
Look g_look;		// Of the panel being painted.
const int kLeft = 36, kRight = kPanelWidth - 36;

QFont Font(int pixels, bool bold = false)
{
	QFont f("DejaVu Sans");
	f.setStyleHint(QFont::SansSerif);
	f.setPixelSize(pixels);
	f.setBold(bold);
	return f;
}

void Text(QPainter& p, const QRect& r, int flags, const QString& text, const QColor& color, int pixels, bool bold = false)
{
	p.setFont(Font(pixels, bold));
	p.setPen(color);
	p.drawText(r, flags | Qt::TextSingleLine, p.fontMetrics().elidedText(text, Qt::ElideRight, r.width()));
}

int Percent(double part, double whole)
{
	return whole > 0 ? qBound(0, int(std::floor(part / whole * 100 + .5)), 100) : 0;
}

QColor Level(int percent)
{
	return percent < 15 ? kBad : percent < 40 ? kWarn : kGood;
}

QString AlertName(Alert a)
{
	return a == Red ? "RED" : a == Yellow ? "YELLOW" : "GREEN";
}

QColor AlertColor(Alert a)
{
	return a == Red ? kBad : a == Yellow ? kWarn : kGood;
}

QString Speed(const State& s)
{
	if(s.lights >= 1)
		return QString("%1 c").arg(s.lights, 0, 'f', 1);
	if(s.speed >= 10000)
		return QString("%1 km/s").arg(s.speed / 1000, 0, 'f', 1);
	return QString("%1 m/s").arg(s.speed, 0, 'f', s.speed < 99.95 ? 1 : 0);
}

int Heading(const State& s)
{
	return (int(std::floor(s.heading + .5)) % 360 + 360) % 360;
}

QString DriveName(Drive d)
{
	switch(d)
	{
	case NoDrive: return "NONE";
	case DriveOff: return "OFF";
	case DriveWarming: return "WARMING";
	case DriveReady: return "ON";
	case DriveHot: return "HOT";
	}
	return QString();
}

QColor DriveColor(Drive d)
{
	return d == DriveReady || d == DriveHot ? kGood : d == DriveWarming ? kWarn : g_look.dim;
}

QString Title(const QString& kind, const State& s)
{
	if(kind == "nav")
		return "STELLAR CARTOGRAPHY";
	if(kind == "ship")
		return s.name.isEmpty() ? QString("SHIP") : s.name.toUpper();
	if(kind == "tactical")
		return "TACTICAL";
	if(kind == "status")
		return "SYSTEMS STATUS";
	if(kind == "damage")
		return "DAMAGE CONTROL";
	return "SUBSPACE TELEMETRY";
}

// A line of label and value; with a bar under it when percent is not negative.
void Row(QPainter& p, int y, const QString& label, const QString& value, const QColor& color, int percent = -1)
{
	Text(p, QRect(kLeft, y, 330, 36), Qt::AlignLeft | Qt::AlignVCenter, label, g_look.dim, 25);
	Text(p, QRect(kLeft + 330, y, kRight - kLeft - 330, 36), Qt::AlignRight | Qt::AlignVCenter, value, color, 29, true);
	if(percent >= 0)
	{
		const QRect bar(kLeft, y + 41, kRight - kLeft, 14);
		p.fillRect(bar, g_look.trough);
		p.fillRect(QRect(bar.x(), bar.y(), bar.width() * percent / 100, bar.height()), color);
	}
}

void Nav(QPainter& p, const State& s)
{
	Text(p, QRect(kLeft, 88, kRight - kLeft, 30), Qt::AlignLeft | Qt::AlignVCenter, "LOCATION", g_look.dim, 22);
	Text(p, QRect(kLeft, 118, kRight - kLeft, 48), Qt::AlignLeft | Qt::AlignVCenter, s.place.isEmpty() ? QString("UNKNOWN") : s.place,
			g_look.text, 36, true);
	Text(p, QRect(kLeft, 190, 330, 30), Qt::AlignLeft | Qt::AlignVCenter, "SPEED", g_look.dim, 22);
	Text(p, QRect(kLeft, 220, 350, 70), Qt::AlignLeft | Qt::AlignVCenter, Speed(s), g_look.bright, 50, true);
	Text(p, QRect(400, 190, kRight - 400, 30), Qt::AlignLeft | Qt::AlignVCenter, "HEADING / PITCH", g_look.dim, 22);
	const QChar degree(0xb0);
	Text(p, QRect(400, 220, kRight - 400, 70), Qt::AlignLeft | Qt::AlignVCenter, s.flight
			? QString("%1%2  %3%2").arg(Heading(s), 3, 10, QChar('0')).arg(degree).arg(int(std::floor(s.pitch + .5)))
			: QString("- - -"), g_look.bright, 50, true);
	// The compass: 120 degrees around the heading.
	const QRect tape(kLeft, 330, kRight - kLeft, 110);
	p.fillRect(tape, g_look.trough);
	if(s.flight)
	{
		p.save();
		p.setClipRect(tape);
		const int h = Heading(s);
		for(int d = h - 65; d <= h + 65; d++)
		{
			const int at = (d % 360 + 360) % 360, x = tape.center().x() + (d - h) * tape.width() / 120;
			if(at % 10)
				continue;
			const bool big = at % 30 == 0;
			p.setPen(QPen(big ? g_look.bright : g_look.line, big ? 3 : 2));
			p.drawLine(x, tape.top(), x, tape.top() + (big ? 34 : 20));
			if(big)
				Text(p, QRect(x - 50, tape.top() + 44, 100, 44), Qt::AlignCenter, at % 90 ? QString::number(at)
						: QString("NESW").mid(at / 90, 1), g_look.text, at % 90 ? 26 : 34, at % 90 == 0);
		}
		p.restore();
		p.setPen(QPen(kWarn, 4));
		p.drawLine(tape.center().x(), tape.top() - 10, tape.center().x(), tape.top() + 38);
	}
}

void Ship(QPainter& p, const State& s)
{
	Row(p, 92, "DESIGN", s.design.isEmpty() ? QString("-") : s.design, g_look.text);
	const QRect box(kLeft, 150, kRight - kLeft, 140);
	const QColor c = AlertColor(s.alert);
	p.fillRect(box, QColor(c.red(), c.green(), c.blue(), 46));
	p.setPen(QPen(c, 3));
	p.drawRect(box);
	Text(p, QRect(box.x(), box.y() + 12, box.width(), 32), Qt::AlignCenter, "CONDITION", g_look.text, 24);
	Text(p, QRect(box.x(), box.y() + 44, box.width(), 84), Qt::AlignCenter, AlertName(s.alert), c, 66, true);
	Row(p, 330, "WORST DAMAGE", s.worstDamage ? QString("%1 %").arg(s.worstDamage) : QString("NONE"),
			s.worstDamage >= 100 ? kBad : s.worstDamage > 50 ? kWarn : kGood, qBound(0, s.worstDamage, 100));
}

void Tactical(QPainter& p, const State& s)
{
	Row(p, 88, "OWN SHIP", QString("CONDITION %1").arg(AlertName(s.alert)), AlertColor(s.alert));
	if(!(s.shieldUnits > 0))
	{
		Text(p, QRect(kLeft, 200, kRight - kLeft, 80), Qt::AlignCenter, "NO SHIELDS ON BOARD", g_look.dim, 40, true);
		return;
	}
	Row(p, 130, "SHIELDS", s.shieldsUp ? "UP" : "DOWN", s.shieldsUp ? kGood : kWarn);
	static const char* const names[6] = { "FRONT", "BACK", "LEFT", "RIGHT", "TOP", "BOTTOM" };
	for(int i = 0; i < 6; i++)
	{
		const int percent = Percent(s.shield[i], s.shieldUnits), x = i % 2 ? kPanelWidth / 2 + 14 : kLeft, y = 190 + i / 2 * 82;
		const int width = kRight - (kPanelWidth / 2 + 14);
		Text(p, QRect(x, y, 200, 34), Qt::AlignLeft | Qt::AlignVCenter, names[i], g_look.dim, 24);
		Text(p, QRect(x + 200, y, width - 200, 34), Qt::AlignRight | Qt::AlignVCenter, QString("%1 %").arg(percent), Level(percent), 27, true);
		p.fillRect(QRect(x, y + 38, width, 16), g_look.trough);
		p.fillRect(QRect(x, y + 38, width * percent / 100, 16), Level(percent));
	}
}

void Status(QPainter& p, const State& s)
{
	Row(p, 84, "POWER PLANT", s.powerPlant ? "ONLINE" : "OFFLINE", s.powerPlant ? kGood : kBad);
	const int cap = Percent(s.capacitor, s.capacitorMax);
	Row(p, 130, "CAPACITOR", s.capacitorMax > 0 ? QString("%1 %").arg(cap) : QString("NONE"), s.capacitorMax > 0 ? Level(cap) : g_look.dim,
			s.capacitorMax > 0 ? cap : -1);
	Row(p, 206, "FUEL", s.usesFuel ? QString("%1 %").arg(s.fuel) : QString("NOT NEEDED"), s.usesFuel ? Level(s.fuel) : g_look.dim,
			s.usesFuel ? qBound(0, s.fuel, 100) : -1);
	if(s.shieldUnits > 0)
	{
		double sum = 0;
		for(double v : s.shield)
			sum += v;
		const int percent = Percent(sum, s.shieldUnits * 6);
		Row(p, 282, "SHIELDS", QString("%1   %2 %").arg(s.shieldsUp ? "UP" : "DOWN").arg(percent), s.shieldsUp ? Level(percent) : kWarn, percent);
	}
	else
		Row(p, 282, "SHIELDS", "NONE", g_look.dim);
	Row(p, 364, "LIFE SUPPORT", s.lifeSupport ? "WORKING" : "NOT WORKING", s.lifeSupport ? kGood : kBad);
}

void Ftl(QPainter& p, const State& s)
{
	Row(p, 88, "GRAVITY DRIVE", s.gravityDrive ? "ON" : "OFF", s.gravityDrive ? kGood : g_look.dim);
	Row(p, 150, "THROTTLE", QString("%1 %").arg(s.throttle * 10), g_look.bright);
	const QRect bar(kLeft, 196, kRight - kLeft, 22);
	p.fillRect(bar, g_look.trough);
	const int middle = bar.center().x(), length = bar.width() / 2 * qBound(-10, s.throttle, 10) / 10;
	p.fillRect(QRect(length < 0 ? middle + length : middle, bar.y(), std::abs(length), bar.height()), s.throttle < 0 ? kWarn : g_look.bright);
	p.setPen(QPen(g_look.text, 2));
	p.drawLine(middle, bar.top() - 5, middle, bar.bottom() + 5);
	Row(p, 254, "WARP DRIVE", DriveName(s.warp), DriveColor(s.warp));
	if(s.warp != NoDrive)
		Row(p, 306, "WARP SETTING", QString::number(s.warpSetting), g_look.bright);
	Row(p, 372, "WORMHOLE DRIVE", DriveName(s.wormhole), DriveColor(s.wormhole));
}

QColor HurtColor(int percent) { return percent >= 50 ? kBad : kWarn; }

// The ship from its side, bow to the left, and what is damaged where it is.
void Profile(QPainter& p, const Damage& d, const QRect& box)
{
	p.setPen(QPen(g_look.trough, 2));
	for(int i = 0; i <= 12; i++)
		p.drawLine(box.left() + box.width() * i / 12, box.top(), box.left() + box.width() * i / 12, box.bottom());
	if(!d.shape || d.shape->edges.isEmpty())
	{
		Text(p, box, Qt::AlignCenter, d.shape ? "NO PLANS OF THIS SHIP" : "READING THE SHIP'S PLANS", g_look.dim, 28);
		return;
	}
	const Blueprint& b = *d.shape;
	const QVector3D size = b.high - b.low, middle = (b.low + b.high) / 2;
	const double scale = qMin((box.width() - 24) / qMax(1.f, size.y()), (box.height() - 20) / qMax(1.f, size.z()));
	const auto on = [&](const QVector3D& v) {
		return QPointF(box.center().x() - (v.y() - middle.y()) * scale, box.center().y() - (v.z() - middle.z()) * scale); };
	// Kept: only what is damaged changes.
	static QImage kept;
	static std::shared_ptr<const Blueprint> of;
	static QRgb in[2];
	const QColor line = d.hull >= 100 ? g_look.bright : QColor::fromRgbF(
			g_look.bright.redF() * d.hull / 100 + kBad.redF() * (100 - d.hull) / 100, g_look.bright.greenF() * d.hull / 100 + kBad.greenF() * (100 - d.hull) / 100,
			g_look.bright.blueF() * d.hull / 100 + kBad.blueF() * (100 - d.hull) / 100);
	if(of != d.shape || in[0] != line.rgba() || in[1] != g_look.ground.rgba())
	{
		of = d.shape;
		in[0] = line.rgba();
		in[1] = g_look.ground.rgba();
		kept = QImage(kPanelWidth, kPanelHeight, QImage::Format_ARGB32_Premultiplied);
		kept.fill(Qt::transparent);
		QPainter q(&kept);
		q.setRenderHint(QPainter::Antialiasing);
		QColor thin = line;
		thin.setAlpha(b.edges.size() > 700 ? 90 : 130);
		q.setPen(QPen(thin, 1.4));
		for(const Edge& e : b.edges)
			q.drawLine(on(e.from), on(e.to));
	}
	p.drawImage(0, 0, kept);
	for(const QString& room : d.airless)
		for(const Box& r : b.rooms.value(room))
			p.fillRect(QRectF(on(r.low), on(r.high)).normalized(), QColor(kBad.red(), kBad.green(), kBad.blue(), 110));
	for(int i = d.hurt.size() - 1; i >= 0; i--)
	{
		const Hurt& h = d.hurt[i];
		if(!h.placed)
			continue;
		const QColor c = HurtColor(h.percent);
		p.setPen(QPen(c, 3));
		p.setBrush(QColor(c.red(), c.green(), c.blue(), 120));
		p.drawEllipse(on(h.at), h.percent >= 50 ? 11 : 8, h.percent >= 50 ? 11 : 8);
		p.setBrush(Qt::NoBrush);
	}
	Text(p, QRect(box.left(), box.bottom() - 22, 80, 22), Qt::AlignLeft | Qt::AlignVCenter, "BOW", g_look.dim, 16);
	Text(p, QRect(box.right() - 80, box.bottom() - 22, 80, 22), Qt::AlignRight | Qt::AlignVCenter, "STERN", g_look.dim, 16);
}

void DamageControl(QPainter& p, const State& s)
{
	const Damage& d = s.damage;
	Profile(p, d, QRect(kLeft, 76, kRight - kLeft, 204));
	// The hull, and what needs doing.
	const int split = 250;
	Text(p, QRect(kLeft, 290, 200, 26), Qt::AlignLeft | Qt::AlignVCenter, "HULL", g_look.dim, 22);
	if(d.structure != d.hull)			// What the game's consoles say, so that nobody has to wonder.
		Text(p, QRect(kLeft + 72, 290, split - kLeft - 96, 26), Qt::AlignRight | Qt::AlignVCenter, QString("GAME: %1 %").arg(d.structure), g_look.dim, 17);
	Text(p, QRect(kLeft, 312, split - kLeft, 62), Qt::AlignLeft | Qt::AlignVCenter, QString("%1 %").arg(d.hull), d.hull < 35 ? kBad : d.hull < 75 ? kWarn : kGood, 52, true);
	const QRect bar(kLeft, 378, split - kLeft - 24, 12);
	p.fillRect(bar, g_look.trough);
	p.fillRect(QRect(bar.x(), bar.y(), bar.width() * d.hull / 100, bar.height()), d.hull < 35 ? kBad : d.hull < 75 ? kWarn : kGood);
	Text(p, QRect(kLeft, 400, split - kLeft - 24, 28), Qt::AlignLeft | Qt::AlignVCenter, d.airless.isEmpty() ? QString("AIR IN ALL ROOMS") :
			d.airless.size() == 1 ? QString("NO AIR: 1 ROOM") : QString("NO AIR: %1 ROOMS").arg(d.airless.size()), d.airless.isEmpty() ? g_look.dim : kBad, 20, !d.airless.isEmpty());
	if(d.fire)
	{
		const QRect band(kRight - 200, 78, 200, 30);
		p.fillRect(band, kBad);
		Text(p, band, Qt::AlignCenter, "SHIP ON FIRE", Qt::black, 22, true);
	}
	if(d.hurt.isEmpty())
		Text(p, QRect(split, 300, kRight - split, 110), Qt::AlignCenter, "NO DAMAGE", kGood, 29, true);
	const int most = 5;
	for(int i = 0; i < d.hurt.size() && i < most; i++)
	{
		const Hurt& h = d.hurt[i];
		const QColor c = HurtColor(h.percent);
		const int y = 288 + i * 30;
		if(i == most - 1 && d.hurt.size() > most)
		{
			Text(p, QRect(split, y, kRight - split, 25), Qt::AlignLeft | Qt::AlignVCenter, QString("AND %1 MORE").arg(d.hurt.size() - i), g_look.dim, 20);
			break;
		}
		Text(p, QRect(split, y, 300, 25), Qt::AlignLeft | Qt::AlignVCenter, h.name, g_look.text, 20);
		Text(p, QRect(kRight - 165, y, 165, 25), Qt::AlignRight | Qt::AlignVCenter, h.percent >= 100 ? QString("DESTROYED") : QString("-%1 %").arg(h.percent), c, 20, true);
		p.fillRect(QRect(split, y + 25, kRight - split, 3), g_look.trough);
		p.fillRect(QRect(split, y + 25, (kRight - split) * h.percent / 100, 3), c);
	}
	Text(p, QRect(kLeft, 444, kRight - kLeft, 36), Qt::AlignLeft | Qt::AlignVCenter, d.needs.isEmpty() ? QString("NO SPARE PARTS NEEDED") : "NEEDS " + d.needs,
			d.needs.isEmpty() ? g_look.dim : kWarn, 21);
}

} // namespace

Look LookOf(int style, bool holo)
{
	Look l;
	const auto set = [&l](QColor ground, QColor band, QColor line, QColor bright, QColor text, QColor dim) {
		l.ground = ground; l.band = band; l.line = line; l.bright = bright; l.text = text; l.dim = dim; l.title = bright; };
	switch(style)
	{
	case 0: set(QColor(26, 26, 30), QColor(84, 82, 82), QColor(150, 146, 138), QColor(158, 208, 240), QColor(238, 234, 226), QColor(168, 163, 154)); break;
	case 1: set(QColor(12, 13, 15), QColor(44, 46, 50), QColor(96, 99, 105), QColor(126, 190, 236), QColor(228, 231, 235), QColor(140, 144, 150)); break;
	case 2: set(QColor(20, 23, 25), QColor(60, 66, 70), QColor(96, 100, 104), QColor(96, 176, 236), QColor(222, 228, 232), QColor(142, 150, 156)); break;
	case 3: set(QColor(24, 28, 40), QColor(58, 66, 84), QColor(196, 160, 88), QColor(232, 196, 118), QColor(236, 224, 192), QColor(168, 158, 136)); break;
	case 4: set(QColor(0, 0, 0), QColor(255, 153, 0), QColor(204, 153, 204), QColor(255, 180, 64), QColor(255, 220, 180), QColor(153, 153, 255)); break;
	case 5: set(QColor(44, 46, 50), QColor(88, 91, 96), QColor(120, 172, 255), QColor(150, 194, 255), QColor(214, 232, 255), QColor(158, 170, 186)); break;
	case 6: set(QColor(32, 32, 34), QColor(80, 78, 74), QColor(226, 70, 44), QColor(255, 146, 96), QColor(242, 240, 230), QColor(170, 166, 156)); break;
	case 7: set(QColor(6, 32, 48), QColor(20, 70, 96), QColor(96, 206, 255), QColor(156, 232, 255), QColor(214, 246, 255), QColor(110, 176, 204)); break;
	default: set(QColor(5, 13, 22), QColor(16, 62, 86), QColor(38, 110, 140), QColor(120, 226, 255), QColor(214, 240, 248), QColor(108, 158, 176)); break;
	}
	if(style == 4)
	{
		l.pills = true;
		l.title = Qt::black;
	}
	if(holo && style != 7 && !l.pills)
	{
		// The style's hue as light: a tinted ground and glowing lines.
		const int hue = style == 3 ? 40 : style == 6 ? 14 : 205;
		l.ground = QColor::fromHsv(hue, 190, 40);
		l.band = QColor::fromHsv(hue, 170, 92);
		l.line = l.bright;
	}
	l.trough = QColor((l.ground.red() * 2 + l.band.red()) / 3, (l.ground.green() * 2 + l.band.green()) / 3, (l.ground.blue() * 2 + l.band.blue()) / 3);
	if(l.pills)
		l.trough = QColor(52, 44, 60);
	l.ground.setAlpha(238);			// The static picture lies behind: it must not show through.
	return l;
}

QString Key(const QString& kind, const State& s)
{
	QStringList k(Title(kind, s));
	if(kind == "nav")
		k << s.place << Speed(s) << (s.flight ? QString("%1/%2").arg(Heading(s)).arg(int(std::floor(s.pitch + .5))) : QString());
	else if(kind == "ship")
		k << s.design << AlertName(s.alert) << QString::number(s.worstDamage);
	else if(kind == "ftl")
		k << QString("%1 %2 %3 %4 %5").arg(s.gravityDrive).arg(s.throttle).arg(s.warp).arg(s.warpSetting).arg(s.wormhole);
	else if(kind == "damage")
	{
		k << QString("%1 %2 %3 %4 %5").arg(quintptr(s.damage.shape.get())).arg(s.damage.hull).arg(s.damage.structure).arg(s.damage.fire).arg(s.damage.needs) << s.damage.airless;
		for(const Hurt& h : s.damage.hurt)
			k << QString("%1 %2 %3").arg(h.name).arg(h.percent).arg(h.placed);
	}
	else
	{
		k << AlertName(s.alert) << QString("%1 %2 %3 %4 %5 %6").arg(s.powerPlant).arg(Percent(s.capacitor, s.capacitorMax))
				.arg(s.capacitorMax > 0).arg(s.fuel).arg(s.usesFuel).arg(s.lifeSupport)
			<< QString("%1 %2").arg(s.shieldUnits > 0).arg(s.shieldsUp);
		for(double v : s.shield)
			k << QString::number(Percent(v, s.shieldUnits));
	}
	return k.join('\n');
}

QImage Paint(const QString& kind, const State& s, const Look& look)
{
	g_look = look;
	QImage image(kPanelWidth, kPanelHeight, QImage::Format_RGBA8888);
	image.fill(g_look.ground);
	QPainter p(&image);
	p.setRenderHints(QPainter::Antialiasing | QPainter::TextAntialiasing);
	if(look.pills)
	{
		p.setPen(Qt::NoPen);
		p.setBrush(look.band);
		p.drawRoundedRect(QRect(14, 12, kRight - 124 - 14, 46), 23, 23);
		p.setBrush(look.line);
		p.drawRoundedRect(QRect(kRight - 112, 12, kPanelWidth - 14 - (kRight - 112), 46), 23, 23);
	}
	else
		p.fillRect(QRect(0, 0, kPanelWidth, 66), look.band);
	Text(p, QRect(kLeft, 2, 520, 66), Qt::AlignLeft | Qt::AlignVCenter, Title(kind, s), look.title, 34, true);
	p.setPen(Qt::NoPen);
	const QColor live = look.pills ? look.title : kGood;
	p.setBrush(live);
	p.drawEllipse(QPoint(kRight - 86, 33), 8, 8);
	p.setBrush(Qt::NoBrush);
	Text(p, QRect(kRight - 70, 0, 70, 66), Qt::AlignRight | Qt::AlignVCenter, "LIVE", live, 25, true);
	if(kind == "nav")
		Nav(p, s);
	else if(kind == "ship")
		Ship(p, s);
	else if(kind == "tactical")
		Tactical(p, s);
	else if(kind == "status")
		Status(p, s);
	else if(kind == "damage")
		DamageControl(p, s);
	else
		Ftl(p, s);
	p.setPen(QPen(g_look.line, 4));
	p.setRenderHint(QPainter::Antialiasing, false);
	p.drawRect(2, 2, kPanelWidth - 4, kPanelHeight - 4);
	return image;
}

} // namespace live

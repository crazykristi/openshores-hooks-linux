// Paints the panels with made-up values to PNG files:  preview FOLDER
#include "panel.h"
#include <QGuiApplication>
#include <QPainter>
#include <cstdio>

int main(int argc, char** argv)
{
	QGuiApplication app(argc, argv);
	const QString folder = argc > 1 ? argv[1] : ".";
	live::State cruise;
	cruise.name = "Example Wayfarer";
	cruise.design = "Live Display Test";
	cruise.place = "Example System";
	cruise.flight = true;
	cruise.speed = 1240;
	cruise.heading = 47;
	cruise.pitch = -6;
	cruise.throttle = 6;
	cruise.powerPlant = cruise.lifeSupport = cruise.gravityDrive = true;
	cruise.capacitor = 82;
	cruise.capacitorMax = 100;
	cruise.fuel = 64;
	cruise.warp = live::DriveReady;
	cruise.warpSetting = 3;
	live::State fight = cruise;
	fight.alert = live::Red;
	fight.worstDamage = 100;
	fight.speed = 48200;
	fight.heading = 351;
	fight.pitch = 22;
	fight.throttle = -4;
	fight.powerPlant = fight.lifeSupport = false;
	fight.capacitor = 11;
	fight.fuel = 23;
	fight.shieldUnits = fight.shieldUnitsWorking = 40;
	fight.shieldsUp = true;
	const double shields[6] = { 40, 31, 14, 5, 22, 0 };
	for(int i = 0; i < 6; i++)
		fight.shield[i] = shields[i];
	fight.warp = live::DriveWarming;
	fight.wormhole = live::DriveOff;
	const char* const kinds[] = { "nav", "ship", "tactical", "status", "ftl" };
	QImage sheet(5 * 520 + 20, 2 * 350 + 20, QImage::Format_RGB32);
	sheet.fill(QColor(70, 74, 80));
	QPainter p(&sheet);
	p.setRenderHint(QPainter::SmoothPixmapTransform);
	for(int row = 0; row < 2; row++)
		for(int i = 0; i < 5; i++)
		{
			const QImage panel = live::Paint(kinds[i], row ? fight : cruise, live::LookOf(-1, false));
			panel.save(QString("%1/%2-%3.png").arg(folder, kinds[i], row ? "damaged" : "cruise"));
			p.drawImage(QRect(20 + i * 520, 20 + row * 350, 500, 333), panel);
		}
	p.end();
	// Every console style: plain, and as holographic panels.
	const char* const styles[] = { "curved", "angular", "slab", "upright", "lcars", "stargate", "starwars", "holographic" };
	QImage looks(8 * 390 + 20, 4 * 290 + 20, QImage::Format_RGB32);
	looks.fill(QColor(70, 74, 80));
	p.begin(&looks);
	p.setRenderHint(QPainter::SmoothPixmapTransform);
	p.setPen(Qt::white);
	for(int i = 0; i < 8; i++)
		for(int row = 0; row < 4; row++)
		{
			p.drawText(20 + i * 390, 16 + row * 290, QString("%1%2").arg(styles[i], row > 1 ? " + holographic panels" : ""));
			p.drawImage(QRect(20 + i * 390, 22 + row * 290, 375, 250), live::Paint(row % 2 ? "status" : "nav", row % 2 ? fight : cruise,
					live::LookOf(i, row > 1)));
		}
	p.end();
	looks.save(folder + "/styles.png");
	const bool ok = sheet.save(folder + "/all.png");
	printf(ok ? "painted to %s\n" : "could not write to %s\n", qPrintable(folder));
	return ok ? 0 : 1;
}

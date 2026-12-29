// A ship's shape as lines, and the places of its systems and rooms: for the damage displays.
// Copied from the design piece by piece, so that no frame waits for it; the lines are then
// found in another thread.
#ifndef LIVE_BLUEPRINT_H
#define LIVE_BLUEPRINT_H

#include "displays.h"
#include "panel.h"
#include <QHash>
#include <QRunnable>
#include <QThreadPool>
#include <atomic>
#include <memory>

namespace live {

const int kMostEdges = 1500;

// The edges of a shape where it bends or ends, the longest first. 'points': three a triangle.
inline void FindEdges(const QVector<QVector3D>& points, Blueprint& b)
{
	struct Side { int a, b; QVector3D normal; int count; bool sharp; };
	QHash<quint64, int> known;
	QVector<QVector3D> corners;
	const auto corner = [&](const QVector3D& p) {		// The same within a third of an inch.
		const quint64 key = (quint64(qint64(std::floor(p.x() * 32 + .5)) & 0x1fffff) << 42) | (quint64(qint64(std::floor(p.y() * 32 + .5)) & 0x1fffff) << 21) |
				quint64(qint64(std::floor(p.z() * 32 + .5)) & 0x1fffff);
		auto k = known.constFind(key);
		if(k == known.constEnd())
		{
			corners << p;
			k = known.insert(key, corners.size() - 1);
		}
		return *k; };
	QHash<quint64, Side> sides;
	for(int i = 0; i + 2 < points.size(); i += 3)
	{
		const QVector3D n = QVector3D::crossProduct(points[i + 1] - points[i], points[i + 2] - points[i]).normalized();
		if(n.isNull())
			continue;
		const int at[3] = { corner(points[i]), corner(points[i + 1]), corner(points[i + 2]) };
		for(int k = 0; k < 3; k++)
		{
			const int from = qMin(at[k], at[(k + 1) % 3]), to = qMax(at[k], at[(k + 1) % 3]);
			if(from == to)
				continue;
			const quint64 key = quint64(from) << 32 | quint64(to);
			auto s = sides.find(key);
			if(s == sides.end())
				sides.insert(key, Side{ from, to, n, 1, false });
			else
			{
				++s->count;
				s->sharp = s->sharp || std::fabs(QVector3D::dotProduct(s->normal, n)) < .93f;		// 21 degrees.
			}
		}
	}
	QVector<QPair<float, Edge>> all;
	for(const Side& s : sides)
		if(s.sharp || s.count == 1)
			all << qMakePair((corners[s.a] - corners[s.b]).length(), Edge{ corners[s.a], corners[s.b] });
	std::sort(all.begin(), all.end(), [](const QPair<float, Edge>& a, const QPair<float, Edge>& c) { return a.first > c.first; });
	for(int i = 0; i < all.size() && i < kMostEdges; i++)
		b.edges << all[i].second;
}

class BlueprintMaker
{
public:
	// 'bays': the consoles that have a weapon bay or an FTL drive, with that system: its number is the
	// console's. A bay is shown at its emitter. Before the first Copy.
	void Bays(const QHash<quint16, quint32>& bays) { m_bays = bays; }

	// Goes on for about 'seconds'; the design is locked by the caller. True when there is no more to copy.
	bool Copy(const AuScParts& parts, const FaceListFns& fns, AuSysId (*systemOf)(const AuScParts*, unsigned short), AuPoint (*emitterOf)(const AuScParts*, quint16),
			double (*clock)(), double seconds)
	{
		if(!m_work)
		{
			m_work.reset(new Work);
			m_ids = parts.keys();
			std::sort(m_ids.begin(), m_ids.end());
			m_next = 0;
		}
		const double until = clock() + seconds;
		for(; m_next < m_ids.size(); m_next++)
		{
			if(clock() > until)
				return false;
			const quint16 id = m_ids[m_next];
			const AuScPart* p = parts.value(id);
			if(!p)
				continue;
			const AuScPart::PART_TYPE type = p->Type();
			const AuSysId system = systemOf(&parts, id);
			const bool shape = type == AuScPart::Part_Hull || type == AuScPart::Part_Turret || type == AuScPart::Part_LandingGear;
			const bool room = type == AuScPart::Part_RoomVoid;
			const quint32 key = KeyOf(system, type), bay = m_bays.value(id);
			if(!shape && !room && !key && !bay)
				continue;
			QVector3D low, high;
			bool any = false;
			alignas(AuScFaceList) char storage[sizeof(AuScFaceList)];
			fns.construct(storage);
			AuScFaceList& faces = *reinterpret_cast<AuScFaceList*>(storage);
			p->Faces(faces);
			for(const AuScFace* f : static_cast<const QList<AuScFace*>&>(faces))
			{
				const int count = int(f->VertexCount());
				QVector3D first, last;
				for(int i = 0; i < count; i++)
				{
					const AuPoint v(f->Vertex(i));
					const QVector3D q(float(v.x), float(v.y), float(v.z));
					low = any ? QVector3D(qMin(low.x(), q.x()), qMin(low.y(), q.y()), qMin(low.z(), q.z())) : q;
					high = any ? QVector3D(qMax(high.x(), q.x()), qMax(high.y(), q.y()), qMax(high.z(), q.z())) : q;
					any = true;
					if(shape && i >= 2)
						m_work->points << first << last << q;
					if(!i)
						first = q;
					last = q;
				}
			}
			fns.clear(storage);
			static_cast<QList<AuScFace*>&>(faces).~QList<AuScFace*>();
			if(!any)
				continue;
			Blueprint& b = *m_work->made;
			if(shape)
			{
				b.low = !m_shape ? low : QVector3D(qMin(low.x(), b.low.x()), qMin(low.y(), b.low.y()), qMin(low.z(), b.low.z()));
				b.high = m_shape ? QVector3D(qMax(high.x(), b.high.x()), qMax(high.y(), b.high.y()), qMax(high.z(), b.high.z())) : high;
				m_shape = true;
			}
			if(key && (!b.places.contains(key) || type == AuScPart::Part_PanelFTLDrive))
				b.places.insert(key, (low + high) / 2);
			if(bay >> 16 == SYS_Weapon + 1)
			{
				const AuPoint e = emitterOf(&parts, id);
				b.places.insert(bay, e.Length() > 0 ? QVector3D(float(e.x), float(e.y), float(e.z)) : (low + high) / 2);
			}
			else if(bay && !b.places.contains(bay))
				b.places.insert(bay, (low + high) / 2);
			if(key && key >> 16 == SYS_CommandAndControl + 1)
				b.stations.insert(key, StationName(type));
			if(room && !p->GroupName().isEmpty())
				b.rooms[p->GroupName()] << Box{ low, high };
		}
		return true;
	}

	// Once all is copied: the finished one, or none yet.
	std::shared_ptr<const Blueprint> Finished()
	{
		if(!m_started)
		{
			struct Finder : QRunnable
			{
				std::shared_ptr<Work> work;
				void run() override
				{
					FindEdges(work->points, *work->made);
					work->points.clear();
					work->done.store(true, std::memory_order_release);
				}
			};
			Finder* finder = new Finder;
			finder->work = m_work;
			m_started = true;
			QThreadPool::globalInstance()->start(finder);
			return std::shared_ptr<const Blueprint>();
		}
		return m_work->done.load(std::memory_order_acquire) ? m_work->made : std::shared_ptr<const Blueprint>();
	}

	static quint32 Key(int system, quint16 which) { return quint32(system + 1) << 16 | which; }

private:
	struct Work
	{
		QVector<QVector3D> points;
		std::shared_ptr<Blueprint> made = std::make_shared<Blueprint>();
		std::atomic<bool> done{ false };
	};

	// Systems of the whole ship are where their service panel is; 0: none.
	static quint32 KeyOf(const AuSysId& system, AuScPart::PART_TYPE type)
	{
		switch(type)
		{
		case AuScPart::Part_PanelLifeSupport: return Key(SYS_LifeSupport, 0);
		case AuScPart::Part_PanelManeuverDrive: return Key(SYS_ManeuverDrive, 0);
		case AuScPart::Part_PanelPowerPlant: return Key(SYS_PowerPlant, 0);
		case AuScPart::Part_PanelSensor: return Key(SYS_Sensor, 0);
		case AuScPart::Part_PanelShield: return Key(SYS_Shield, 0);
		case AuScPart::Part_PanelCapacitor: return Key(SYS_Capacitor, 0);
		case AuScPart::Part_BerthCapt: case AuScPart::Part_BerthCrew: case AuScPart::Part_BerthOfficer: case AuScPart::Part_BerthPassenger:
		case AuScPart::Part_BerthTroop: return 0;		// Part of the life support.
		default: return system.System() != SYS_Count && system.Which() ? Key(system.System(), system.Which()) : 0;
		}
	}

	static QString StationName(AuScPart::PART_TYPE type)
	{
		switch(type)
		{
		case AuScPart::Part_StationCommand: case AuScPart::Part_ConsoleCommand: return "COMMAND STATION";
		case AuScPart::Part_StationEngineer: case AuScPart::Part_ConsoleEngineer: return "ENGINEER STATION";
		case AuScPart::Part_StationFireControl: case AuScPart::Part_ConsoleFireControl: return "FIRE CONTROL";
		case AuScPart::Part_StationHelm: case AuScPart::Part_ConsoleHelm: return "HELM";
		case AuScPart::Part_StationMedic: case AuScPart::Part_ConsoleMedic: return "MEDICAL STATION";
		case AuScPart::Part_StationNavigator: case AuScPart::Part_ConsoleNavigator: return "NAVIGATION STATION";
		case AuScPart::Part_StationPowerRelay: case AuScPart::Part_ConsolePowerRelay: return "POWER RELAY";
		case AuScPart::Part_StationSensor: case AuScPart::Part_ConsoleSensor: return "SENSOR STATION";
		case AuScPart::Part_StationShield: case AuScPart::Part_ConsoleShield: return "SHIELD STATION";
		case AuScPart::Part_StationTransporter: case AuScPart::Part_ConsoleTransporter: return "TRANSPORTER";
		default: return "STATION";
		}
	}

	std::shared_ptr<Work> m_work;
	QList<quint16> m_ids;
	QHash<quint16, quint32> m_bays;
	int m_next = 0;
	bool m_shape = false, m_started = false;
};

} // namespace live
#endif

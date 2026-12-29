// Finds the live displays of a ship design: mesh parts marked by their group name
// (README.md has the marker). Compiled with the headers of the client's own source.
#ifndef LIVE_DISPLAYS_H
#define LIVE_DISPLAYS_H

#include "auscparts.h"
#include <QList>
#include <QRegularExpression>
#include <QStringList>
#include <algorithm>
#include <cmath>
#include <new>

namespace live {

const int kVersion = 1;

// In the order in which unmarked displays of older ships take them.
inline const QStringList& Kinds()
{
	static const QStringList kinds = { "nav", "ship", "tactical", "status", "ftl" };
	return kinds;
}

// Later ones, only by their marker.
inline const QStringList& MarkedKinds()
{
	static const QStringList kinds = { "damage" };
	return kinds;
}

// On buildings: the player's own pictures and videos (media.h).
inline const char* MediaKind() { return "media"; }

// A viewscreen: what is outside behind it, as if the ship were not there (viewscreen.h).
inline const char* ViewKind() { return "view"; }

// Holograms over a level plane, in place of a picture on it.
inline const QStringList& Holograms()
{
	static const QStringList kinds = { "navmap", "sensmap", "damagemap" };
	return kinds;
}

struct Display
{
	quint16 part = 0;
	QString name, kind;
	int version = 0;				// 0: an older ship's, without a marker.
	int style = -1;					// The designer's console style (Look in panel.h); -1: none given.
	bool holo = false;				// That style as holographic panels.
	AuPoint ll, lr, ur, ul;			// As its reader sees them, in the design's feet.
	AuPoint normal;					// Towards the reader.
	double width = 0, height = 0;
	double lift = 0;				// A hologram's middle over its plane, in feet; 0: standing right on it.
	QString problem;				// Why it is left alone; empty when it is usable.
};

// Not inline in the headers, so taken from the client by address.
struct FaceListFns
{
	void (*construct)(void*) = 0;	// _ZN12AuScFaceListC1Ev
	void (*clear)(void*) = 0;		// _ZN12AuScFaceList5ClearEv
};

// The rectangle around the unpainted triangles. Sets d.problem when they are not one.
inline void Measure(const AuScPart& part, const FaceListFns& fns, Display& d)
{
	QList<AuPoint> points;
	double area = 0, largest = 0;
	alignas(AuScFaceList) char storage[sizeof(AuScFaceList)];
	fns.construct(storage);
	AuScFaceList& faces = *reinterpret_cast<AuScFaceList*>(storage);
	part.Faces(faces);
	for(const AuScFace* f : static_cast<const QList<AuScFace*>&>(faces))
	{
		if(f->IsPainted() || f->VertexCount() != 3)
			continue;
		const AuPoint a(f->Vertex(0)), b(f->Vertex(1)), c(f->Vertex(2));
		const AuPoint n = (c - a).Cross(b - a);		// The game shows a triangle from its clockwise side.
		const double twice = std::sqrt(n.Dot(n));
		area += twice / 2;
		if(twice > largest)
		{
			largest = twice;
			d.normal = n * (1 / twice);
		}
		points << a << b << c;
	}
	fns.clear(storage);
	static_cast<QList<AuScFace*>&>(faces).~QList<AuScFace*>();
	if(!(largest > 1e-6))
	{
		d.problem = "no unpainted triangles";
		return;
	}
	const AuPoint z = std::fabs(d.normal.z) > .99 ? AuPoint(0, 1, 0) : AuPoint(0, 0, 1);
	AuPoint up = z - d.normal * z.Dot(d.normal);
	up = up * (1 / std::sqrt(up.Dot(up)));
	const AuPoint right = up.Cross(d.normal), o = points.first();
	double r0 = 0, r1 = 0, u0 = 0, u1 = 0;
	bool flat = true;
	for(const AuPoint& p : points)
	{
		const AuPoint q = p - o;
		r0 = std::min(r0, q.Dot(right));
		r1 = std::max(r1, q.Dot(right));
		u0 = std::min(u0, q.Dot(up));
		u1 = std::max(u1, q.Dot(up));
		flat = flat && std::fabs(q.Dot(d.normal)) < .02;
	}
	d.ll = o + right * r0 + up * u0;
	d.lr = o + right * r1 + up * u0;
	d.ur = o + right * r1 + up * u1;
	d.ul = o + right * r0 + up * u1;
	d.width = r1 - r0;
	d.height = u1 - u0;
	if(!flat)
		d.problem = "not in one plane";
	else if(std::fabs(area - d.width * d.height) > .02 * d.width * d.height)
		d.problem = "does not fill a rectangle";
}

inline QList<Display> Find(const AuScParts& parts, const FaceListFns& fns)
{
	static const QRegularExpression mark("#osd(\\d+)-([a-z]+)(?:-(\\d{1,2})(h?))?(?:-z(\\d{2,3}))?"), old("^Holo Display \\d+$");
	QList<quint16> ids(parts.keys());		// A hash: its own order means nothing.
	std::sort(ids.begin(), ids.end());
	QList<Display> found;
	int unmarked = 0;
	for(quint16 id : ids)
	{
		const AuScPart* p = parts.value(id);
		if(!p || (p->Type() != AuScPart::Part_Mesh && p->Type() != AuScPart::Part_Hull))
			continue;
		Display d;
		d.part = id;
		d.name = p->GroupName();
		const QRegularExpressionMatch m = mark.match(d.name);
		// A building's outside can only be hull; a ship's displays are meshes.
		if(p->Type() == AuScPart::Part_Hull && !(m.hasMatch() && m.captured(2) == MediaKind()))
			continue;
		if(m.hasMatch())
		{
			d.version = m.captured(1).toInt();
			d.kind = m.captured(2);
			if(!m.captured(3).isEmpty())
				d.style = m.captured(3).toInt();
			d.holo = !m.captured(4).isEmpty();
			d.lift = m.captured(5).toInt() / 10.;
			if(d.version != kVersion)
				d.problem = "a marker version this hook does not know";
			else if(!Kinds().contains(d.kind) && !MarkedKinds().contains(d.kind) && !Holograms().contains(d.kind) && d.kind != MediaKind() && d.kind != ViewKind())
				d.problem = "a kind this hook does not know";
		}
		else if(old.match(d.name).hasMatch())
			d.kind = Kinds().at(unmarked++ % Kinds().size());
		else
			continue;
		if(d.problem.isEmpty())
			Measure(*p, fns, d);
		if(d.problem.isEmpty() && Holograms().contains(d.kind) && d.normal.z < .99)
			d.problem = "a hologram's plane must be level and face up";
		found << d;
	}
	return found;
}

} // namespace live
#endif

// A road map for walking: which roads join, and the way along them from one building to
// another. Only geometry, nothing of the game, so that it can be tested alone and run
// outside the thread that draws. Feet, in the world's own coordinates.
//
// The game has a road map as well (AuRoadMap), but only its server fills it, and its search
// compares every road with every other one. What joins what follows the same rule here:
// an end of one within 10 m of the other's pavement.
#ifndef CIVILIAN_ROADS_H
#define CIVILIAN_ROADS_H

#include <algorithm>
#include <cmath>
#include <functional>
#include <queue>
#include <utility>
#include <vector>

namespace roads {

const double kJoinFeet = 32.8;		// The game's 10 m.
const double kCrossFeet = 6;		// Roads that cross this close, away from their ends.
const double kFarFeet = 400;		// A building without a road beside it takes the nearest one, up to here.

struct P
{
	double x, y, z;
	P operator+(const P& o) const { return { x + o.x, y + o.y, z + o.z }; }
	P operator-(const P& o) const { return { x - o.x, y - o.y, z - o.z }; }
	P operator*(double f) const { return { x * f, y * f, z * f }; }
	double Dot(const P& o) const { return x * o.x + y * o.y + z * o.z; }
	double Length() const { return std::sqrt(Dot(*this)); }
};

// 'kind': on the ground, or a deck or tube of its own height. 'aShut', 'bShut': this end goes nowhere, see Cut.
enum { OnGround, Bridge, Tunnel };
struct Road
{
	P a, b;
	double width;
	int kind;
	bool aShut, bShut;
	Road() : a(), b(), width(0), kind(OnGround), aShut(false), bShut(false) {}
	Road(const P& a, const P& b, double width, int kind = OnGround) : a(a), b(b), width(width), kind(kind), aShut(false), bShut(false) {}
};
struct Site { unsigned int id; P at; double radius; int kind, residents, workers; };

// How far along a-b (0 to 1) is nearest to p.
inline double Along(const P& a, const P& b, const P& p)
{
	const P d = b - a;
	const double l = d.Dot(d);
	return l > 0 ? std::min(1., std::max(0., (p - a).Dot(d) / l)) : 0;
}

inline P At(const Road& r, double t) { return r.a + (r.b - r.a) * t; }

// Nobody gets past 'at': the road there becomes two, with ends that don't join.
inline bool Cut(std::vector<Road>& roads, const P& at, const P& up)
{
	const double kGapFeet = 6;
	int best = -1;
	double nearest = 1e9, where = 0;
	for(size_t i = 0; i < roads.size(); i++)
	{
		const double t = Along(roads[i].a, roads[i].b, at);
		const P off = At(roads[i], t) - at;
		const double high = off.Dot(up), aside = (off - up * high).Length();
		if(std::fabs(high) < 25 && aside < roads[i].width / 2 + 4 && aside < nearest)
		{
			nearest = aside;
			best = int(i);
			where = t;
		}
	}
	if(best < 0)
		return false;
	const Road r = roads[best];
	const double feet = (r.b - r.a).Length(), gap = feet > 0 ? kGapFeet / feet : 1;
	std::vector<Road> left;
	const double kScrapFeet = 40;		// What is left between two places that are shut is of no use.
	if(where - gap > 0 && !(r.aShut && where * feet < kScrapFeet))
	{
		left.push_back(r);
		left.back().b = At(r, where - gap);
		left.back().bShut = true;
	}
	if(where + gap < 1 && !(r.bShut && (1 - where) * feet < kScrapFeet))
	{
		left.push_back(r);
		left.back().a = At(r, where + gap);
		left.back().aShut = true;
	}
	roads.erase(roads.begin() + best);
	roads.insert(roads.end(), left.begin(), left.end());
	return true;
}

class Map
{
	struct Join { int road; double t; };
	struct Link { Join a, b; double feet; };
	struct Edge { int to; double feet; };
	struct Node { P at; int road; double t; int group; std::vector<Edge> edges; };

	std::vector<std::vector<int> > m_Doors;		// Per building: its nodes.
	std::vector<Node> m_Nodes;
	std::vector<bool> m_Beside;					// Per building: a road is beside it.
	std::vector<double> m_GroupFeet;			// Of road.
	std::vector<double> m_Widths;				// Per road.

	static void TryEnd(const std::vector<Road>& roads, int i, double t, int j, double reach, std::vector<Link>& links)
	{
		if(t < .5 ? roads[i].aShut : roads[i].bShut)
			return;
		const P end = At(roads[i], t);
		const double u = Along(roads[j].a, roads[j].b, end), feet = (At(roads[j], u) - end).Length();
		if(feet <= reach)
			links.push_back({ { i, t }, { j, u }, feet });
	}

	// Where two roads come nearest to each other between their ends.
	static bool Cross(const Road& r, const Road& s, double& t, double& u)
	{
		const P d = r.b - r.a, e = s.b - s.a, w = r.a - s.a;
		const double a = d.Dot(d), b = d.Dot(e), c = e.Dot(e), f = d.Dot(w), g = e.Dot(w), det = a * c - b * b;
		if(det < 1e-6 * a * c || a <= 0 || c <= 0)
			return false;
		t = (b * g - c * f) / det;
		u = (a * g - b * f) / det;
		return t > 0 && t < 1 && u > 0 && u < 1 && (At(r, t) - At(s, u)).Length() <= kCrossFeet;
	}

public:
	Map(const std::vector<Road>& roads, const std::vector<Site>& sites)
	{
		const int n = int(roads.size());
		std::vector<Link> links;
		for(const Road& r : roads)
			m_Widths.push_back(r.width);
		std::vector<P> middle(n);
		std::vector<double> half(n);
		for(int i = 0; i < n; i++)
		{
			middle[i] = At(roads[i], .5);
			half[i] = (roads[i].b - roads[i].a).Length() / 2;
		}
		for(int i = 0; i < n; i++)
			for(int j = i + 1; j < n; j++)
			{
				const double reach = (roads[i].width + roads[j].width) / 2 + kJoinFeet, far = half[i] + half[j] + reach;
				const P d = middle[i] - middle[j];
				if(d.Dot(d) > far * far)
					continue;
				const size_t before = links.size();
				TryEnd(roads, i, 0, j, reach, links);
				TryEnd(roads, i, 1, j, reach, links);
				TryEnd(roads, j, 0, i, reach, links);
				TryEnd(roads, j, 1, i, reach, links);
				double t, u;
				if(links.size() == before && Cross(roads[i], roads[j], t, u))
					links.push_back({ { i, t }, { j, u }, (At(roads[i], t) - At(roads[j], u)).Length() });
			}

		// Buildings: every road beside it, or else the nearest one.
		std::vector<std::vector<Join> > doors(sites.size());
		m_Beside.assign(sites.size(), false);
		for(size_t s = 0; s < sites.size(); s++)
		{
			std::vector<std::pair<double, Join> > found;
			for(int i = 0; i < n; i++)
			{
				const double t = Along(roads[i].a, roads[i].b, sites[s].at);
				found.push_back({ (At(roads[i], t) - sites[s].at).Length() - sites[s].radius - roads[i].width / 2, { i, t } });
			}
			std::sort(found.begin(), found.end(), [](const std::pair<double, Join>& a, const std::pair<double, Join>& b) { return a.first < b.first; });
			for(size_t k = 0; k < found.size() && k < 4; k++)
				if(found[k].first <= (k ? kJoinFeet : kFarFeet))
					doors[s].push_back(found[k].second);
			m_Beside[s] = !found.empty() && found[0].first <= kJoinFeet;
		}

		// A node at every place on a road where something joins, and at its ends.
		std::vector<std::vector<double> > places(n, std::vector<double>{ 0, 1 });
		for(const Link& l : links)
		{
			places[l.a.road].push_back(l.a.t);
			places[l.b.road].push_back(l.b.t);
		}
		for(const std::vector<Join>& d : doors)
			for(const Join& j : d)
				places[j.road].push_back(j.t);
		std::vector<int> first(n + 1);
		for(int i = 0; i < n; i++)
		{
			std::vector<double>& p = places[i];
			std::sort(p.begin(), p.end());
			p.erase(std::unique(p.begin(), p.end()), p.end());
			first[i] = int(m_Nodes.size());
			for(size_t k = 0; k < p.size(); k++)
			{
				m_Nodes.push_back({ At(roads[i], p[k]), i, p[k], -1, {} });
				if(k)
					Connect(int(m_Nodes.size()) - 2, int(m_Nodes.size()) - 1);
			}
		}
		const auto node = [&](const Join& j) {
			const std::vector<double>& p = places[j.road];
			return first[j.road] + int(std::lower_bound(p.begin(), p.end(), j.t) - p.begin()); };
		for(const Link& l : links)
			Connect(node(l.a), node(l.b));
		for(const std::vector<Join>& d : doors)
		{
			m_Doors.push_back({});
			for(const Join& j : d)
				m_Doors.back().push_back(node(j));
		}

		// What hangs together.
		for(size_t i = 0; i < m_Nodes.size(); i++)
		{
			if(m_Nodes[i].group >= 0)
				continue;
			const int group = int(m_GroupFeet.size());
			double feet = 0;
			std::vector<int> open(1, int(i));
			m_Nodes[i].group = group;
			while(!open.empty())
			{
				const int at = open.back();
				open.pop_back();
				for(const Edge& e : m_Nodes[at].edges)
				{
					if(m_Nodes[e.to].road == m_Nodes[at].road)
						feet += e.feet / 2;			// From both its ends.
					if(m_Nodes[e.to].group < 0)
					{
						m_Nodes[e.to].group = group;
						open.push_back(e.to);
					}
				}
			}
			m_GroupFeet.push_back(feet);
		}
	}

	int Groups() const { return int(m_GroupFeet.size()); }
	double GroupFeet(int group) const { return m_GroupFeet[group]; }
	int Nodes() const { return int(m_Nodes.size()); }
	bool Beside(int site) const { return m_Beside[site]; }
	bool HasRoad(int site) const { return !m_Doors[site].empty(); }
	int Group(int site) const { return HasRoad(site) ? m_Nodes[m_Doors[site][0]].group : -1; }

	// From one building to another: the places on the road in between, without the buildings.
	// 'widths', if any: of the road at each of them.
	bool Route(int from, int to, std::vector<P>& points, double& feet, std::vector<double>* widths = 0) const
	{
		points.clear();
		if(widths)
			widths->clear();
		feet = 0;
		std::vector<double> cost(m_Nodes.size(), -1);
		std::vector<int> before(m_Nodes.size(), -1);
		std::vector<bool> done(m_Nodes.size(), false), goal(m_Nodes.size(), false);
		for(int d : m_Doors[to])
			goal[d] = true;
		typedef std::pair<double, int> Open;
		std::priority_queue<Open, std::vector<Open>, std::greater<Open> > open;
		for(int d : m_Doors[from])
		{
			cost[d] = 0;
			open.push(Open(0, d));
		}
		while(!open.empty())
		{
			const int at = open.top().second;
			open.pop();
			if(done[at])
				continue;
			done[at] = true;
			if(goal[at])
			{
				feet = cost[at];
				for(int i = at; i >= 0; i = before[i])
				{
					points.push_back(m_Nodes[i].at);
					if(widths)
						widths->push_back(m_Widths[m_Nodes[i].road]);
				}
				std::reverse(points.begin(), points.end());
				if(widths)
					std::reverse(widths->begin(), widths->end());
				return true;
			}
			for(const Edge& e : m_Nodes[at].edges)
			{
				const double c = cost[at] + e.feet;
				if(cost[e.to] < 0 || c < cost[e.to])
				{
					cost[e.to] = c;
					before[e.to] = at;
					open.push(Open(c, e.to));
				}
			}
		}
		return false;
	}

private:
	void Connect(int a, int b)
	{
		if(a == b)
			return;
		const double feet = (m_Nodes[a].at - m_Nodes[b].at).Length();
		m_Nodes[a].edges.push_back({ b, feet });
		m_Nodes[b].edges.push_back({ a, feet });
	}
};

// ---------------------------------------------------------------- the walk along it

const double kEdgeFeet = 5;			// Between a walker and the edge of the road.
const double kSideFeet = 22;		// At most, from the middle of the road: some are squares.
struct Lane
{
	double share, edge, most, bend;	// Off the middle: this part of the width less 'edge', at most 'most'. 'bend' as kBendFeet.
};
const double kBendFeet = 7;			// A corner is rounded from this far before it to this far after it.
const double kStraightFeet = 3;		// Bends of the road smaller than this are walked straight...
const double kLevelFeet = .4;		// ...unless its height differs by more than this.

inline P Unit(const P& p) { const double l = p.Length(); return l > 0 ? p * (1 / l) : p; }
inline P Cross(const P& a, const P& b) { return { a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x }; }

// From door to door: a line on the right side of the road, with round corners.
class Walk
{
	std::vector<P> m_Line;
	std::vector<double> m_At;		// How far along each point is.
	double m_From = 0, m_To = 0;	// Where the road begins and ends.

	static P Flat(const P& p, const P& up) { return p - up * p.Dot(up); }

	static void Simplify(const std::vector<P>& p, const std::vector<double>& w, int a, int b, const P& up, std::vector<bool>& keep)
	{
		int worst = -1;
		double most = 1;
		for(int i = a + 1; i < b; i++)
		{
			const P off = p[i] - (p[a] + (p[b] - p[a]) * Along(p[a], p[b], p[i]));
			const double by = std::max(Flat(off, up).Length() / kStraightFeet, std::fabs(off.Dot(up)) / kLevelFeet);
			if(by > most)
			{
				most = by;
				worst = i;
			}
		}
		if(worst < 0)
			return;
		keep[worst] = true;
		Simplify(p, w, a, worst, up, keep);
		Simplify(p, w, worst, b, up, keep);
	}

public:
	// 'points' and 'widths' as Map::Route gives them.
	Walk(const std::vector<P>& points, const std::vector<double>& widths, const P& door, const P& goal, const P& up,
			const Lane& lane = Lane{ .5, kEdgeFeet, kSideFeet, kBendFeet })
	{
		std::vector<P> p;
		std::vector<double> w;
		if(!points.empty())
		{
			std::vector<bool> keep(points.size(), false);
			keep.front() = keep.back() = true;
			Simplify(points, widths, 0, int(points.size()) - 1, up, keep);
			for(size_t i = 0; i < points.size(); i++)
				if(keep[i] && (p.empty() || Flat(points[i] - p.back(), up).Length() > .5))
				{
					p.push_back(points[i]);
					w.push_back(widths[i]);
				}
		}
		// Each part of the road moved to its right side, and joined where the moved ones meet.
		std::vector<P> side;
		const auto right = [&](size_t i) { return Unit(Cross(Flat(p[i + 1] - p[i], up), up)); };
		const auto off = [&](size_t i) { return std::min(lane.most, std::max(0., std::min(w[i], w[i + 1]) * lane.share - lane.edge)); };
		if(p.size() == 1)
			side.push_back(p[0]);
		for(size_t i = 0; p.size() > 1 && i < p.size(); i++)
		{
			if(!i || i + 1 == p.size())
			{
				const size_t leg = i ? i - 1 : 0;
				side.push_back(p[i] + right(leg) * off(leg));
				continue;
			}
			const P m = right(i - 1), n = right(i);
			const double a = off(i - 1), b = off(i), c = m.Dot(n), det = 1 - c * c;
			if(c < -.7 || det < .02)		// Back again, or straight on.
			{
				side.push_back(p[i] + m * a);
				if(c < 0 || std::fabs(a - b) > .5)
					side.push_back(p[i] + n * b);
				continue;
			}
			P d = m * ((a - b * c) / det) + n * ((b - a * c) / det);
			const double far = 1.6 * std::max(a, b);
			if(d.Length() > far)
				d = d * (far / d.Length());
			side.push_back(p[i] + d);
		}
		std::vector<P> line(1, door);
		for(const P& s : side)
			if((s - line.back()).Length() > 1)
				line.push_back(s);
		if((goal - line.back()).Length() > 1 || line.size() == 1)
			line.push_back(goal);

		// Round corners.
		for(size_t i = 0; i < line.size(); i++)
		{
			if(!i || i + 1 == line.size())
			{
				Add(line[i]);
				continue;
			}
			const P in = line[i] - line[i - 1], out = line[i + 1] - line[i];
			const P a = line[i] - in * std::min(.45, lane.bend / in.Length()), b = line[i] + out * std::min(.45, lane.bend / out.Length());
			for(int k = 0; k <= 6; k++)
			{
				const double t = k / 6.;
				Add(a * ((1 - t) * (1 - t)) + line[i] * (2 * t * (1 - t)) + b * (t * t));
			}
			if(i == 1)
				m_From = m_At.back();
			if(i + 2 == line.size())
				m_To = m_At[m_At.size() - std::min<size_t>(7, m_At.size())];
		}
	}

	// Along these points, of which 'from' to 'to' are on the road.
	Walk(const std::vector<P>& line, size_t from, size_t to)
	{
		for(size_t i = 0; i < line.size(); i++)
		{
			Add(line[i]);
			if(i == from)
				m_From = m_At.back();
			if(i == to)
				m_To = m_At.back();
		}
	}

	double Feet() const { return m_At.back(); }
	double RoadFrom() const { return m_From; }
	double RoadTo() const { return m_To; }
	const std::vector<P>& Line() const { return m_Line; }

	P Place(double feet) const
	{
		if(feet <= 0)
			return m_Line.front();
		if(feet >= Feet())
			return m_Line.back();
		const size_t i = std::upper_bound(m_At.begin(), m_At.end(), feet) - m_At.begin();
		return m_Line[i - 1] + (m_Line[i] - m_Line[i - 1]) * ((feet - m_At[i - 1]) / (m_At[i] - m_At[i - 1]));
	}

	// Which way a walker looks there: smooth, also in a corner.
	P Heading(double feet) const { return Unit(Place(std::min(feet + 2, Feet())) - Place(std::max(feet - 2, 0.))); }

private:
	void Add(const P& p)
	{
		const double by = m_Line.empty() ? 0 : (p - m_Line.back()).Length();
		if(!m_Line.empty() && by < .01)
			return;
		m_At.push_back(m_Line.empty() ? 0 : m_At.back() + by);
		m_Line.push_back(p);
	}
};

// ------------------------------------------------------------ past what stands there

enum State { Unknown, Clear, Solid };
typedef std::function<State(const P&)> Look;

// How something goes along a walk: every kEveryFeet a place, some steps to the left of the line where that is needed.
struct Mover
{
	double step;		// Feet to the left, at most one more or less from place to place.
	int left, right;	// So many steps at most.
	double half;		// Feet at both sides that have to be free as well.
};
const double kEveryFeet = 4;
const Mover kWalker = { 4, 11, 1, 0 }, kDriver = { 2, 10, 2, 3 };

struct Bent
{
	enum Result { Ask, Good, Shut } result;
	std::vector<P> ask;			// Ask: places it has to know of first.
	P stuck;					// Shut: where there is no way past.
	std::vector<P> line;		// Good: the new line, for a Walk.
	size_t from, to;			// Of it, on the road.
	double before, after;		// Feet of the old walk that are left out at its ends, for a wall.
};

// Called again with more known, until it's good or shut. What isn't known counts as free, and is asked for.
inline Bent Bend(const Walk& w, const P& up, const Mover& m, const Look& look)
{
	Bent b;
	b.from = b.to = 0;
	b.before = b.after = 0;
	b.stuck = w.Place(0);
	if(w.Feet() < kEveryFeet)
	{
		b.result = Bent::Shut;
		return b;
	}
	const int n = std::max(2, int(w.Feet() / kEveryFeet) + 1), ways = m.left + m.right + 1;
	const double every = w.Feet() / (n - 1);
	std::vector<P> at(n), side(n);
	for(int i = 0; i < n; i++)
	{
		at[i] = w.Place(i * every);
		side[i] = Unit(Cross(up, w.Heading(i * every)));
	}
	const auto place = [&](int i, int k) { return at[i] + side[i] * ((k - m.right) * m.step); };
	const auto state = [&](int i, int k, bool ask) {
		State all = Clear;
		for(int s = m.half > 0 ? -1 : 0; s <= (m.half > 0 ? 1 : 0); s++)
		{
			const P p = place(i, k) + side[i] * (s * m.half);
			const State one = look(p);
			if(one == Solid)
				return Solid;
			if(one == Unknown)
			{
				all = Unknown;
				if(ask)
					b.ask.push_back(p);
			}
		}
		return all; };

	// Between road and door only straight on: up to the wall, if there is one.
	int first = std::min(n - 1, int(std::ceil(w.RoadFrom() / every))), last = std::max(first, std::min(n - 1, int(w.RoadTo() / every)));
	const int road = first, end = last;
	for(int i = first - 1; i >= 0; i--)
	{
		const State s = state(i, m.right, true);
		if(s == Unknown)
			break;
		if(s == Solid)
			break;
		first = i;
	}
	for(int i = last + 1; i < n; i++)
	{
		const State s = state(i, m.right, true);
		if(s != Clear)
			break;
		last = i;
	}
	if(!b.ask.empty())
	{
		b.result = Bent::Ask;
		return b;
	}

	// The cheapest line past what is solid: near the walk, and with few turns.
	const double none = 1e18;
	std::vector<std::vector<double> > cost(last - first + 1, std::vector<double>(ways, none));
	std::vector<std::vector<int> > came(last - first + 1, std::vector<int>(ways, -1));
	for(int i = first; i <= last; i++)
	{
		bool any = false;
		for(int k = 0; k < ways; k++)
		{
			const bool door = i < road || i > end;
			if((door && k != m.right) || state(i, k, false) == Solid)
				continue;
			double best = i == first ? 0 : none;
			int from = -1;
			for(int j = std::max(0, k - 1); i > first && j <= std::min(ways - 1, k + 1); j++)
			{
				const double c = cost[i - first - 1][j] + (j != k ? 1.5 : 0);
				if(c < best)
				{
					best = c;
					from = j;
				}
			}
			if(best >= none)
				continue;
			cost[i - first][k] = best + std::abs(k - m.right) * .3;
			came[i - first][k] = from;
			any = true;
		}
		if(!any)
		{
			b.result = Bent::Shut;
			b.stuck = at[i];
			return b;
		}
	}
	std::vector<int> steps(last - first + 1);
	int k = int(std::min_element(cost.back().begin(), cost.back().end()) - cost.back().begin());
	for(int i = last; i >= first; i--)
	{
		steps[i - first] = k;
		state(i, k, true);
		k = came[i - first][k];
	}
	if(!b.ask.empty())
	{
		b.result = Bent::Ask;
		return b;
	}
	for(int i = first; i <= last; i++)
	{
		if(i == road)
			b.from = b.line.size();
		if(i == end)
			b.to = b.line.size();
		b.line.push_back(place(i, steps[i - first]));
	}
	b.before = first * every;
	b.after = (n - 1 - last) * every;
	b.result = b.line.size() > 1 ? Bent::Good : Bent::Shut;
	b.stuck = at[first];
	return b;
}

} // namespace roads
#endif

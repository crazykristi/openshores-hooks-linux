// Tests roads.h alone:  g++ -std=gnu++11 -O2 roadstest.cpp -o /tmp/roadstest && /tmp/roadstest [roads.txt [walks.txt]]
#include "roads.h"
#include <chrono>
#include <cstdio>
#include <cstdlib>
using namespace roads;

static int bad = 0;
static void Check(bool ok, const char* what) { printf("%s %s\n", ok ? "ok  " : "BAD ", what); bad += !ok; }
static bool Near(double a, double b, double by = .5) { return std::fabs(a - b) <= by; }
static Site At(double x, double y, double z = 0) { return { 1, { x, y, z }, 30, 20, 4, 0 }; }

int main(int argc, char** argv)
{
	std::vector<P> way;
	double feet;
	{
		// A T: the side road starts beside the middle of the main one. A walker turns there, not at the main road's end.
		const Map m({ { { 0, 0, 0 }, { 1000, 0, 0 }, 40 }, { { 500, 45, 0 }, { 500, 600, 0 }, 30 } }, { At(100, 50), At(550, 500) });
		Check(m.Groups() == 1, "a T is one network");
		Check(m.Route(0, 1, way, feet) && Near(feet, 900) && way.size() == 4, "the way turns at the junction");
		Check(m.Route(1, 0, way, feet) && Near(feet, 900) && Near(way.back().x, 100), "and the same back");
		Check(m.Beside(0) && m.Beside(1), "both buildings are beside a road");
	}
	{
		// Two roads that cross between their ends; then the same with one 25 ft higher, a bridge.
		const Road flat = { { -500, 0, 0 }, { 500, 0, 0 }, 30 };
		const std::vector<Site> two = { At(-400, 40), At(40, 400) };
		Check(Map({ flat, { { 0, -500, 0 }, { 0, 500, 0 }, 30 } }, two).Route(0, 1, way, feet) && Near(feet, 800), "a crossing is a junction");
		Check(!Map({ flat, { { 0, -500, 25 }, { 0, 500, 25 }, 30 } }, two).Route(0, 1, way, feet), "a bridge over it is not");
	}
	{
		const Map m({ { { 0, 0, 0 }, { 300, 0, 0 }, 30 }, { { 370, 0, 0 }, { 800, 0, 0 }, 30 } }, { At(50, 40), At(700, 40), At(700, 300), At(700, 900) });
		Check(m.Groups() == 2 && !m.Route(0, 1, way, feet), "a gap of 70 ft parts two networks");
		Check(!m.Beside(2) && m.HasRoad(2) && m.Route(1, 2, way, feet), "a building off the road takes the nearest");
		Check(!m.HasRoad(3) && !m.Route(1, 3, way, feet), "one too far away has no road");
		Check(Near(m.GroupFeet(0), 300) && Near(m.GroupFeet(1), 430), "the length of each network");
	}
	{
		const Map m({}, { At(0, 0), At(9, 9) });
		Check(m.Groups() == 0 && !m.Route(0, 1, way, feet), "no roads at all");
		const Map n({ { { 5, 5, 0 }, { 5, 5, 0 }, 20 } }, { At(0, 0), At(9, 9) });
		Check(n.Route(0, 1, way, feet) && feet == 0, "a road without length");
	}
	{
		// A grid of 40 x 40 streets in pieces: ways as long as the blocks say, and the time it takes.
		std::vector<Road> r;
		std::vector<Site> s;
		for(int i = 0; i < 40; i++)
			for(int k = 0; k < 39; k++)
			{
				r.push_back({ { i * 200., k * 200., 0 }, { i * 200., k * 200. + 200, 0 }, 30 });
				r.push_back({ { k * 200., i * 200., 0 }, { k * 200. + 200, i * 200., 0 }, 30 });
			}
		srand(3);
		for(int i = 0; i < 300; i++)
			s.push_back(At(rand() % 39 * 200 + 100, rand() % 39 * 200 + 50));
		const auto t0 = std::chrono::steady_clock::now();
		const Map m(r, s);
		const auto t1 = std::chrono::steady_clock::now();
		bool right = m.Groups() == 1;
		for(int i = 0; i + 1 < 300; i++)
		{
			const P d = s[i].at - s[i + 1].at;
			const double blocks = std::fabs(d.x) + std::fabs(d.y);
			right = right && m.Route(i, i + 1, way, feet) && feet <= blocks + 201 && feet >= blocks - 201;
		}
		const auto t2 = std::chrono::steady_clock::now();
		Check(right, "299 ways through a grid of 3120 roads");
		printf("     map %.0f ms, %.2f ms a way, %d nodes\n", std::chrono::duration<double>(t1 - t0).count() * 1e3,
				std::chrono::duration<double>(t2 - t1).count() * 1e3 / 299, m.Nodes());
	}
	const P up = { 0, 0, 1 };
	{
		// Along a street and to the left at a T: on the right side, with a round corner.
		const Map m({ { { 0, 0, 0 }, { 1000, 0, 0 }, 40 }, { { 500, 45, 0 }, { 500, 600, 0 }, 30 } }, { At(100, 50), At(550, 500) });
		std::vector<double> widths;
		m.Route(0, 1, way, feet, &widths);
		const Walk w(way, widths, { 100, 40, 0 }, { 540, 500, 0 }, up);
		bool right = widths.size() == way.size();
		double turn = 0;
		for(double s = w.RoadFrom(); s < w.RoadTo(); s += .5)
		{
			const P p = w.Place(s), h = w.Heading(s), n = w.Heading(s + .5);
			turn = std::max(turn, std::acos(std::min(1., h.Dot(n))));
			if(p.x > 130 && p.x < 480)
				right = right && Near(p.y, -15) && Near(h.x, 1, .01);
			if(p.y > 80 && p.y < 470)
				right = right && Near(p.x, 510) && Near(h.y, 1, .01);
		}
		Check(right, "a walk on the right side of both streets");
		Check(turn < .3, "without a sudden turn");
		Check(Near((w.Place(0) - P{ 100, 40, 0 }).Length(), 0) && Near((w.Place(1e9) - P{ 540, 500, 0 }).Length(), 0), "from door to door");
		const Walk none({}, {}, { 0, 0, 0 }, { 50, 0, 0 }, up), still({}, {}, { 0, 0, 0 }, { 0, 0, 0 }, up);
		Check(Near(none.Feet(), 50) && still.Feet() == 0 && still.Place(3).x == 0, "a walk without a road, and one of nothing");
	}
	{
		// Past what stands in the way. 'solid' answers for squares of 4 ft, as the hook does.
		int asked = 0;
		const auto bend = [&](const Walk& w, const Mover& m, const std::function<bool(double, double)>& solid) {
			std::vector<std::pair<long, bool> > known;
			const auto key = [](const P& p) { return long(std::floor(p.x / 4)) * 100000 + long(std::floor(p.y / 4)); };
			const Look look = [&](const P& p) {
				for(const std::pair<long, bool>& k : known)
					if(k.first == key(p))
						return k.second ? Solid : Clear;
				return Unknown; };
			for(int i = 0; i < 500; i++)
			{
				const Bent b = Bend(w, up, m, look);
				if(b.result != Bent::Ask)
					return b;
				for(const P& p : b.ask)
					if(look(p) == Unknown)
					{
						asked++;
						known.push_back({ key(p), solid(std::floor(p.x / 4) * 4 + 2, std::floor(p.y / 4) * 4 + 2) });
					}
			}
			Check(false, "it never ends");
			return Bend(w, up, m, look); };
		const Walk w({ { 0, 0, 0 }, { 400, 0, 0 } }, { 52, 52 }, { 0, -80, 0 }, { 400, -80, 0 }, up);
		const auto touches = [&](const Bent& b, const std::function<bool(double, double)>& solid) {
			const Walk n(b.line, b.from, b.to);
			for(double s = 0; s < n.Feet(); s += .5)
				if(solid(n.Place(s).x, n.Place(s).y))
					return true;
			return false; };
		for(const Mover& m : { kWalker, kDriver })
		{
			Bent b = bend(w, m, [](double, double) { return false; });
			const Walk same(b.line, b.from, b.to);
			Check(b.result == Bent::Good && Near(same.Feet(), w.Feet(), 6) && Near(same.RoadFrom(), w.RoadFrom(), 6) && Near(same.RoadTo(), w.RoadTo(), 6) &&
					b.before == 0 && b.after == 0, "nothing in the way: the walk stays as it is");
			const auto pillar = [](double x, double y) { return std::hypot(x - 200, y + 21) < 7; };
			b = bend(w, m, pillar);
			Check(b.result == Bent::Good && !touches(b, pillar), "around a pillar");
			const auto wall = [](double x, double y) { return std::fabs(x - 200) < 3 && y > -300; };
			b = bend(w, m, wall);
			Check(b.result == Bent::Shut && Near(b.stuck.x, 200, 9), "a wall across the road: no way");
			const auto house = [](double, double y) { return y < -60; };
			b = bend(w, m, house);
			Check(b.result == Bent::Good && !touches(b, house) && b.before > 15 && b.after > 15, "from the wall of a building, not from inside");
		}
		printf("     %d places asked for\n", asked);

		Check(Bend(Walk({ { 5, 5, 0 } }, { 40 }, { 5, 5, 0 }, { 5, 5, 0 }, up), up, kDriver, [](const P&) { return Clear; }).result == Bent::Shut, "a walk to the same place is none");
		// A block: one side is shut, so the way goes round the other. And both shut: none.
		std::vector<Road> block = { { { 0, 0, 0 }, { 600, 0, 0 }, 40 }, { { 600, 0, 0 }, { 600, 600, 0 }, 40 }, { { 0, 0, 0 }, { 0, 600, 0 }, 40 },
				{ { 0, 600, 0 }, { 600, 600, 0 }, 40 } };
		const std::vector<Site> ends = { At(100, -50), At(650, 60) };
		Map(block, ends).Route(0, 1, way, feet);
		const double direct = feet;
		const bool cut = Cut(block, { 300, -12, 8 }, up);
		const bool round = Map(block, ends).Route(0, 1, way, feet);
		Check(cut && block.size() == 5 && direct < 700 && round && feet > 1500, "the way goes round a road that is shut");
		Cut(block, { 300, 600, 0 }, up);
		Check(!Map(block, ends).Route(0, 1, way, feet) && !Cut(block, { 300, 300, 0 }, up), "and there is none when both are");
	}
	if(FILE* f = argc > 1 ? fopen(argv[1], "r") : 0)
	{
		// A city as the hook saved it (roads.txt): every home to three others, all of it walked.
		std::vector<Road> r;
		std::vector<Site> s;
		std::vector<int> homes, others;
		char line[1 << 16];
		while(fgets(line, sizeof line, f))
		{
			Road a;
			Site b;
			int group;
			if(sscanf(line, "road %lf %lf %lf %lf %lf %lf %lf", &a.width, &a.a.x, &a.a.y, &a.a.z, &a.b.x, &a.b.y, &a.b.z) == 7)
				r.push_back(a);
			else if(sscanf(line, "building %u %d %d %d %lf %d %lf %lf %lf", &b.id, &b.kind, &b.residents, &b.workers, &b.radius, &group, &b.at.x, &b.at.y, &b.at.z) == 9)
			{
				(b.residents ? homes : others).push_back(int(s.size()));
				s.push_back(b);
			}
		}
		fclose(f);
		const Map m(r, s);
		std::vector<double> widths;
		int walks = 0, off = 0, places = 0, sharp = 0, steep = 0;
		double longer = 0, shorter = 9, took = 0;
		for(size_t i = 0; i < homes.size(); i++)
			for(int k = 0; k < 3 && !others.empty(); k++)
			{
				const int a = homes[i], b = others[(i * 7 + k * 31) % others.size()];
				if(!m.Route(a, b, way, feet, &widths))
					continue;
				const auto t0 = std::chrono::steady_clock::now();
				const Walk w(way, widths, s[a].at, s[b].at, up);
				took += std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
				walks++;
				if(feet > 200)
				{
					longer = std::max(longer, (w.RoadTo() - w.RoadFrom()) / feet);
					shorter = std::min(shorter, (w.RoadTo() - w.RoadFrom()) / feet);
				}
				for(double at = w.RoadFrom(); at < w.RoadTo(); at += 1)
				{
					const P p = w.Place(at), q = w.Place(at + 1);
					double best = 1e9;
					for(const Road& road : r)
					{
						const P d = roads::At(road, Along(road.a, road.b, p)) - p;
						best = std::min(best, std::sqrt(d.x * d.x + d.y * d.y) - road.width / 2);
					}
					places++;
					off += best > 1;
					steep += std::fabs(p.z - q.z) > .8;
					sharp += w.Heading(at).Dot(w.Heading(at + 1)) < .5;
				}
			}
		printf("     %d walks through the city, %d ft in all: %.1f %% beside the road, %d sudden turns, %d steep places;\n"
				"     %.2f to %.2f times the way along the middle; %.3f ms each\n", walks, places, 100. * off / std::max(1, places), sharp, steep, shorter, longer,
				took * 1000 / std::max(1, walks));
		if(argc > 2)
			if(FILE* o = fopen(argv[2], "w"))
			{
				for(size_t i = 0; i < homes.size() && i < 25; i++)
					if(!others.empty() && m.Route(homes[i], others[i * 7 % others.size()], way, feet, &widths))
					{
						const Walk w(way, widths, s[homes[i]].at, s[others[i * 7 % others.size()]].at, up);
						for(const P& p : w.Line())
							fprintf(o, "%.1f %.1f ", p.x, p.y);
						fputc('\n', o);
					}
				fclose(o);
			}
	}
	printf("%d bad\n", bad);
	return bad != 0;
}

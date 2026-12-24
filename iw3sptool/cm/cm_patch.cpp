#include "cm_patch.hpp"

#include <algorithm>
#include <queue>
#include <set>
#include <unordered_map>

namespace
{
	using index_t = std::uint32_t;

	// grids with fewer triangles than this are left for the strip pass, because strips cover irregular areas better
	constexpr int MIN_GRID_TRIANGLES = 8;
	constexpr int MAX_CELLS = MAX_PATCH_SIZE - 1;

	struct grid_vertex { int r, c; };

	// A grid that can grow to any direction from the cell in the middle
	struct CGrid
	{
		static constexpr int SIZE = MAX_PATCH_SIZE * 2;
		static constexpr int MIDDLE = MAX_PATCH_SIZE - 1;

		index_t verts[SIZE][SIZE];
		bool turned[SIZE][SIZE];

		int r0 = MIDDLE, r1 = MIDDLE + 1;
		int c0 = MIDDLE, c1 = MIDDLE + 1;

		std::vector<int> tris;

		[[nodiscard]] index_t& at(const grid_vertex& v) { return verts[v.r][v.c]; }
		[[nodiscard]] int rows() const { return r1 - r0 + 1; }
		[[nodiscard]] int cols() const { return c1 - c0 + 1; }
	};

	enum class direction { row_next, col_next, row_prev, col_prev };

	class CPatchBuilder
	{
	public:
		CPatchBuilder(const std::vector<patch_tri>& triangles)
		{
			std::set<patch_tri> unique;

			for (auto t : triangles) {
				if (t[0] == t[1] || t[1] == t[2] || t[0] == t[2])
					continue;

				// smallest index first, so that the same triangle always looks the same
				std::rotate(t.begin(), std::min_element(t.begin(), t.end()), t.end());

				if (unique.insert(t).second)
					m_oTris.push_back(t);
			}

			m_oUsed.assign(m_oTris.size(), false);
			m_oVisited.assign(m_oTris.size(), 0);

			for (int i = 0; i < static_cast<int>(m_oTris.size()); i++) {
				for (int e = 0; e < 3; e++)
					m_oEdges[EdgeKey(m_oTris[i][e], m_oTris[i][(e + 1) % 3])].push_back(i);
			}
		}

		std::vector<cm_patch> Build()
		{
			BuildGrids();
			BuildStrips();
			return std::move(m_oPatches);
		}

	private:

		[[nodiscard]] static std::uint64_t EdgeKey(index_t a, index_t b) { return (static_cast<std::uint64_t>(a) << 32) | b; }

		[[nodiscard]] bool IsFree(int tri) const { return !m_oUsed[tri] && m_oVisited[tri] != m_iVisit; }

		void Take(int tri, std::vector<int>& out)
		{
			m_oVisited[tri] = m_iVisit;
			out.push_back(tri);
		}
		void Release(std::vector<int>& tris)
		{
			for (const auto t : tris)
				m_oVisited[t] = 0;
			tris.clear();
		}
		[[nodiscard]] index_t Apex(int tri, index_t a, index_t b) const
		{
			for (const auto v : m_oTris[tri]) {
				if (v != a && v != b)
					return v;
			}
			return a;
		}

		// finds a free triangle that has the directed edge a -> b
		[[nodiscard]] int FindTriangle(index_t a, index_t b) const
		{
			if (const auto it = m_oEdges.find(EdgeKey(a, b)); it != m_oEdges.end()) {
				for (const auto t : it->second) {
					if (IsFree(t))
						return t;
				}
			}
			return -1;
		}
		[[nodiscard]] int FindTriangle(index_t a, index_t b, index_t apex) const
		{
			if (const auto it = m_oEdges.find(EdgeKey(a, b)); it != m_oEdges.end()) {
				for (const auto t : it->second) {
					if (IsFree(t) && Apex(t, a, b) == apex)
						return t;
				}
			}
			return -1;
		}

		/***********************************************************************
		 > GRIDS
		***********************************************************************/

		// Adds one line of cells next to "chain". The cells look like this:
		//
		//  chain[i] --- chain[i + 1]
		//     |              |
		//  next[i]  --- next[i + 1]
		//
		// "turned" is relative to the chain
		bool ExtendChain(const index_t* chain, int count, index_t* next, bool* turned, std::vector<int>& taken)
		{
			for (const bool first : { false, true }) {
				if (ExtendChainFrom(chain, count, next, turned, taken, first))
					return true;

				Release(taken);
			}

			return false;
		}
		bool ExtendChainFrom(const index_t* chain, int count, index_t* next, bool* turned, std::vector<int>& taken, bool firstTurned)
		{
			for (int i = 0; i < count - 1; i++) {

				const auto a = chain[i];
				const auto b = chain[i + 1];

				const auto tri = FindTriangle(a, b);
				if (tri < 0)
					return false;

				const auto apex = Apex(tri, a, b);
				Take(tri, taken);

				// only the first cell has a choice, because after that next[i] is already known
				turned[i] = i == 0 ? firstTurned : apex != next[i];

				if (!turned[i]) {
					next[i] = apex;

					const auto other = FindTriangle(apex, b);
					if (other < 0)
						return false;

					next[i + 1] = Apex(other, apex, b);
					Take(other, taken);
				} else {
					next[i + 1] = apex;

					const auto other = i == 0 ? FindTriangle(a, apex) : FindTriangle(a, apex, next[i]);
					if (other < 0)
						return false;

					next[i] = Apex(other, a, apex);
					Take(other, taken);
				}

			}

			return true;
		}
		bool Grow(CGrid& g, direction dir)
		{
			const bool isRow = dir == direction::row_next || dir == direction::row_prev;

			if ((isRow ? g.rows() : g.cols()) >= MAX_PATCH_SIZE)
				return false;

			// the chain is always walked so that the new cells are on the same side of it
			grid_vertex start{}, step{}, out{};

			switch (dir) {
			case direction::row_next: start = { g.r1, g.c0 }; step = { 0, 1 };  out = { 1, 0 };  break;
			case direction::row_prev: start = { g.r0, g.c1 }; step = { 0, -1 }; out = { -1, 0 }; break;
			case direction::col_next: start = { g.r1, g.c1 }; step = { -1, 0 }; out = { 0, 1 };  break;
			case direction::col_prev: start = { g.r0, g.c0 }; step = { 1, 0 };  out = { 0, -1 }; break;
			}

			const int count = isRow ? g.cols() : g.rows();

			index_t chain[MAX_PATCH_SIZE]{}, next[MAX_PATCH_SIZE]{};
			bool turned[MAX_PATCH_SIZE]{};

			for (int i = 0; i < count; i++)
				chain[i] = g.at({ start.r + step.r * i, start.c + step.c * i });

			m_oTaken.clear();
			if (!ExtendChain(chain, count, next, turned, m_oTaken))
				return false;

			for (int i = 0; i < count; i++) {
				const grid_vertex v = { start.r + step.r * i + out.r, start.c + step.c * i + out.c };
				g.at(v) = next[i];

				if (i == count - 1)
					break;

				// the cell belongs to its lowest corner
				const int r = std::min({ v.r, v.r - out.r, v.r + step.r });
				const int c = std::min({ v.c, v.c - out.c, v.c + step.c });

				// the diagonal goes the other way when the grid is looked at sideways
				g.turned[r][c] = isRow ? turned[i] : !turned[i];
			}

			g.tris.insert(g.tris.end(), m_oTaken.begin(), m_oTaken.end());

			switch (dir) {
			case direction::row_next: ++g.r1; break;
			case direction::row_prev: --g.r0; break;
			case direction::col_next: ++g.c1; break;
			case direction::col_prev: --g.c0; break;
			}

			return true;
		}

		// makes a cell from the triangle and its neighbor behind the given edge
		bool Seed(CGrid& g, int tri, int edge)
		{
			++m_iVisit;

			const auto& t = m_oTris[tri];
			const auto a = t[edge];
			const auto b = t[(edge + 1) % 3];
			const auto apex = t[(edge + 2) % 3];

			g.tris.clear();
			Take(tri, g.tris);

			const auto other = FindTriangle(b, a);
			if (other < 0)
				return false;

			const auto opposite = Apex(other, a, b);
			if (opposite == apex)
				return false;

			Take(other, g.tris);

			g.r0 = g.c0 = CGrid::MIDDLE;
			g.r1 = g.c1 = CGrid::MIDDLE + 1;

			// (apex, a, b) is the first half of the cell and (a, opposite, b) is the second
			g.at({ g.r0, g.c0 }) = apex;
			g.at({ g.r0, g.c1 }) = a;
			g.at({ g.r1, g.c0 }) = b;
			g.at({ g.r1, g.c1 }) = opposite;
			g.turned[g.r0][g.c0] = false;

			return true;
		}
		void GrowFully(CGrid& g, int strategy)
		{
			using enum direction;

			const auto grow_both = [&](direction next, direction prev) {
				bool any = false;
				while (Grow(g, next)) any = true;
				while (Grow(g, prev)) any = true;
				return any;
			};

			if (strategy == 0) {
				grow_both(row_next, row_prev);
				grow_both(col_next, col_prev);
				return;
			}
			if (strategy == 1) {
				grow_both(col_next, col_prev);
				grow_both(row_next, row_prev);
				return;
			}

			for (bool grew = true; grew;) {
				grew = false;
				for (const auto dir : { row_next, col_next, row_prev, col_prev })
					grew |= Grow(g, dir);
			}
		}

		[[nodiscard]] int FindBestGrid(int tri, CGrid& best)
		{
			int score = 0;

			for (int edge = 0; edge < 3; edge++) {
				for (int strategy = 0; strategy < 3; strategy++) {

					if (!Seed(m_oGrid, tri, edge))
						break;

					GrowFully(m_oGrid, strategy);

					if (const auto size = static_cast<int>(m_oGrid.tris.size()); size > score) {
						score = size;
						best = m_oGrid;
					}
				}
			}

			return score;
		}
		void BuildGrids()
		{
			// biggest grids first. the scores can only get worse when other grids
			// are taken, so they need to be re-evaluated only when they reach the top
			std::priority_queue<std::pair<int, int>> queue;

			for (int i = 0; i < static_cast<int>(m_oTris.size()); i++) {
				if (const auto score = FindBestGrid(i, m_oBestGrid); score >= MIN_GRID_TRIANGLES)
					queue.emplace(score, -i);
			}

			while (!queue.empty()) {
				const auto [oldScore, key] = queue.top();
				queue.pop();

				if (m_oUsed[-key])
					continue;

				const auto score = FindBestGrid(-key, m_oBestGrid);

				if (score < MIN_GRID_TRIANGLES)
					continue;

				if (score < oldScore) {
					queue.emplace(score, key);
					continue;
				}

				CommitGrid(m_oBestGrid);
			}
		}
		void CommitGrid(const CGrid& g)
		{
			cm_patch patch;
			patch.rows = g.rows();
			patch.cols = g.cols();

			for (int r = g.r0; r <= g.r1; r++) {
				for (int c = g.c0; c <= g.c1; c++)
					patch.verts.push_back({ g.verts[r][c], r < g.r1 && c < g.c1 && g.turned[r][c] });
			}

			for (const auto t : g.tris)
				m_oUsed[t] = true;

			m_oPatches.push_back(std::move(patch));
		}

		/***********************************************************************
		 > STRIPS
		***********************************************************************/

		// Any path of neighboring triangles can be written as a patch that has two rows. Triangles that
		// don't form a quad with the next one collapse one side of the cell, which radiant is fine with

		struct strip_cell { index_t top, bottom; bool turned; };

		[[nodiscard]] int CountFreeNeighbors(int tri) const
		{
			int count = 0;
			for (int e = 0; e < 3; e++)
				count += FindTriangle(m_oTris[tri][(e + 1) % 3], m_oTris[tri][e]) >= 0;
			return count;
		}
		void BuildStrips()
		{
			std::priority_queue<std::pair<int, int>, std::vector<std::pair<int, int>>, std::greater<>> queue;

			++m_iVisit;

			for (int i = 0; i < static_cast<int>(m_oTris.size()); i++) {
				if (!m_oUsed[i])
					queue.emplace(CountFreeNeighbors(i), i);
			}

			// the most isolated triangles first, otherwise they'd end up alone
			while (!queue.empty()) {
				const auto tri = queue.top().second;
				queue.pop();

				if (m_oUsed[tri])
					continue;

				std::vector<int> taken, best;
				std::vector<strip_cell> cells, bestCells;

				for (int start = 0; start < 3; start++) {
					++m_iVisit;
					taken.clear();
					WalkStrip(tri, start, taken, cells);

					if (taken.size() > best.size()) {
						best = taken;
						bestCells = cells;
					}
				}

				++m_iVisit;
				CommitStrip(best, bestCells);

				for (const auto t : best) {
					for (int e = 0; e < 3; e++) {
						if (const auto n = FindTriangle(m_oTris[t][(e + 1) % 3], m_oTris[t][e]); n >= 0)
							queue.emplace(CountFreeNeighbors(n), n);
					}
				}
			}
		}

		// cells[i].turned belongs to the cell between i and i + 1
		void WalkStrip(int tri, int start, std::vector<int>& taken, std::vector<strip_cell>& cells)
		{
			auto top = m_oTris[tri][start];
			auto bottom = m_oTris[tri][(start + 2) % 3];

			cells.clear();
			cells.push_back({ top, bottom, false });

			enum class last_step { none, top, bottom } last = last_step::none;

			// the triangle is on the bottom -> top side of the current edge
			while (tri >= 0) {
				const auto apex = Apex(tri, top, bottom);

				// free neighbors behind both of the edges that the strip can leave from
				Take(tri, taken);
				const auto viaTop = FindTriangle(apex, top);       // bottom moves
				const auto viaBottom = FindTriangle(bottom, apex); // top moves

				bool moveTop = viaBottom >= 0;

				if (viaTop >= 0 && viaBottom >= 0) {
					const auto a = CountFreeNeighbors(viaTop);
					const auto b = CountFreeNeighbors(viaBottom);

					// alternating makes quads, which take half of the space
					moveTop = a == b ? last != last_step::top : b < a;
				}
				else if (viaTop < 0 && viaBottom < 0)
					moveTop = last != last_step::top;

				const bool makesQuad = last == (moveTop ? last_step::bottom : last_step::top);

				if (!makesQuad && cells.size() >= MAX_PATCH_SIZE) {
					m_oVisited[tri] = 0;
					taken.pop_back();
					return;
				}

				(moveTop ? top : bottom) = apex;

				if (makesQuad) {
					cells.back() = { top, bottom, false };
					// bottom moved first -> the diagonal is from the old top to the new bottom
					cells[cells.size() - 2].turned = moveTop;
					last = last_step::none;
				} else {
					cells.push_back({ top, bottom, false });
					last = moveTop ? last_step::top : last_step::bottom;
				}

				tri = moveTop ? viaBottom : viaTop;
			}
		}
		void CommitStrip(const std::vector<int>& tris, const std::vector<strip_cell>& cells)
		{
			cm_patch patch;
			patch.rows = 2;
			patch.cols = static_cast<int>(cells.size());

			for (const auto& c : cells)
				patch.verts.push_back({ c.top, c.turned });
			for (const auto& c : cells)
				patch.verts.push_back({ c.bottom, false });

			for (const auto t : tris)
				m_oUsed[t] = true;

			m_oPatches.push_back(std::move(patch));
		}

		std::vector<patch_tri> m_oTris;
		std::unordered_map<std::uint64_t, std::vector<int>> m_oEdges;
		std::vector<bool> m_oUsed;

		// triangles taken by the grid or the strip that is being built at the moment
		std::vector<std::uint32_t> m_oVisited;
		std::uint32_t m_iVisit = 1;

		std::vector<int> m_oTaken;
		CGrid m_oGrid{};
		CGrid m_oBestGrid{};

		std::vector<cm_patch> m_oPatches;
	};
}

std::vector<cm_patch> CM_BuildPatches(const std::vector<patch_tri>& triangles)
{
	return CPatchBuilder(triangles).Build();
}

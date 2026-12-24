#pragma once

#include <array>
#include <cstdint>
#include <vector>

// Rebuilds radiant terrain patches from a triangle soup.
// This has no engine dependencies on purpose so that it can be tested outside the game.

// radiant can't handle patches bigger than this
constexpr int MAX_PATCH_SIZE = 16;

using patch_tri = std::array<std::uint32_t, 3>;

struct cm_patch
{
	struct vertex
	{
		std::uint32_t index{};
		bool turned{}; // the "f 1" flag. splits the cell along (r, c)-(r + 1, c + 1) instead of (r, c + 1)-(r + 1, c)
	};

	int rows{};
	int cols{};
	std::vector<vertex> verts;

	[[nodiscard]] const vertex& at(int r, int c) const { return verts[static_cast<std::size_t>(r * cols + c)]; }
};

// Every non-degenerate input triangle is covered exactly once with its winding intact,
// triangles that have the same vertices and the same winding are merged.
[[nodiscard]] std::vector<cm_patch> CM_BuildPatches(const std::vector<patch_tri>& triangles);

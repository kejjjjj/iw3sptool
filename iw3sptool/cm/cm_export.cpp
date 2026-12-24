#include "cm_export.hpp"
#include "cm_brush.hpp"
#include "cm_model.hpp"
#include "cm_patch.hpp"
#include "cm_typedefs.hpp"

#include "cg/cg_offsets.hpp"
#include "com/com_channel.hpp"
#include "com/com_vector.hpp"
#include "dvar/dvar.hpp"
#include "fs_utilities.hpp"
#include "utils/errors.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <format>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_set>
#include <vector>

using epair_t = std::pair<std::string, std::string>;
using entity_t = std::vector<epair_t>;

struct export_stats
{
	int brushes{};
	int skippedBrushes{};
	int triangles{};
	int patches{};
	int entities{};
	int brushEntities{};
	int skippedEntities{};
	int dynEntities{};
	int models{};
};

/***********************************************************************
 > ENTITY STRING
***********************************************************************/

static std::vector<entity_t> CM_ParseEntityString(const char* text)
{
	std::vector<entity_t> result;

	if (!text)
		return result;

	entity_t entity;
	std::optional<std::string> key;

	for (const char* p = text; *p; ++p) {
		if (*p == '{') {
			entity.clear();
			key.reset();
		}
		else if (*p == '}') {
			result.push_back(std::move(entity));
			entity.clear();
		}
		else if (*p == '"') {
			const char* const start = ++p;
			while (*p && *p != '"')
				++p;

			std::string token(start, p);

			if (key) {
				entity.emplace_back(std::move(*key), std::move(token));
				key.reset();
			} else
				key = std::move(token);

			if (!*p)
				break;
		}
	}

	return result;
}
static const std::string* CM_GetValue(const entity_t& entity, std::string_view key)
{
	const auto it = std::ranges::find(entity, key, &epair_t::first);
	return it == entity.end() ? nullptr : &it->second;
}

// returns the submodel index for entities that have "model" "*<index>"
static std::optional<unsigned int> CM_GetSubmodel(const entity_t& entity)
{
	const auto model = CM_GetValue(entity, "model");

	if (!model || model->size() < 2 || model->front() != '*')
		return std::nullopt;

	unsigned int index{};
	const auto end = model->data() + model->size();

	if (const auto [ptr, err] = std::from_chars(model->data() + 1, end, index); err != std::errc{} || ptr != end)
		return std::nullopt;

	return index;
}
static fvec3 CM_GetOrigin(const entity_t& entity)
{
	fvec3 origin = { 0.f, 0.f, 0.f };

	if (const auto value = CM_GetValue(entity, "origin"))
		sscanf_s(value->c_str(), "%f %f %f", &origin.x, &origin.y, &origin.z);

	return origin;
}

/***********************************************************************
 > GEOMETRY
***********************************************************************/

static void CM_GetBrushesInNode_r(const cLeafBrushNode_s* node, std::unordered_set<int>& out)
{
	if (node->leafBrushCount > 0) {
		for (int i = 0; i < node->leafBrushCount; i++)
			out.insert(node->data.leaf.brushes[i]);
		return;
	}

	// negative count means that the next node has the brushes that touch both sides
	if (node->leafBrushCount < 0)
		CM_GetBrushesInNode_r(node + 1, out);

	for (const auto offset : node->data.children.childOffset) {
		if (offset)
			CM_GetBrushesInNode_r(node + offset, out);
	}
}
static std::vector<int> CM_GetBrushesInLeaf(const cLeaf_t& leaf)
{
	std::unordered_set<int> brushes;

	// the first node is reserved for leafs that don't have any brushes
	if (leaf.leafBrushNode)
		CM_GetBrushesInNode_r(&cm->leafbrushNodes[leaf.leafBrushNode], brushes);

	std::vector<int> result(brushes.begin(), brushes.end());
	std::ranges::sort(result);
	return result;
}

class CTerrainExporter
{
public:
	void AddLeaf(const cLeaf_t& leaf)
	{
		for (int i = 0; i < leaf.collAabbCount; i++)
			AddTree_r(&cm->aabbTrees[leaf.firstCollAabbIndex + i]);
	}
	void Write(std::ofstream& o, int& index, const fvec3& offset, export_stats& stats) const
	{
		for (const auto& [material, triangles] : m_oTriangles) {
			stats.triangles += static_cast<int>(triangles.size());

			for (const auto& patch : CM_BuildPatches(triangles)) {
				WritePatch(o, index++, material, patch, offset);
				++stats.patches;
			}
		}
	}

private:
	using vertex_t = std::array<float, 3>;

	void AddTree_r(const CollisionAabbTree* tree)
	{
		if (tree->childCount) {
			for (int i = 0; i < tree->childCount; i++)
				AddTree_r(&cm->aabbTrees[tree->u.firstChildIndex + i]);
			return;
		}

		// the same partition can be in many leafs
		if (!m_oPartitions.insert(tree->u.partitionIndex).second)
			return;

		const auto& partition = cm->partitions[tree->u.partitionIndex];
		const auto triCount = static_cast<unsigned char>(partition.triCount);

		// same name can be used by many materials
		auto& triangles = m_oTriangles[cm->materials[tree->materialIndex].material];

		for (int i = 0; i < triCount; i++) {
			const auto indices = &cm->triIndices[3 * (partition.firstTri + i)];
			triangles.push_back({ AddVertex(indices[0]), AddVertex(indices[1]), AddVertex(indices[2]) });
		}
	}

	// the clipmap has the same position many times, but the patches can be joined only if the vertices are shared
	std::uint32_t AddVertex(int index)
	{
		const auto v = cm->verts[index];

		// + 0.f gets rid of negative zeros
		const vertex_t key = { v[0] + 0.f, v[1] + 0.f, v[2] + 0.f };
		const auto [it, isNew] = m_oVertexIndices.try_emplace(key, static_cast<std::uint32_t>(m_oVertices.size()));

		if (isNew)
			m_oVertices.push_back(key);

		return it->second;
	}

	// the axis that the patch faces the most. textures are projected along it
	int GetProjectionAxis(const cm_patch& patch) const
	{
		float area[3]{};

		for (int r = 0; r < patch.rows - 1; r++) {
			for (int c = 0; c < patch.cols - 1; c++) {
				const auto& v00 = m_oVertices[patch.at(r, c).index];
				const auto& v01 = m_oVertices[patch.at(r, c + 1).index];
				const auto& v10 = m_oVertices[patch.at(r + 1, c).index];
				const auto& v11 = m_oVertices[patch.at(r + 1, c + 1).index];

				// cross product of the diagonals
				for (int i = 0; i < 3; i++) {
					const int j = (i + 1) % 3, k = (i + 2) % 3;
					area[i] += std::fabs((v11[j] - v00[j]) * (v10[k] - v01[k]) - (v11[k] - v00[k]) * (v10[j] - v01[j]));
				}
			}
		}

		// prefer the floor projection
		if (area[2] >= area[0] && area[2] >= area[1])
			return 2;

		return area[0] >= area[1] ? 0 : 1;
	}
	void WritePatch(std::ofstream& o, int index, const std::string& material, const cm_patch& patch, const fvec3& offset) const
	{
		// the clipmap doesn't have texture coordinates, so make the texture repeat every 128 units (assuming that it's 512x512)
		constexpr float TEXELS_PER_UNIT = 4.f;
		constexpr float LIGHTMAP_SAMPLE_SIZE = 16.f;

		const auto axis = GetProjectionAxis(patch);
		const int s = axis == 0 ? 1 : 0;
		const int t = axis == 2 ? 1 : 2;

		o << "// brush " << index << '\n';
		o << " {\n";
		o << "  mesh\n";
		o << "  {\n";
		o << "   " << material << '\n';
		o << "   lightmap_gray\n";
		o << "   smoothing smoothing_hard\n";
		o << std::format("   {} {} {} 8\n", patch.rows, patch.cols, LIGHTMAP_SAMPLE_SIZE);

		for (int r = 0; r < patch.rows; r++) {
			o << "   (\n";

			for (int c = 0; c < patch.cols; c++) {
				const auto& vert = patch.at(r, c);
				const auto& local = m_oVertices[vert.index];
				const vertex_t v = { local[0] + offset.x, local[1] + offset.y, local[2] + offset.z };

				o << std::format("    v {} {} {} t {} {} {} {}{}\n", v[0], v[1], v[2],
					v[s] * TEXELS_PER_UNIT, -v[t] * TEXELS_PER_UNIT,
					v[s] / LIGHTMAP_SAMPLE_SIZE, -v[t] / LIGHTMAP_SAMPLE_SIZE,
					vert.turned ? " f 1" : "");
			}

			o << "   )\n";
		}

		o << "  }\n";
		o << " }\n";
	}

	std::unordered_set<int> m_oPartitions;
	std::map<vertex_t, std::uint32_t> m_oVertexIndices;
	std::vector<vertex_t> m_oVertices;
	std::map<std::string, std::vector<patch_tri>> m_oTriangles;
};

static void CM_WriteBrush(std::ofstream& o, int brushIndex, int& index, const fvec3& offset, export_stats& stats)
{
	const auto geometry = CM_GetBrushPoints(&cm->brushes[brushIndex], { 0.f, 1.f, 0.f });
	const auto brush = dynamic_cast<const cm_brush*>(geometry.get());

	// radiant can't make a volume out of less than 4 planes
	if (!brush || brush->num_planes() < 4) {
		++stats.skippedBrushes;
		return;
	}

	index = brush->map_export(o, index, offset);
	++stats.brushes;
}

// Returns false if nothing was written
static bool CM_WriteSubmodel(std::ofstream& o, unsigned int submodel, const fvec3& offset, export_stats& stats)
{
	const auto& leaf = cm->cmodels[submodel].leaf;
	int index = 0;

	for (const auto brush : CM_GetBrushesInLeaf(leaf))
		CM_WriteBrush(o, brush, index, offset, stats);

	CTerrainExporter terrain;
	terrain.AddLeaf(leaf);
	terrain.Write(o, index, offset, stats);

	return index > 0;
}

/***********************************************************************
 > ENTITIES
***********************************************************************/

static void CM_BeginEntity(std::ofstream& o, int& index)
{
	o << "// entity " << index++ << '\n';
	o << "{\n";
}
static void CM_WritePair(std::ofstream& o, std::string_view key, std::string_view value)
{
	o << '"' << key << "\" \"" << value << "\"\n";
}
static void CM_WritePair(std::ofstream& o, std::string_view key, const fvec3& v)
{
	CM_WritePair(o, key, std::format("{} {} {}", v.x, v.y, v.z));
}

static void CM_WriteWorld(std::ofstream& o, const entity_t* worldspawn, int& index, export_stats& stats)
{
	CM_BeginEntity(o, index);

	if (worldspawn) {
		for (const auto& [key, value] : *worldspawn)
			CM_WritePair(o, key, value);
	} else {
		CM_WritePair(o, "classname", "worldspawn");
	}

	// submodels belong to the entities that use them
	std::unordered_set<int> submodelBrushes;
	for (unsigned int i = 1; i < cm->numSubModels; i++) {
		for (const auto brush : CM_GetBrushesInLeaf(cm->cmodels[i].leaf))
			submodelBrushes.insert(brush);
	}

	const fvec3 offset = { 0.f, 0.f, 0.f };
	int brushIndex = 0;

	for (int i = 0; i < cm->numBrushes; i++) {
		if (!submodelBrushes.contains(i))
			CM_WriteBrush(o, i, brushIndex, offset, stats);
	}

	CTerrainExporter terrain;
	for (unsigned int i = 0; i < cm->numLeafs; i++)
		terrain.AddLeaf(cm->leafs[i]);
	terrain.Write(o, brushIndex, offset, stats);

	o << "}\n";
}
static void CM_WriteEntity(std::ofstream& o, const entity_t& entity, int& index, export_stats& stats)
{
	const auto submodel = CM_GetSubmodel(entity);

	if (submodel && (*submodel == 0 || *submodel >= cm->numSubModels)) {
		++stats.skippedEntities;
		return;
	}

	CM_BeginEntity(o, index);

	for (const auto& [key, value] : entity) {

		// these are generated by the compiler
		if (key == "pl#" || key == "gndLt")
			continue;

		// same here, the compiler gets the origin from the brushes
		if (submodel && (key == "model" || key == "origin"))
			continue;

		CM_WritePair(o, key, value);
	}

	if (submodel) {
		// the geometry is relative to the origin
		if (!CM_WriteSubmodel(o, *submodel, CM_GetOrigin(entity), stats))
			Com_Printf(CON_CHANNEL_CONSOLEONLY, "cm_mapexport: entity %i doesn't have any geometry\n", index - 1);

		++stats.brushEntities;
	}

	o << "}\n";
	++stats.entities;
}

static fvec3 CM_QuatToAngles(const float* q)
{
	const float x = q[0], y = q[1], z = q[2], w = q[3];

	vec3_t axis[3] = {
		{ 1.f - 2.f * (y * y + z * z), 2.f * (x * y + z * w), 2.f * (x * z - y * w) },
		{ 2.f * (x * y - z * w), 1.f - 2.f * (x * x + z * z), 2.f * (y * z + x * w) },
		{ 2.f * (x * z + y * w), 2.f * (y * z - x * w), 1.f - 2.f * (x * x + y * y) }
	};

	return AxisToAngles(axis);
}

// dyn_model and dyn_brushmodel are not in the entity string
static void CM_WriteDynEntities(std::ofstream& o, int& index, export_stats& stats)
{
	constexpr int DYNENT_TYPE_DESTRUCT = 2;

	for (int list = 0; list < 2; list++) {
		const bool isBrush = list == 1;

		for (int i = 0; i < cm->dynEntCount[list]; i++) {
			const auto& def = cm->dynEntDefList[list][i];

			if (isBrush ? def.brushModel == 0 || def.brushModel >= cm->numSubModels : !def.xModel) {
				++stats.skippedEntities;
				continue;
			}

			CM_BeginEntity(o, index);
			CM_WritePair(o, "classname", isBrush ? "dyn_brushmodel" : "dyn_model");
			CM_WritePair(o, "type", def.type == DYNENT_TYPE_DESTRUCT ? "destruct" : "clutter");

			if (def.physPreset && def.physPreset->name)
				CM_WritePair(o, "physPreset", def.physPreset->name);

			if (def.type == DYNENT_TYPE_DESTRUCT) {
				CM_WritePair(o, "health", std::to_string(def.health));

				if (def.destroyFx && def.destroyFx->name)
					CM_WritePair(o, "destroyEfx", def.destroyFx->name);

				// the name is the first member of XModelPieces
				if (def.destroyPieces)
					CM_WritePair(o, "destroyPieces", *static_cast<const char* const*>(def.destroyPieces));
			}

			if (isBrush)
				CM_WriteSubmodel(o, def.brushModel, def.pose.origin, stats);
			else {
				CM_WritePair(o, "model", def.xModel->name);
				CM_WritePair(o, "origin", def.pose.origin);
				CM_WritePair(o, "angles", CM_QuatToAngles(def.pose.quat));
			}

			o << "}\n";
			++stats.dynEntities;
		}
	}
}

static void CM_WriteMap(std::ofstream& o, export_stats& stats)
{
	o << "iwmap 4\n";
	o << "\"000_Global\" flags  active\n";
	o << "\"The Map\" flags\n";

	const auto entities = CM_ParseEntityString(cm->mapEnts ? cm->mapEnts->entityString : nullptr);

	const auto is_world = [](const entity_t& e) {
		const auto classname = CM_GetValue(e, "classname");
		return classname && *classname == "worldspawn";
	};

	const auto world = std::ranges::find_if(entities, is_world);
	int index = 0;

	CM_WriteWorld(o, world == entities.end() ? nullptr : &*world, index, stats);

	for (const auto& entity : entities) {
		if (!is_world(entity))
			CM_WriteEntity(o, entity, index, stats);
	}

	CM_WriteDynEntities(o, index, stats);

	for (unsigned int i = 0; i < gfxWorld->dpvs.smodelCount; i++) {
		index = CM_MakeModel(&gfxWorld->dpvs.smodelDrawInsts[i]).map_export(o, index);
		++stats.models;
	}
}

void CM_MapExport()
{
	if (!cm->numBrushes || !cm->numSubModels) {
		Com_Printf(CON_CHANNEL_CONSOLEONLY, "cm_mapexport: no map is loaded\n");
		return;
	}

	const std::string path = fs::exe_path() + "\\map_source\\kej";
	const std::string full_path = path + "\\" + Dvar_FindMalleableVar("mapname")->current.string + ".map";

	if (!fs::directory_exists(path) && !fs::create_directory(path))
		return FatalError(std::format("couldn't create the path \"{}\"\nreason: {}", path, fs::get_last_error()));

	std::ofstream o(full_path);

	if (!o.is_open())
		return FatalError(std::format("an error occurred while trying to open \"{}\"!\nreason: {}", full_path, fs::get_last_error()));

	export_stats stats;

	{
		// the brush windings are built in a buffer that is shared with the collision renderer
		std::unique_lock<std::mutex> lock(CClipMap::GetLock());
		CM_WriteMap(o, stats);
	}

	o.close();

	if (o.fail())
		return FatalError(std::format("couldn't write everything to \"{}\"", full_path));

	Com_Printf(CON_CHANNEL_CONSOLEONLY, "exported \"%s\"\n", full_path.c_str());
	Com_Printf(CON_CHANNEL_CONSOLEONLY, "  %i brushes (%i invalid ones skipped)\n", stats.brushes, stats.skippedBrushes);
	Com_Printf(CON_CHANNEL_CONSOLEONLY, "  %i terrain patches from %i triangles\n", stats.patches, stats.triangles);
	Com_Printf(CON_CHANNEL_CONSOLEONLY, "  %i entities (%i of them have brushes), %i dynamic entities, %i skipped\n",
		stats.entities, stats.brushEntities, stats.dynEntities, stats.skippedEntities);
	Com_Printf(CON_CHANNEL_CONSOLEONLY, "  %i static models\n", stats.models);
}

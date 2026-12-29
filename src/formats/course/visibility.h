#pragma once

// Course visibility lists (Vls0; slots 2-4 and 7 for the main scenery, 6 for slot 5, 10 and 14
// for the wet road's slots 9 and 13; docs/formats/course.md "Vls0"). Offsets are relative to the
// block start:
//   +0x10 u16 grid width nx, +0x12 u16 grid depth nz, +0x14 offset of nx * nz cell offsets
//   (row-major, z rows), +0x18 f32 x0, +0x1C f32 z0, +0x20 / +0x24 f32 extent in x / z,
//   +0x28 / +0x2C f32 1 / extent.
// A cell: zero-terminated u32 offsets of view points {u32 offset of a node list, f32 x, y, z};
// a node list: u16 n, then n u16 indices of the scenery nodes visible from that point.
// The game takes the cell under the camera (clamped to the grid) and that cell's point
// nearest the camera (squared 3D distance, the first one on ties), and uses its node list for
// the scenery, the BLBd billboard lists and the GTFX lamp lists (one list per slot 1 node): it
// draws only the listed nodes, in the list's order (presentation §I7).

#include "base/bytes.h"
#include "formats/course/course_file.h"

#include <vector>

namespace gt3r::course {

class Visibility {
public:
    // Empty when the block is absent or not a Vls0.
    static Visibility parse(ByteSpan vls0);
    bool empty() const { return cells_.empty(); }
    // The node list for a camera at (x, y, z); nullptr without data.
    const std::vector<u16>* visible(float x, float y, float z) const;

    // Ours, for GT4's courses: every list draws the scenery far beyond what it names, so that none of it appears as the
    // camera passes from one view point to the next (La Sarthe has 60 for 13.6 km). `boxes`: the nodes' bounds, by node.
    // A list keeps its nodes and gets, before them and the farthest first, every node some list names - but not:
    // - a stand-in, one the view points nearest to it do not name (GT4's coarse far copies of its ground and buildings);
    // - a node in the box of a stand-in the list names: the original's choice there, or the two would fight for the depth.
    // A stand-in whose box is a detailed node's own (GT4 Revisited's mods hold the whole course twice, and name the detailed
    // half within some 85 m only) gives way to it within kDetailed m of the view point.
    static constexpr float kDetailed = 250.0f;
    struct Box {
        float lo[3] = {1, 1, 1}, hi[3] = {-1, -1, -1}; // (lo > hi: a node without geometry)
        bool valid() const { return lo[0] <= hi[0]; }
    };
    struct Extended {
        double before = 0, after = 0; // nodes a list, on average
        size_t nodes = 0, stand_ins = 0, paired = 0;
    };
    Extended look_further(const std::vector<Box>& boxes);

private:
    struct Point {
        float x = 0, y = 0, z = 0;
        u32 list = 0; // index into lists_
    };
    u32 nx_ = 0, nz_ = 0;
    float x0_ = 0, z0_ = 0, sx_ = 0, sz_ = 0;
    std::vector<std::vector<u32>> cells_; // point indices per cell
    std::vector<Point> points_;
    std::vector<std::vector<u16>> lists_;
};

// The race views that draw the scenery (slot 1) and its billboards node by node from a
// visibility list.
enum class SceneryView { Main, Split, Mirror, SplitMirror };
// The slot of `view`'s list in `file`: the one-player view (with the licence menu's preview and
// VR's eyes) slot 2, the two-player halves slot 4, the rear-view mirror slot 3 and a two-player
// half's mirror slot 7, or slot 3 when the file has none (presentation §I7). 0 when that slot is
// absent too: the view draws every node.
int scenery_list_slot(const CourseFile& file, SceneryView view);

} // namespace gt3r::course

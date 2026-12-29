#pragma once

// A Gran Turismo 4 course made into a GT3 course file, from the player's own GT4 disc (the readers in src/gt4r).
//
// The file is a mod course's (docs/formats/course.md): slot 1 the scenery as binary glTF (layers scenery, backdrop,
// sky), slot 28 the road section (GTRW) built from GT4's road (RNW4: triangles, surfaces, walls, checkpoint gates,
// start grid), slot 31 the computer drivers' lines from GT4's own (crs/<name>.ad: its main line 6 as GT3's main line,
// its passing lines 1 and 2 as GT3's), and from a GT3 donor course the skies (21, 23, 24), the smoke texture (26), the
// lighting (Env0, 32) and the driver parameter sets (37-40), these with GT4's look-ahead distances for the course.
//
// GT4's surface numbers are GT3's (0 road, 1 kerb, 2 grass). GT4's gates are kept as the disc has them: in its
// hairpins they fan from the bend's centre, so the waypoints the road is cut into segments by are traced along the
// main driving line, each given its lap distance from where it crosses the gates.
//
// Nothing of it ships: it is built on the player's machine from the two discs.

#include "base/bytes.h"

#include "base/config.h"
#include <functional>
#include <optional>
#include <string_view>
#include <string>
#include <vector>

namespace gt3r {
class Volume;
}

namespace gt3r::gt4 {

struct ImportOptions {
    u32 course_id = 0x5BA40001; // the road section's course number
    bool scenery = true;        // build slot 1's .glb (the slow part); off: slot 1 left empty (tests)
    std::string stamp;          // the drivers' file's build line ("build mm/dd/yy hh:mm:ss\n"); empty: now
    std::string line_edits;     // a line editor's changes to the main line (JSON, apply_line_edits); empty: none
};

struct ImportStats {
    size_t triangles = 0, holes_filled = 0, segments = 0, walls = 0, wall_loops_dropped = 0, checkpoints = 0;
    size_t gates_crossed = 0, line_points = 0, line_points_off_road = 0, pit_points = 0, scenery_meshes = 0, glb_bytes = 0, color_sets = 0;
    size_t animated_models = 0; // flags, banners, signs and people played as moving parts
    float lap = 0;
};

// The course file for GT4 course `name` (crs/<name> and crs/<name>.ad on `gt4`), with `donor` a GT3 disc course
// file. Throws FormatError when the GT4 course or its drivers' file is missing or unreadable.
// The same from the two files themselves (a GT4 Revisited mod's course: files/crs/<label> and <label>.ad). `name`: the
// disc's course name, whose own settings apply; a mod's course gives "" (none).
Bytes import_course_files(ByteSpan crs, ByteSpan ad, const std::string& name, ByteSpan donor, const ImportOptions& opt = {},
                          ImportStats* stats = nullptr);
Bytes import_course(Volume& gt4, const std::string& name, ByteSpan donor, const ImportOptions& opt = {},
                    ImportStats* stats = nullptr);

// --- The parts, for the tool and tests ---------------------------------------------------------------------------

struct V3 {
    double x = 0, y = 0, z = 0;
};

// The road as the converter takes it.
// A driving line's point in the drivers' file frame (world x = -x, z = y).
struct LinePoint {
    int kind = 0;
    double x = 0, y = 0, r = 0, h = 0;
    int speed = 0, brake = 0;
};

struct RoadInput {
    std::vector<V3> V;
    struct Tri {
        u32 a, b, c;
        u8 surface, flags;
    };
    std::vector<Tri> T;
    struct Wall {
        V3 p;
        u32 tag;
        bool under = false; // an underpass's own (find_underpass)
    };
    std::vector<Wall> walls;
    bool walls_solid = false; // walls made fit for GT3 already (solid_walls): none left out
    struct Gate {
        V3 left, right;
        double v;
    };
    std::vector<Gate> gates; // in lap order (v ascending)
    std::vector<V3> grid;
    // > 0: the whole grid made here, grid_cars places grid_wide abreast, this many metres a row (each row's cars
    // staggered by a share of it), the lanes 7 m apart (three abreast: 5 m) about the road's middle between its walls,
    // the first at GT4's first place. Past GT3's 8 the game takes them from the table in our bigger fields
    // (sim/exact/start.cpp), and a course with more than 8 holds no bigger field than its table (app/online_pickers.cpp
    // course_field_size). Hong Kong: at GT4's spacing, and at the game's closest made places (6 m a car), 32 cars reached
    // back round the S-bend behind the start straight and the back of the field piled into its walls; 32 three abreast
    // started bunched and piled up at the hairpin after the long straight; now 24 two abreast, all on the straight.
    double grid_rows = 0;
    int grid_cars = 32, grid_wide = 3;
    double lap = 0;
    // GT4's pit lines, as GT3's: line 3 a lap through the pit lane (file line 2), line 4 the stop line (file line 3: its
    // points the entries, the boxes from the 4th last back, the exits; docs/behaviour/ai.md §13). Empty where GT4 has no
    // pits (Citta di Aria); GT3's pit lane needs both.
    std::vector<LinePoint> pit_lane, stop_line;
    // Where the pit lane runs under or over the track (find_underpass): its middle's points in order, each with the piece of road of
    // its own it belongs to (0 ..). GT3 tells levels apart by road segment only: a car meets the walls and ground of its segment and
    // the segments next to it, at any height. Pieces 1 .. last - 1 touch no segment but the pieces beside them.
    struct Under {
        V3 p;
        int piece;
    };
    std::vector<Under> underpass;
};
// The stretches of `lane` (world x, z; a lap) with a wall across it, or other road, more than 1.5 m above or below, and 30 m before
// and after, in pieces of about 15 m. Empty where there is none.
// Thin loops (a wall drawn as a strip under 1 m wide) made single lines there and back, which solid_walls makes solid: one
// of the strip's sides. Only loops all of whose points are `chosen`.
std::vector<RoadInput::Wall> thin_walls_to_lines(const std::vector<RoadInput::Wall>& W, const std::function<bool(const V3&)>& chosen);
// GT3 holds the pit speed up to the stop line's third point from the end, through any bend. Where the lane bends after the last box
// too tightly for `speed` (m/s), that point is moved back before the bend, from where the drivers take it by its arc. True when moved.
bool ease_pit_exit(const std::vector<LinePoint>& pit_lane, std::vector<LinePoint>& stop_line, double speed = 80 / 3.6);
std::vector<RoadInput::Under> find_underpass(const RoadInput& in, const std::vector<std::pair<double, double>>& lane);

// The road section (GTRW) and the drivers' file (lines file 0 right passing, 1 left passing, 2 pit lane, 3 stop line, 5
// main).
struct RoadOutput {
    Bytes gtrw, ai;
};
RoadOutput build_road(const RoadInput& in, const std::vector<LinePoint>& main_line, const std::vector<LinePoint>& right_line,
                      const std::vector<LinePoint>& left_line, u32 course_id, const std::string& stamp, ImportStats* stats);

// A course file's sections by slot (GT3: 48 slots).
std::vector<std::pair<int, Bytes>> course_sections(ByteSpan file);

// The drivers' lines as the converter makes them: GT4's main line (6) and its two passing lines (1, 2; the main line's
// copy where a course has none), fitted to GT3's drivers and with `line_edits` applied.
struct CourseLines {
    std::vector<LinePoint> main, pass1, pass2;
};
CourseLines course_lines(Volume& gt4, const std::string& name, const std::string& line_edits = {});

// A mod's course made fit for GT3 (each told of where it is written; the disc's courses need none of them):
// lines of hundreds of short points made into pieces (`alone`: that line only);
void piece_dense_lines(CourseLines& cl, std::vector<LinePoint>* alone = nullptr, double off = 0.12, double longest = 120.0);
// the pit road's points reaching from the racing line and back to it;
void reach_pit_ends(const std::vector<LinePoint>& lane, const std::vector<LinePoint>& main, std::vector<LinePoint>& stops, double far = 900);
// gates that cross each other trimmed (the number);
size_t trim_gates(std::vector<RoadInput::Gate>& gates, const std::vector<std::pair<double, double>>& line);
// walls of a single line given a solid back.
std::vector<RoadInput::Wall> solid_walls(const std::vector<RoadInput::Wall>& W, const std::vector<std::pair<double, double>>& road,
                                         const std::function<bool(double, double)>& tarmac, size_t* made = nullptr, double deep = 4.0);

// A GT4 course put together from a mod's recipe ([course] base, [parts]), as GT4 Revisited builds it: the base's sections, each
// named part's replaced by those of its source. A value with a '/' is a file of the mod's, else a course of the GT4 disc.
// `read(value)` gives a source's course file and its drivers' file (nullopt: there is none). A base the player has no disc for is left
// out when the mod brings the road and the scenery itself (`missing_base` set). Throws FormatError naming what is wrong.
struct CourseFiles {
    Bytes crs, ad;
};
CourseFiles build_recipe(const IniDocument& ini, const std::function<std::optional<CourseFiles>(const std::string&)>& read,
                         bool* missing_base = nullptr);
inline bool recipe_value_is_file(std::string_view v) { return v.find('/') != std::string_view::npos; }

// A line editor's changes (tools: the Hong Kong line page), in GT4's line frame, by the main line's point index:
//   {"points": {"52": {"x": -192.7, "y": 702.6, "speed": -10, "brake": 20}, ...}}
// "x"/"y" move the point (the piece before it keeps its start heading and bends to meet it, the piece after starts on the
// heading that one ends on; the passing lines' nearest point within 6 m moves by as much); "speed" (km/h, -127..127) and
// "brake" (%, -128..127) replace the point's adjustments (the passing lines' nearest point takes the speed too).
// "pass1" / "pass2" (applied after): {"points": {...}} the same for that passing line's own points by its index, and
//   {"follow": {"from": i, "offsets": [o_i, ..., o_last, o_0]}}: from the passing line's point nearest main point i to
//   the lap's end, the main line's points i.. (and point 0) each moved o metres to the left of travel (- right), with
//   their speed and brake adjustments, every piece refitted from the main line's heading at its point.
// Throws FormatError on malformed JSON.
void apply_line_edits(const std::string& json_text, CourseLines& lines);

} // namespace gt3r::gt4

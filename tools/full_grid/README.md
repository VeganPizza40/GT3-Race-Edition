# The 32-car grids

Makes `src/race/full_grid.inc`: the 32 starting places of our own bigger fields, two columns on every course.
Needs Python with numpy, scipy and Pillow, the disc image and the GT4 courses installed (paths at the top of `survey.py`).
Run each in one empty work folder:

1. `survey.py`: `gt3tool grid-survey` on every course: the road behind the start line, flattened, 0.1 m a cell (surface, pit lane
   and run-off flags, walls, a picture), into `s/`, and `courses.txt`.
2. `paint.py`: follows the painted grid boxes of the courses that have more than the grid table's 6 (`paint.pkl`).
3. `layout.py [courses]`: the places (`grid.pkl`). The painted boxes first (`HAND` and `MORE` were read off the pictures), then the same
   two lanes carried on behind along the road. Every car's outline has to be on the road (no grass, kerb, pit lane or run-off)
   and clear of walls and of the other cars; a place that is not is moved, or reported as FAIL.
   `opt.json`: a course's own settings, such as `step`, the metres from one car to the next (8 unless set or painted). Assisi's and
   Capri's streets have theirs from 28 s starts at several spacings.
4. `view.py all`: the grids from above, to check by eye.
5. `write_inc.py <repo>`: the table.

`check.py` reads the traces of 32-car starts (`gt3tool ai-bench ... cars=32 trace=run/<course>.csv`): every car on its place, and
which are slow to get away. A GT4 dirt course must be mounted as the game mounts it, or it races as tarmac and the starts look far
worse than they are: `mods=` a folder holding `gt4/courses` (the .ini files) and `gt4/files/courses/US/<label>` (the course files, which
the game keeps in `gt4/files`). The log must not say "no course file". Longer spacings (10 to 16 m) are no better on dirt, and from
12 m on Ice Race's last cars get stuck.

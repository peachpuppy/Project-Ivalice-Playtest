# Word check: is something from the DS screens missing in 16:9?

In the Widescreen view our own pages take the place of the two DS screens. Nothing that a player can read on the DS
screens may be lost. This tool looks for such words and numbers by itself. Run it after every change of a page.

It plays a recorded route in the Linux game without a display. Every 20th picture it reads both DS screens and the 16:9
picture of the same moment and compares the words. A word that stays away for 60 pictures (one second) is written down,
with one picture: the DS screens on the left, 16:9 on the right, the word in a red box.

The timer and saved picture belong to the original screen, the word and its full line. A sliding line keeps its
timer. The same word in a different line or on the other screen starts a separate check. Rebuild the watcher and
record fresh reports after this change. Old reports may have already combined unrelated lines.

Each MISSING needs one GONE for the same screen, word and full line. The same check can start again after GONE.
A second start before GONE, an unmatched GONE or a start still open at the end marks the route `NOT CHECKED`.
You can still inspect complete pairs on that route. The warning alone does not show that text was lost in the game.

Older watchers followed the word alone. A check could start on one screen or line and finish on another, so one
old event can give both warnings about unmatched records. Use the matching old reader for historical comparisons
and a fresh report from the current watcher for coverage.

A missing GUEST or MARK label or a missing MVP plate (AS in French and Spanish) needs review. The Item List
exception for abilities does not cover those plates in Fitting Room comparisons.

The game itself is not changed. It is not slowed down to its normal speed either: a route of a few minutes takes one to
three minutes.

## What you need

- An installed Linux package of the version to test (the folder with `setup.sh`).
- The check kit: a private folder with `jobs.json`, the recorded routes with their saves, and two files with the shapes
  of letters (`letters.txt`, `lettering.txt`). It holds game data, so it never goes into this repository.
- `g++`, `nm` and `ffmpeg`. No display is needed. SteamOS has no `g++`: run the first command below in the project's
  build container there, and the other two outside of it.

## How to run it

From the folder of the repository, with `KIT`, `PACKAGE` and `WORK` (an empty folder) set to your paths:

    g++ -std=c++20 -O3 -shared -fPIC -Iruntime -Itools/word_check -o "$WORK/watcher.so" \
        tools/word_check/window_watcher.cpp -ldl
    python3 tools/word_check/play_jobs.py --game "$PACKAGE" --watcher "$WORK/watcher.so" --work "$WORK" \
        --letters "$KIT/letters.txt" "$KIT/jobs.json"
    python3 tools/word_check/list_findings.py "$WORK/out" --lettering "$KIT/lettering.txt"

After a change of one page, give the names of its routes at the end of the second command, for example
`menu-shop menu-fitting`. A route that has a result in `WORK/out` already is skipped: use a new `WORK` for a new
version. Two players may work on the same `WORK` at the same time.

To see a moment where nothing is missing, give the job `"settings": {"WORD_CHECK_SHOTS": "8599,10559"}`: it then keeps
a picture of each of these picture numbers.

## How to read the result

The last command prints only what is new, and ends with 1 if there is something or a route was not checked:

    menu-shop-missing-3620.png  English
        low  Item Info  (60 pictures, 1 route)

`low` is the lower DS screen, `top` the upper one. Open that picture in `WORK/out` and look:

- **`NOT CHECKED`.** The route was not read or broke off. Its result says nothing: look at `stop` in its `.json`.
- **The word is not in 16:9.** Then it is a gap. Repair the page, or ask the owner whether it may stay out.
- **The word is there after all.** The reader did not know the letters or their size (see below).

A word that may stay out gets an entry in `allowed.txt`, with one reason and with the page it holds for. Known gaps that
are not repaired yet stand there too, marked `open = yes`; they are named at the end of each list. Take such an entry
out when the repair is in, so that the check notices if the gap comes back. `--show-allowed` prints how often each entry
was used; an entry that is never used any more can go.

## What it cannot see

- Pictures without letters: icons, bars, colours, figures.
- The slanted numbers beside HIT in the attack preview, and other numbers that `letters.txt` does not have.
- Words that are visible for less than a second, and pages that no route in the kit visits.
- A single small number beside a longer one: a missing 2 is not noticed while a 22 stands in 16:9.
- A missing word of two or three letters in a line whose longer words are there.
- Where a word stands. A word counts as found anywhere in the 16:9 picture, even if it belongs to something else.
- Headings are compared by shape only. One that 16:9 writes in another font is listed although it is there.

## The files

| File | What it does |
| --- | --- |
| `play_jobs.py` | Plays the routes and keeps the results. Refuses recordings that change an enemy. |
| `window_watcher.cpp` | Is loaded into the game, takes both pictures and writes the lists. |
| `word_reader.hpp`, `fonts.hpp` | Read letters by their exact shape; where the shapes come from. |
| `lettering.hpp` | Finds headings that the game has only as pictures. |
| `missing_words.hpp` | Compares the words and decides when one is missing. |
| `list_findings.py`, `allowed.txt` | Put the results together without what is already explained. |

Tests with made-up data: `tests/word_check_test.cpp` and `tests/test_word_check_findings.py`.

# Recorder

Writes down what the game does, one line for each second, to find the cause of slow moments and crashes.

An add-on for GTA San Andreas. It is part of [my custom GTA San Andreas mod set](https://github.com/Jorl17/gtasa-mods), the way in which I play the game. That repository lists all the parts.

## What you need

- GTA San Andreas **1.0 US** (`gta_sa.exe`). Other versions have other addresses, and Steam and Rockstar copies must be downgraded first.
- [Mod Loader](https://github.com/thelink2012/modloader) and an [ASI loader](https://github.com/ThirteenAG/Ultimate-ASI-Loader).

## Install

1. Install everything under "What you need".
2. Build the add-on, see "Build". There are no ready builds here yet.
3. Close the game and put the `.asi` file into a new folder in `modloader`, for example `modloader/Recorder/`.
4. Start the game. To remove the add-on, delete the file again.

I install my own setup with [App Recipes](https://github.com/Jorl17/app-recipes), my personal tool that puts a whole modded game together from a recipe. You do not need it for this add-on.

## How it works

AppRecipes.Recorder.asi 1.3.1: writes down what GTA San Andreas 1.0 US does, one line for each second and one for each event, so that a
question about the last minutes can be answered without another start of the game.

Next to this add-on:
    recorder.csv     one line for each second. The first line has the names of the columns.
    events.txt       icons that come and go on the map, missions, saves, long frames, places where CJ is moved, death, loading.
    pauses.txt       where the game was while a frame took very long: the functions on its stack, the innermost first, and
                     where the thread that reads models from the disk was at the same moment. When Windows is opening or
                     looking up a file, we also write its name.
                     We have to stop the game for a moment to read its stack, so we only do that when there is a file stacks.on
                     next to this add-on. Without it, we write only how long the frame took.
The files of the three games before have the numbers 1 to 3 in their names.

## Addresses

What we read, call or change in `gta_sa.exe` 1.0 US, with the names from the source:

| Address | Name | |
|---|---|---|
| `0x406560` | `LOADER_START` | the function of the thread that reads models from the disk |
| `0x553522` | `VISIBLE_CODE` | in CRenderer::AddEntityToRenderList: the address of the number of visible things, after mov eax |
| `0xA8B42C` | `SCRIPTS` |  |
| `0xB6F9CC` | `CAMERA` |  |
| `0xB7CB84` | `GAME_CLOCK` |  |
| `0xB7CD98` | `PLAYER` |  |
| `0xBA86F0` | `TRACES` |  |

## Build

`sh build.sh`, with the `bin` folder of [llvm-mingw](https://github.com/mstorsjo/llvm-mingw) (i686) in `PATH`.

Tests: `test_recorder.c`. The comment at the top of each one says how to run it.

## Licence

GNU General Public License, version 3, see [LICENSE](LICENSE). GTA San Andreas belongs to Rockstar Games, and the other mods to their authors. This project has no connection to them.

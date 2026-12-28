# Recorder

Writes down what happens while you play, one line for each second. It is a tool to find out afterwards why the game was slow, stood still or crashed. Nothing in the game changes.

This is one part of [my custom GTA San Andreas mod set](https://github.com/Jorl17/gtasa-mods), the way in which I play the game.

## What you need

- GTA San Andreas **1.0 US** (`gta_sa.exe`). If you have the Steam or the Rockstar version, downgrade it to 1.0 US first.
- [Mod Loader](https://github.com/thelink2012/modloader) and an [ASI loader](https://github.com/ThirteenAG/Ultimate-ASI-Loader).
- [llvm-mingw](https://github.com/mstorsjo/llvm-mingw), to build the add-on. There is no finished file to download yet.

## Install

1. Install everything under "What you need".
2. Download this repository and build the add-on, see [Build and tests](#build-and-tests). You get the file `AppRecipes.Recorder.asi`.
3. Close the game. Make a new folder in `modloader`, for example `modloader/Recorder`, and copy `AppRecipes.Recorder.asi` into it.
4. Start the game. When the add-on works, the file `recorder.csv` appears in the same folder and grows by one line each second.

To remove the add-on, delete that folder.

I normally install my whole game with [App Recipes](https://github.com/Jorl17/app-recipes), my personal installer. You do not need it here.

## How it works

We write three files next to the add-on:

- **`recorder.csv`** has one line for each second, with the frame rate, the longest frame, the time for each part of a frame, the position of CJ, the number of people, cars and visible things, the memory and more. The first line contains the names of the columns.
- **`events.txt`** has a line for each event: missions, saves, loading, death, long frames, icons that appear or disappear on the map, and moments in which CJ is moved to another place.
- **`pauses.txt`** contains the length of each very long frame. It can also contain where the game was at that moment, see below.

The files of the last three games stay there, with the numbers 1 to 3 in their names.

**Where a long frame came from.** For this we have to stop the game for a moment and read its stack, so it is off normally. To switch it on, make an empty file `stacks.on` next to the add-on. Then `pauses.txt` also contains the functions on the stack, with the innermost first, and what the thread that reads models from the disk was doing. When Windows was opening a file at that moment, you also find the name of the file there.

With [HDR Output](https://github.com/Jorl17/gtasa-hdr-output), the lines also contain the time that we waited for the graphics card.

### Addresses in gta_sa.exe 1.0 US

We read, call or change these addresses:

| Address | Name in the source | What it is |
|---|---|---|
| `0x406560` | `LOADER_START` | the function of the thread that reads models from the disk |
| `0x53E981` | `PART` | in Idle: the call of one part of a frame, whose time we measure |
| `0x53E9F9` | `PART` | in Idle: the call of one part of a frame, whose time we measure |
| `0x53EABF` | `PART` | in Idle: the call of one part of a frame, whose time we measure |
| `0x53EAD3` | `PART` | in Idle: the call of one part of a frame, whose time we measure |
| `0x53EB12` | `PART` | in Idle: the call of one part of a frame, whose time we measure |
| `0x53EC01` | `PART` | in Idle: the call of one part of a frame, whose time we measure |
| `0x553522` | `VISIBLE_CODE` | in CRenderer::AddEntityToRenderList: the address of the number of visible things, after mov eax |
| `0xA8B42C` | `SCRIPTS` | the list of running scripts |
| `0xB6F9CC` | `CAMERA` | the position of the camera |
| `0xB7CB84` | `GAME_CLOCK` | the time of the game in milliseconds |
| `0xB7CD98` | `PLAYER` | CWorld::Players[0].m_pPed |
| `0xBA86F0` | `TRACES` | the list of icons on the map |

## Build and tests

Put the `bin` folder of [llvm-mingw](https://github.com/mstorsjo/llvm-mingw) in `PATH` and run this in a shell such as [Git Bash](https://git-scm.com/downloads):

    sh build.sh

The test runs the add-on in a small stand-in for the game. You need only the folder with the built add-on. The three files are written there:

    test_recorder.exe <full path of the folder with AppRecipes.Recorder.asi>

## Licence

GNU General Public License, version 3, see [LICENSE](LICENSE). GTA San Andreas belongs to Rockstar Games, and the other mods belong to their authors. This project has no connection to them.

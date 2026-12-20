# The halves' question: row 1311's fixtures

An unmarked picture in the shape of a pair (2:1 to 3.6:1) is a side-by-side pair unless its halves are certainly two different pictures (`stereo_policy_picture_two_pictures()`, `src/picture/twopictures.cpp`).
These are the samples that question was measured on, one per file of row 1311's sets, as the layer makes them: the whole picture decoded, an odd last column left out, reduced to 512 pixels wide with Qt's smooth scaling, as 8-bit RGB.

- `samples/NAME.png`: the sample of each file, lossless.
- `manifest.tsv`: each sample's kind, verdict, its four counts and figure, and the size of the picture it was made from.
- `twopicturestest` checks every verdict and every count, by the file's name, and the rules no manifest can change: a real pair is never two pictures, and a flat picture of the set always is.
- `unmarkedwidetest` hands each sample to `Picture::fromImages()` as a picture with no mark on a 3D screen, through the public API only, so it also runs on a layer without the question (its red: on 1.25.0 every flat picture of the set is a pair).

## Kinds

| Kind | What it is | Rule |
|---|---|---|
| `pair` | A real side-by-side pair with no mark: lane 473y's sixteen (ORDER 504's reds), the edition's marked pairs with their marks stripped, two-camera renders of hard scenes, and variations of them (an eye turned or zoomed, noise, a colour cast, a cross-eyed order) | Never two pictures; shown as a pair |
| `pair-by-colours` | Two real pairs of lane 473y (a wood panel) whose halves have too little structure to compare, which the colour test takes for red-cyan pictures, as before row 1314 | Never two pictures; the colour test still decides them |
| `flat` | Two pictures side by side: ten flat drawings, banners, strips, a chart, a timeline, panorama crops, screenshots of a desktop, an editor, a terminal, two outputs, file manager lists, applications and pictures | Always two pictures; shown flat |
| `known-pair` | A file manager's icon grid (one folder icon repeated, so its halves match) and a wide list whose right half is blank (too little to compare) | A doubt, kept a pair; the person's "Not 3D" corrects it |
| `middle` | The hard middle: tiled, mirrored, two copies of one photograph, before and after, blank, nearly blank, noise | As measured |
| `red-cyan`, `red-cyan-missed` | Red-cyan pictures in the shape of a pair made from the pairs above; the first is found by the colour test, the others were not found by it before row 1311 either | The first stays found; the others are decided by their halves |

Every kind also has the same pictures saved as JPEG at quality 90, and the pictures timed for cost (3840x1080 and 12000x4000) are in it.

## Making them again

The full-size sets are rebuilt by the scripts of skill stereo-pictures (Sparky-OS/sparky-stereo-os, `skills/stereo-pictures/scripts/unmarked-wide/`, with `references/unmarked-wide-pictures.md`).
Then `twopicturessample OUT KIND:FILE...` (built with the tests) writes each sample to `OUT/samples` and its manifest row to standard output.
A change to the rule or to the reduction that moves a verdict fails `twopicturestest` by name; a deliberate change makes the fixtures again and says why in its commit.

## Credits and licences of the pictures the samples are made from

- Lane 473y's pairs: procedural textures and scenes made for the edition (GPL-2.0-or-later), and photographs by Robbie Sproule, CC BY 2.0 (the bark and the ground; the name of each such file says so).
- The edition's stereo wallpapers (`SparkyStereo*`): Daniel Ramos (Capitain Jack), GPL-2.0-or-later; `SparkyStereoStars` CC-BY-SA-4.0. The Welcome's `any-screen` picture: Daniel Ramos (Capitain Jack), GPL-2+ (sparky-stereo-welcome).
- sView's demo pictures (`demo.jps`, `demo_robot.jps`): Kirill Gavrilov, sView, GPL-3.0+.
- KDE's wallpapers in the strips, crops and the hard middle (each file's name says which): Mountain by Andy Betts, CC-BY-SA-4.0; EveningGlow by Ian Hex, LGPLv3; BytheWater by Maciej Wiklo, LGPLv3; Path, ColdRipple, summer_1am and OneStandsOut by Risto Saukonpää, LGPLv3; FallenLeaf by Martin Klapetek, LGPLv3; ColorfulCups by Dmitri Popov, LGPLv3.
- The ten flat drawings (`guide-drawing-*`, and `cost-guide-drawing-01-*` resized from the first): the edition's own guide drawings, made for Sparky Stereo OS's Spirula Studio guide.
- The two-camera renders (`pov-*`, `var-*`), the screenshots (`shot-*`), the banners, chart, timeline, blank and noise pictures and the red-cyan pictures: made for row 1311 with POV-Ray, the edition's own programs in a test session and the skill's scripts, GPL-2.0-or-later.

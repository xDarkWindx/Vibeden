# Fonts of the launcher-demo package

Inter, SIL Open Font License 1.1 (license text in `Inter-OFL.txt`, copied unmodified). The OFL header of Inter
declares no Reserved Font Name.

| File | Font | Source |
| --- | --- | --- |
| `Inter-Regular.ttf` | Inter, weight 400 (texts, buttons) | google/fonts, commit `3be84ecb1cb6f259e6766badc72d86fcb28f5232` (`main` on 2026-11-30): https://raw.githubusercontent.com/google/fonts/3be84ecb1cb6f259e6766badc72d86fcb28f5232/ofl/inter/Inter%5Bopsz,wght%5D.ttf (sha256 `29160a80ff49ddcab2c97711247e08b1fab27a484a329ce8b813d820dc559031`) and `.../ofl/inter/OFL.txt` |
| `Inter-Medium.ttf` | Inter, weight 500 (the hero title) | the same file |

google/fonts ships Inter only as a variable font, and a theme names one file per look, so each file here is a
static instance of it (a derived work, allowed by the OFL), made with fontTools 4.69.1:
`fontTools.varLib.instancer.instantiateVariableFont(font, {"wght": 400 or 500, "opsz": 14})`, then the name table
reduced to IDs 1 to 6 (IDs 16, 17, 21, 22 and 25 removed, STAT dropped) with family `Inter` for 400 and
`Inter Medium` for 500, so each file registers under its own family and the Medium one is never shadowed by the
Regular. Glyphs and metrics are those of the instance.

Results: `Inter-Regular.ttf` sha256 `659b25ba771f7803138f9c7d46248252abb7f102db9f2cb92a8efed12f056159`,
`Inter-Medium.ttf` sha256 `501c63e369de95ebaf18a52a77a20e7e635529726f63d10a4ba2b92b55bc94d7` (334 KiB each, TrueType
signature `00 01 00 00`, inside the 32 MiB limit of `src/yuzu/theme/package.cpp`).

The icons (`icons/*.png`) and the art (`art/*.png`) are drawn for this package (simple shapes), not taken from any
other project.

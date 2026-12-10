# Vibeden themes: guide for an AI agent

Paste this file into your agent. A theme is a folder with a `theme.json` (plus optional images and fonts). The
vocabulary below is closed: any other name, value or key is refused. The schema `theme-v1.schema.json`, shipped next
to this file, lists the same fields with a `description` and `examples` each.

Work in a loop: write the folder, run the validator (section 6), read each line it prints, fix, repeat until it
prints nothing and exits 0. The validator reports the first problem per run.

## 1. Folder and manifest

```text
my-theme/
  theme.json        required, UTF-8 JSON, at most 1 MiB, nesting at most 64
  art/*.png|jpg     optional images
  icons/*           optional icons
  fonts/*.ttf       optional fonts
```

Install by putting the folder inside the `themes` folder of the Vibeden data directory, then reload the themes
(explicit action) or restart Vibeden; the player picks it in Appearance.

Where packages live: only `classic` and the overlay packages are inside the executable. The official themes
(`studio`, `lounge`, `emuamp`, `launcher-demo`, `list-details-demo`, `lichii`) are folders in `themes/` next to the executable, copied there by the build. Lookup
order: the data directory's `themes/` first, then the one next to the executable; both go through the same checks.
A folder in the data directory with the ID of a shipped one replaces it (the log names both paths): copy the shipped
folder there and edit it. "Copy" in Appearance makes an editable copy under a new ID in the data directory. A saved
choice naming a package that is gone falls back to the layer's default, with a log line.

Top level keys (no others): `formatVersion` (must be `1`), `id`, `name`, `ui`, `library`, `overlay`. At least one
of `ui`, `library` and `overlay` is required.

- `id`: lowercase letters, digits and `-`. Unique within a themes folder. Not a built-in ID: `classic`,
  `overlay-padrao`, `neon`, `flat`, `compacto`, `vidro`.
- `name`: nonempty text shown to the player.
- The shipped `emuamp` (EmuAmp, `themes/emuamp/` next to the executable) is a full skin to copy from: `ui` with `nativeStatusBar: false`, panels with title
  bar art, `look` on every status leaf and button, LED images, the font files `fonts/VT323-Regular.ttf` and
  `fonts/DSEG7Classic-Regular.ttf` (OFL), a playlist-like `library` and an LCD `overlay`. Fullscreen shows only the
  game, as with any theme. Its cost in windowed mode is measured once on Windows and written here.
- The shipped `launcher-demo` (Launcher) is a launcher home to copy from: a 64 px rail of icon buttons (a `panel`
  with a nine-slice fill), a control band shown only while a game runs (`visibleWhen: running`, beside the game, not
  over it), a hero (200 px cover with `radius`, a 22 pt Medium title from `fonts/Inter-Medium.ttf`, Play), a strip of
  72 px icon cards (`cardSize`, an `icon` field, `artRadius`), "All games" and "Home" through `library-variant`, an
  overlay card, and Inter (OFL) as two static files. A transparent `package:` image with `grow` holds the free space
  where the layout should not stretch (the format has no spacer node). Left out on purpose: links to web pages (no
  URL command), a saves window and a shader cache eraser (not theme features), a single graphics menu (menus are
  not themed), a bar that hides itself over the game (the game is a native surface), a 30-sample "low" figure (`tail`
  shows the 1% low) and a checked state for the rail's icons.
- The shipped `list-details-demo` (List with details, `library` only; the interface stays Classic's) is a game list
  with a details side to copy from: a `list` of titles (a muted SemiBold row field), and in `details` a `stack` of the
  screenshot (cover, then package art as fallback) with the small cover in its lower right corner, the title, two
  lines of metadata with `icon` and `prefix` (`Players: `), the rating as `format: "stars"` with a half glyph, the
  synopsis and Play; Barlow (OFL) as two static files. Fields a game lacks disappear with their icon and prefix. Left
  out on purpose: a system logo (Vibeden has one platform), video (not in the format) and an animated highlight of
  the selected row (the list's own selection already marks it).
- The shipped `lichii` (Lichii, interface and library) is a port of the Lichii launcher's look (zortos293/lichii) to
  copy from: a frameless window (`nativeFrame: false`, a `dragWindow` top bar with the `window-*` buttons), the
  screenshot as a backdrop under `gradient` scrims, a hero (platform chip, play time, Cal Sans title, Play and the
  game menu, the game's icon `whenMissing` the art), a library header with `dropdown` sort and card size, square icon
  cards with a `cardLook` ring and glow, a themed search, its `settings` window, and Lichii's whole Qt sheet as
  `style.sheet` with its palette as `sheetTokens` (Lichii's dark palette; its light mode is not ported). Fonts Lexend
  and Cal Sans (OFL), icons Phosphor (MIT); `SOURCES.md` in the folder names the origins.
- Picking the interface of a package that also has `library` or `overlay` layers (View → Themes or Configure → UI)
  takes those along once, each on its defaults; afterwards each layer changes on its own.
- `ui` is the window layer; its layout must contain exactly one `libraryHost` node, and may hold one `gameSurface`
  and one `overlay`.
- `library` is the game list layer; its layout must contain exactly one `collection` node.
- `overlay` is the performance overlay shown over the game (section 8); it has no layout nodes.

A layer has these keys (no others): `style`, `layout`, `variants`, `breakpoints`, `options`, and in `ui` only
`nativeStatusBar`, `nativeMenuBar`, `nativeFrame` and `settings`. `variants`, `breakpoints` and `options` need a `layout`. A layer may have only `style` and no
`layout`. `nativeStatusBar: false` hides the window's own status bar while the interface is applied (the player's
"Show Status Bar" shows unchecked and disabled, and comes back with the next theme); default `true`.
`nativeMenuBar: false` hides the window's own menu bar while the interface is applied (toggleable anytime with
`Ctrl+M` or the `toggle-menu-bar` command, and restored by the next theme); default `true`.
`nativeFrame: false` draws the main window without the system title bar while the interface is applied (not while a
game runs; it comes back with the next theme); the layout then carries the `window-minimize`, `window-maximize` and
`window-close` commands and a container with `dragWindow: true` to move the window (double click maximizes); the
window keeps resize edges. Default `true`.

`settings` (UI layer only) rearranges the settings window around its same pages, all keys optional, no others:
`cover` (boolean: frameless, over the whole main window, as a page of it), `sidebarWidth` (120 to 480), `title`
(text over the categories), `back` (`{label, icon}`, at least one: a sidebar button that applies and closes, like
OK), `search` (`{placeholder, icon}`: a field that hides the categories and pages without a matching caption) and
`categories`, keyed by `general`, `system`, `cpu`, `graphics`, `audio`, `controls`, each `{label, subtitle, icon}`
(the label replaces the category's name; the subtitle shows under the heading while it is open). Icons are
`package:<path>` PNG or JPEG. The sheet styles it by object name: `settingsSidebar`, `settingsMain`, `settingsBack`,
`settingsTitle`, `settingsSearch`, `settingsHeading`, `settingsSubtitle`, and the dialog has the property
`themeSettings`. OK, Cancel and Apply behave as without a theme.

## 2. Layout nodes

A layout is a tree of nodes, at most 256 nodes and 16 levels. Every node is an object with a `type`. Common keys,
all optional: `id` (lowercase letters, digits, `-`; unique in the layout), `grow` (integer 0 to 32767, share of the
free space), `visible` (boolean), `minSize` and `maxSize` (`[width, height]`, integers 0 to 32767, 0 means none).
UI layer only: `visibleWhen`, `idle` (no game running), `running` (a game runs, in the window or detached) or `always`
(default); it narrows `visible`, and patches change it like `visible`.

| type | layer | extra keys |
| --- | --- | --- |
| `row`, `column`, `stack` | both | `children` (nonempty array of nodes), `gap`, `padding` (integers 0 to 32767), `dragWindow` (boolean: pressing on the container's free area moves the window; double click maximizes) |
| `gradient` | both | `stops` (required: 1 to 16 `[position 0 to 1, "#RRGGBB[AA]"]`, positions not going backwards), `direction` (`vertical`, default, or `horizontal`), `dither` (boolean: ±1 noise against banding). A painted scrim that lets the mouse through; in a `stack` it lies over what comes before it |
| `actions` | both | `items` (nonempty array; each item a command or `{"command": …, "label": …}`, `label` the button text, up to 24 bytes, the tooltip keeping the action's text), `presentation`, `emphasis`, `buttonLabel` and `buttonIcon` (with `presentation` `menu` or `dropdown`: the button's text, up to 24 bytes, and a `package:<path>` image; an icon alone makes an icon button); in `ui` also `look` (below) with `pressedFrame` |
| `hints` | both | none (controller hints bar) |
| `libraryHost` | ui | none; exactly one |
| `gameSurface` | ui | none; at most one. In the single window the running game is drawn here and the rest stays. It is a native window that covers anything on top: a `stack` holding it has no other child. It and every ancestor must stay shown while the game runs: `visible: false` or `visibleWhen: idle` on any of them is an error, in the base layout and in every variant, option and breakpoint. Without it the game takes the whole window, and fullscreen always shows only the game |
| `panel` | ui | `id` (required), `children` (nonempty), `title`, `collapsible`, `closable`, `frame`, `titleBar`, `gap`, `padding`. A column of children under a title bar: `title` (text as written, up to 128 bytes), "_" (`collapsible: true`: collapsed shows only the title bar) and "×" (`closable: true`: hidden until View → Themes → Panels shows it again). The player's state is saved per package. `frame` is a nine-slice like the style's (section 4); the bar and children sit inside its cuts. `titleBar`: `background` and `text` (`#RRGGBB[AA]`), `height` 12 to 96, `frame` (nine-slice art of the whole bar; with it `background` fills only behind the title, so the art's stripes stop at the text), `glyphs` (`collapse`, `close`: `package:<path>` images for "_" and "×") and `look` (of the title). A collapsible or closable panel cannot hold `gameSurface` or `libraryHost`. `maxSize` caps it (an EmuAmp-like top strip) |
| `status` | ui | `field` (required), `label`, `states`. One figure, refreshed every 500 ms while on screen (never per frame); without a value (no game) a dash. `label` is text before it (up to 64 bytes). `field`: `gameTitle`, `activeTime`, `buildName`, `backend`, `dockedMode`, `scale`, `resolution`, `fps`, `frameTime`, `speed`, `vram`, `vramFree`, `ram` (the emulator's memory), `ramFree` (free in the system), `cpu` (the emulator's share), `clock`, `controller` (player 1's type, or Keyboard), `battery` (four bars, "Charging"; Keyboard without a controller; the input layer gives levels, not a percent) and `shaderState`: a light, in priority `stall` (a draw waited for a pipeline compile in the last half second), `compiling` (pipelines building), `cache` (the disk cache loads, or loaded less than 5 s ago), `idle`. `states` (shaderState only) gives each `{text, color, image}`; `{n}` in the text is the count; `image` (`package:<path>`) replaces the painted light at the text's height. `look` (below) |
| `setting` | ui | `key` (required), `look` (`font`, `size`, `color` only). One emulator setting the player changes from the theme, in any container (a `panel` too, not `details`): an enum is a combo, a range a slider with its value beside it. The label is the emulator's text, with "(this game)" while a change goes to the running game's own configuration. Opening the theme, switching themes, a preview and the theme following a change made elsewhere never write; only the player's change does, through the same operation as the native status bar control, so both always show the same value. `key`: see "Settings" below; another key is an error with its JSON path |
| `overlay` | ui | none; at most one. The performance overlay (section 8, same blocks and style) sits here instead of floating over the game, while a game runs and View → Show Performance Overlay is on |
| `collection` | library | `view` (required), `rowFields`, `cardRows`, `artRadius` (grid and carousel: corner radius 0 to 64 of each card's art), `cardLook` (grid and carousel, below), carousel keys; exactly one |
| `search` | library | `placeholder` (up to 64 bytes), `icon` (`package:<path>`, inside the field on the left), `shortcutHint` (boolean: a "Ctrl F" key cap inside the field on the right). With any of them the field drops its filter label, result count and close button |
| `details` | library | `children` (optional), `gap`, `padding`. Children may only be `row`, `column`, `stack`, `text`, `image`, `actions`. Without children: title, synopsis, play time, play button |
| `text` | library | `field` (required unless `text`), `look` (below), `format`, `count`, `glyphs`, `icon`, `prefix`, `suffix`, `fallback`, `text` (below; not on row fields) |
| `image` | library | `sources` (required), `fit`, `align`, `effects`, `radius` (0 to 64: corners of the picture as drawn), `opacity` (0 to 1), `transition` (0 to 1000 ms: the new art cross-fades over the old), `whenMissing` (the ID of another image: this one shows only while that one has no art for the selected game) |

`look` (UI layer, on `status`, `actions` and `titleBar`), all keys optional, no others: `font` (a family name or a
font file of the package, as `style.font`; the file is registered once per applied interface and released on the next
change, and one that does not load is logged while the layer's font stays), `size` (points, 6 to 48), `color` and
`background` (`#RRGGBB[AA]`), `frame` (nine-slice drawn behind; the text sits inside its cuts), `padding` (0 to 64),
`align` (`left`, `center`, `right`); `actions` also take `pressedFrame` (a pressed or checked button) and refuse
`align` (buttons center their text); buttons with a look `frame` share the group's width. In `library`, `look` goes on
`text` (`font`, `size`, `color`, `align`, which may also be `[horizontal, vertical]` with `top`, `center` or `bottom`:
where the text sits in a box taller than it, from `grow` or `minSize`) and on a row field (`font`, `size`, `color`: its color when the entry is not
selected; a selected one keeps the text that reads on its fill); a font file there is registered with the library
layer, and a line of fields takes the height of its tallest font.

Closed values:

- Commands (`actions.items`): `open-file`, `add-directory`, `settings`, `play`, `properties`, `filter-favorites`,
  `sort-title`, `sort-playtime`; emulation: `fullscreen`, `restart`, `stop`, `pause-toggle`, `speed-toggle` (the
  speed limit), `screenshot`, `mute-toggle`, `toggle-menu-bar`; library: `game-menu` (the selected game's context
  menu, under its button), `sort-default` (scan order), `platform-all`, `platform-switch2`, `platform-switch1`,
  `card-size-small`, `card-size-medium`, `card-size-large` (75%, 100%, 125% of the layout's card size); window:
  `window-minimize`, `window-maximize`, `window-close`, and the window's own menus `menu-file`, `menu-emulation`,
  `menu-view`, `menu-tools`, `menu-multiplayer`, `menu-help` (a button that opens that menu). The sort, platform and
  card size commands are exclusive checkable groups. Each is the window's own action: its button is disabled when the menu
  item is (no game running, for example). `panel-toggle:<id>` (UI layer only) collapses and expands the panel `<id>`
  of the same layout; it is an error when the layout has no such panel. `library-variant:<name>` (library layer
  only) makes `<name>` the active library layout, the choice the player's menus make and save; it is an error when
  the layer has no such variant. To come back to the base layout, declare it as a variant too (`"home": []`).
  `settings-menu:<id>` (UI layer only) opens a menu with the `setting` leaves of the panel `<id>` of the same layout,
  in declared order: an enum is a submenu with the value checked, a range a slider. It is an error when the layout has
  no node `<id>`, when that node is not a `panel` or when the panel holds no `setting`. One panel feeds both: shown,
  it is the surface; with `visible: false` it only feeds the menu.
- Settings (`setting.key`), with type and scope; the scope of each is global, or the running game's own configuration
  while it uses one (the label then says "(this game)"):

  | key | type | values |
  | --- | --- | --- |
  | `video.antialiasing` | enum | the emulator's anti-aliasing methods (None, FXAA, SMAA) |
  | `audio.volume` | range | 0 to 200, step 1, page 5; choosing a volume unmutes, like the native slider |
  | `video.vsync` | enum | the present modes the active renderer and Vulkan device offer, as in Configure, Graphics; off with the reason under the Null renderer; a mode this device lacks shows as "(not supported here)" and is not written; applied when the swapchain is next created |
- `presentation`: `buttons` (default), `menu`, `iconButtons`, `dropdown` (one button labelled with the checked
  item's label; its menu lists the items, the checked one marked). `emphasis`: `normal` (default), `primary`.
- `collection.view`: `tree`, `list`, `grid`, `carousel`.
- Carousel only (refused with another view): `focusAnchor` 0 to 1 (default 0.5), `neighborScale` 0.05 to 1 (default
  1), `overlap` 0 to 0.95 (default 0), `visibleNeighbors` integer 0 to 12 (default 5), `tilt` and `tiltStep`
  -45 to 45 (default 0). Out of range values are clamped with a warning (the validator does not print warnings; only
  the app logs them). A carousel with any of these keys off
  its default draws no frame, scrollbar or background of its own, so the layer's art shows behind the cards.
- `cardSize` (grid and carousel): the width in pixels of each card's art, 32 to 512 (the art is 3:4), or `fit`
  (carousel only): the card is as tall as the strip and its art shrinks to leave room for the fields, following the
  window. Omitted, the player's game icon size (Configure, UI; at least 96) sets it. Carousel neighbors shrink from
  the focused card.
- `cardRows`: boolean, draws rows as cards.
- `rowFields`: up to 16 objects `{field, line, align, size, look}`. `field`: `title`, `programId`, `fileType`, `size`,
  `playTime`, `icon`, `ordinal`. `line`: 1 or 2. `align`: `start` or `end`. `size`: 16 to 64, only for `icon`.
  In a grid or carousel, an `icon` field makes each card's art the game's square icon instead of the cover (its
  `size` does not apply there: `cardSize` sets the art).
- `text.field`: `title`, `description`, `playTime`, `programId`, `fileType`, `size`, `ordinal`, `developer`,
  `publisher`, `genre`, `releaseDate`, `players`, `rating`, `platform` (`Switch 2` or `Switch 1`, from the program
  ID), `gameCount` (the games shown, `1 game` or `N games`, also without a selection). `description` and the last six come from local metadata
  (`developer` also from the game package), in the text source order the player sets in Configure > UI; the node
  disappears when the game has none. `rating` shows on a five-point scale with one decimal (`4.5/5`, `5/5`).
- `text.format`: `stars` (on `rating` only; another field is an error) draws `count` glyphs (3 to 10, default 5;
  outside, the nearest bound with a warning) instead of `4.5/5`, colored by `look`. `glyphs` `{full, half, empty}`,
  each optional (1 to 16 bytes; default `★`, none and `☆`; another key is an error): without `half` the rating rounds
  to the nearest whole star, with it to the nearest half. `count` and `glyphs` need `format`.
- `text.format: "duration"` (on `playTime` only) shows `8h 14m` or `14m`, empty for a game never played.
  `text.suffix`: the package's fixed text after the value (1 to 64 bytes). `text.fallback`: the text shown while a game
  is selected and the field is empty (1 to 64 bytes; "Not played yet"). `text.text`: a fixed text (1 to 128 bytes,
  such as a heading), instead of `field`, `format` and `fallback`.
- `cardLook`: `{fill, hoverFill, selectedFill, ring, glow, ringWidth, padding}`, all optional: the card's fill at
  rest, hovered and selected, the selected card's ring (`ringWidth` 0 to 8) and its glow, colors `#RRGGBB[AA]`, and
  `padding` (0 to 32) between the card's edge and its art. It replaces the drawn card the player's colors make.
- `text.icon`: a `package:<relative path>` PNG or JPEG drawn left of the text at its line height; `text.prefix`: the
  package's fixed text before the value (up to 64 bytes, not translated, like action labels). Both disappear with the
  field. A missing or invalid icon file refuses the package at load, like the other `package:` images.
- `image.sources`: nonempty array tried in order; each is `cover`, `screenshot`, `logo`, `icon` (the game's own art) or
  `package:<relative path>` (a file in the theme folder). Within each name the player's image source order picks
  between their files, the scraper's and the game package (only `icon`). When none exists for the selected game the
  node takes no space, its gap included, like an empty `text`; end the list with a `package:` file to keep the space.
- `image.fit`: `contain` (default) or `cover`. `image.align`: `start`, `center` or `end`, or `[horizontal, vertical]`.
- `image.effects`: up to 8, applied once when the image is decoded: `{"type":"fade","sides":[...],"width":N}`,
  `{"type":"fog","color":"#RRGGBB[AA]","sides":[...],"width":N}`, `{"type":"dim","amount":0 to 1}`. `sides` are
  `left`, `right`, `top`, `bottom`; `width` is an integer 0 to 512.

## 3. Variants, breakpoints, options and patches

A patch is `{"target": "<node id>", "set": {...}}`. `set` takes any key valid on that node, except `id`, `type` and
`children`; `order` is also accepted on a container: the IDs of all its children, each once, in the new order.

- `variants`: object of up to 16 names. A value is a list of patches, or `{"layout": <node>}` replacing the layout.
- `breakpoints`: up to 8 objects `{maxWidth, minAspect, maxAspect, patches}`; at least one of the three conditions.
  `maxWidth` is an integer 1 to 32767; the aspects are width divided by height, 0.01 to 1000.
- `options`: an object of up to 16 groups keyed by ID. A group is `{name, default, choices}`; `choices` is an object
  of 1 to 16 entries keyed by ID, each `{name, patches, style}` (all optional). `default` must name a choice. The player picks one
  choice per group. Two groups may not change the same property of the same node, or the same style key.

Order of application: layout, variant, option groups in declared order, breakpoint.

## 4. Style

`style` goes in a layer (or in an option choice, partially). Keys, all optional, no others:

- Colors: `surface`, `surfaceAlt`, `border` accept `#RRGGBB` or `#RRGGBBAA`; `text`, `accent`, `focus`, `textMuted`
  accept `#RRGGBB`; `scrim` needs `#RRGGBBAA`; `accentGradient` is two `#RRGGBB`; `accentFrom` is `cover`.
- `radius` 0 to 64, `focusGlow` 0 to 64 (integers), `density`: `compact`, `normal`, `large`.
- `font`: a family name, or a font file path in the folder ending `.ttf`, `.otf`, `.ttc`, `.woff` or `.woff2`.
- `icons`: object of command ID to a relative path in the folder (PNG, JPEG or plain SVG).
- `frame`: `{"image": "package:<path>", "slice": [top, right, bottom, left]}`, slices 0 to 4096.
- `sheet`: `package:<path>.qss`, a Qt style sheet of the package (at most 1 MiB) applied after the style's own
  rules, to the whole application for `ui` and to the library for `library`. `url(<relative path>)` names a package
  image (PNG, JPEG or plain SVG); `@name@` takes the color `sheetTokens` gives it (`#RRGGBBAA` becomes `rgba()`).
  `sheetTokens`: up to 256 names (1 to 64 of a-z, A-Z, 0-9, `-`) to `#RRGGBB[AA]`; an option choice's style may set
  other values, which is how a light and a dark palette share one sheet. `@import`, a token no style of the layer
  names, a url outside the package or a missing image refuses the package. Built-in packages carry no sheet.
- UI layer only: `widgetStyle` (`native`, `fusion`, `windows`; omitted, `fusion` when the style sets `surface` or
  `text`, since native Windows styles ignore those colors on panes and tab pages, and `native` otherwise), `fontAntialias` (boolean), `background`
  (`{"image": "package:<path>", "fit": "contain|cover"}`), `iconSet` (`default`, `colorful`, `dark`,
  `colorful-dark`, `midnight-blue`, `colorful-midnight-blue`), `statusChips` (keys `renderer`, `gpu-accuracy`,
  `dock-mode`, `filter`, `aa`, `volume`; each `{border, text}` with `#RRGGBB[AA]`, at least one).

## 5. Resources

- Local files only, inside the theme folder. No URLs, absolute paths, `..`, backslashes or drive letters. Links that
  leave the folder are refused. A missing file is an error.
- Images: PNG or JPEG, at most 4096 pixels per axis, at most 16 MiB. `style.icons` also accepts plain SVG (no DOCTYPE
  internal subset). Use `package:<path>` in `image.sources`, `frame.image` and `background.image`; icons are written
  as the bare relative path.
- Fonts: at most 32 MiB, extension and file header must match.

## 6. Validate

```text
vibeden --validate-theme <folder>
```

`vibeden.exe` is a GUI program, so the shell does not wait for it. In cmd use `start /wait vibeden --validate-theme
<folder>`, or pipe it (`vibeden --validate-theme <folder> | more`). In PowerShell use `Start-Process -Wait`, or pipe
it to `Out-String`. Otherwise the prompt returns before the output and `%ERRORLEVEL%` / `$LASTEXITCODE` are
unreliable.

It opens no window and uses the same loader as the application. Output is one line per problem, three fields
separated by a tab: `file<TAB>json-path<TAB>message`. The path looks like `$.library.layout.children[1].sources[0]`;
the message names the accepted values. No output means the theme loads.

| exit code | meaning |
| --- | --- |
| 0 | valid |
| 1 | the theme is refused; the line says where and why |
| 2 | the folder is missing, not a directory, or no folder was given |

## 7. Examples

Three complete manifests. Each passes the validator without any image files.

Left rail: the top bar actions moved to a left column, three buttons folded into a menu, search under the grid, and
a variant that turns the grid into a carousel.

```json
{
  "formatVersion": 1, "id": "left-rail-demo", "name": "Left rail demo",
  "ui": {"layout": {"type": "row", "children": [
    {"id": "rail", "type": "column", "gap": 8, "padding": 8, "minSize": [160, 0], "children": [
      {"id": "commands", "type": "actions", "items": ["open-file", "add-directory", "settings"]},
      {"id": "filters", "type": "actions", "presentation": "menu",
       "items": ["filter-favorites", "sort-title", "sort-playtime"]}]},
    {"type": "libraryHost", "grow": 1}]}},
  "library": {
    "layout": {"type": "column", "children": [
      {"id": "games", "type": "collection", "view": "grid", "grow": 1},
      {"id": "find", "type": "search"}]},
    "variants": {"carousel": [{"target": "games", "set": {"view": "carousel"}}]}}
}
```

Showcase: logo and synopsis on the left, screenshot fading into the background on the right, a carousel strip
below and a controller hints bar. Missing art is skipped; the title always shows.

```json
{
  "formatVersion": 1, "id": "vitrine-demo", "name": "Showcase demo",
  "library": {
    "style": {"surface": "#0f1115", "text": "#f2f2f2", "accent": "#e0a030", "scrim": "#00000099"},
    "layout": {"type": "column", "children": [
      {"type": "row", "grow": 3, "children": [
        {"type": "column", "grow": 1, "padding": 24, "children": [
          {"type": "image", "sources": ["logo"], "fit": "contain", "align": "start"},
          {"type": "text", "field": "title"},
          {"type": "text", "field": "description"}]},
        {"type": "image", "grow": 1, "sources": ["screenshot", "cover"], "fit": "cover",
         "effects": [{"type": "fade", "sides": ["left", "bottom"], "width": 160}]}]},
      {"type": "collection", "id": "strip", "view": "carousel", "grow": 2,
       "focusAnchor": 0.5, "neighborScale": 1, "overlap": 0, "visibleNeighbors": 4},
      {"type": "hints"}]}}
}
```

Classic with its own colors: the classic layout, and a `colors` option in the UI layer that swaps the style (the
player chooses one in Appearance). The library layer offers grid and carousel variants, and the overlay layer a
compact two column panel with a size option.

```json
{
  "formatVersion": 1, "id": "classic-colors", "name": "Classic with colors",
  "ui": {
    "layout": {"type": "libraryHost"},
    "options": {"colors": {"name": "Colors", "default": "system", "choices": {
      "system": {"name": "System", "style": {"iconSet": "colorful"}},
      "light": {"name": "Light", "style": {"iconSet": "default", "surface": "#f0f0f0", "text": "#000000",
        "accent": "#314fef", "focus": "#314fef", "surfaceAlt": "#f5f5f5", "border": "#828790", "radius": 4}},
      "dark": {"name": "Dark", "style": {"iconSet": "dark", "surface": "#31363b", "text": "#eff0f1",
        "accent": "#3daee9", "focus": "#3daee9", "surfaceAlt": "#2c2f32", "border": "#54575b", "radius": 2}}}}}},
  "library": {
    "layout": {"type": "column", "children": [
      {"id": "games", "type": "collection", "view": "tree", "grow": 1},
      {"type": "search"}]},
    "variants": {
      "grid": [{"target": "games", "set": {"view": "grid"}}],
      "carousel": [{"target": "games", "set": {"view": "carousel"}}]}},
  "overlay": {
    "blocks": ["fps", "frametime", "graph", "tail", "vram"], "columns": 2, "anchor": "topRight",
    "style": {"background": "#202020e6", "radius": 4, "text": "#f0f0f0", "fps": "#3daee9"},
    "options": {"size": {"name": "Size", "choices": {"normal": {}, "small": {"scale": 0.8}}}}}
}
```

## 8. Overlay layer

`overlay` styles the performance overlay over the game. It only picks and styles the overlay's own figures; it adds
no metric. Keys (no others): `blocks` (required), `columns`, `graphPosition`, `anchor`, `margin`, `scale`, `font`,
`style`, `variants`, `options`.

- `blocks`: nonempty ordered list, each at most once: `header` (time up), `fps` (current, min, avg, max),
  `frametime`, `graph` (FPS line), `threads` (front, back, render, worker, fence, game), `tail` (1% low and
  >40 ms/min), `settling`, `shaders`, `vram` (with a bar), `policies` (count), `stats`, and the computer's: `ram`
  (the emulator's memory), `ramFree` (free in the system, of the total), `cpu` (the emulator's share of all
  processors), `vramFree` (budget less use). Any other name is refused. The built-in `overlay-padrao` does not show
  the last four; one system call each, every 500 ms, only while one of them is shown.
- `columns`: 1 (default) or 2; with 2, `fps` and `frametime` share one row. `graphPosition`: `inline` (default,
  graph in the vertical stack), `left` or `right` (graph beside the other blocks, taking the panel's full height).
  `anchor`: `topLeft` (default), `top`, `topRight`, `left`, `right`, `bottomLeft`, `bottom`, `bottomRight`. `margin`
  0 to 256 (default 10), `scale` 0.5 to 2 (default 1), `font` a family name (no file).
- `style`, all optional: `background` (`#RRGGBB[AA]`, no blur), `border` `{color, width 0 to 8}`, `radius`,
  `padding`, `gap` (0 to 32), `glow` `{color, radius 0 to 32}` (drawn once per size), and the colors `text`,
  `label`, `graph`, `fps`, `frametime`, `good`, `warn`, `bad` (`#RRGGBB[AA]`).
- `variants` (up to 16) hold any of the keys above; `options` groups work as in section 3, each choice
  `{name, ...keys above}`; two groups may not change the same key or style key.
- Numbers out of range are clamped with a warning, as elsewhere. The player can still hide blocks and move the panel
  (View, Themes, Overlay); that is saved per package, over what the package declares.

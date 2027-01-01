# Skins

A skin sets how Gallium looks: its colours, font, corner radii, line
widths, and how knobs, sliders, buttons, selectors, node titles, ports,
cables, the canvas grid and delete buttons are drawn. It never changes where anything is or how big
it is. Every control stays where it is and works the same in every skin.

![Four of the built-in skins](images/skins.png)

## Choosing a skin

Click **Settings**, at the top right, and pick one under **Skin**.

![The Settings window](images/settings.png)

Gallium remembers your choice for every project and every instance of
the plugin. It's a setting on your computer, not part of a patch.

Gallium comes with sixteen skins. Five are listed first:

| Skin | Look |
|---|---|
| **Dark** | The default. Neutral greys, rounded shapes, outlined buttons, wheel knobs. |
| **Midnight** | Near-black with a blue cast, softer outlines and glossier controls. |
| **Light** | White nodes on a pale canvas. |
| **Classic** | Gallium's original look: the system font, thick arc knobs, flat controls. |
| **Neon** | Cyan and magenta on deep violet, glowing cables, a ruled canvas. |

The other eleven are under **More skins**, at the bottom of the built-in
skins in the list:

![The eleven skins under More skins](images/more-skins.png)

| Skin | Look |
|---|---|
| **Arcade** | Chunky 8-bit pixel type in primary colours on navy: square corners, pie knobs, diamond handles, stepped cables. |
| **Blueprint** | White linework on drafting blue: graph-paper canvas, gauge knobs, outlined parts, right-angled cables. |
| **Candy** | Pastel pink, mint and lilac on white: extra-round corners, pie knobs, pill buttons, hanging cables. |
| **DAWdle** | Gallium's ancestor, faithfully unlovely: lime-green boxes on flat grey, black title bars and fields, thin white cables, the system font, no corners or shading. |
| **Ember** | Charcoal and glowing coals: orange and red on near-black, vintage dials, fader caps, glassy buttons, glowing ports. |
| **Forest** | Moss, bark and lichen: soft rounded type, pill buttons, ring handles, cables that hang like vines. |
| **Hardware** | Grey aluminium faceplate and black dials, like a rack unit: condensed type, bevelled buttons, fader caps, hanging cables. |
| **Monochrome** | Black and white only: hairline shapes, flat buttons, straight cables, underlined selectors. |
| **Paper** | Ink on cream graph paper, in a typewriter face: thin outlines, ring handles, drooping cables. |
| **Synthwave** | A neon sunset: hot pink and orange over deep purple, LED-dot knobs, glassy buttons, glowing ports, slanted grid. |
| **Terminal** | Green phosphor on black, in a monospaced face: thin gauges, outlined buttons, circuit-board cables. |

## Making your own

1. Pick the skin closest to what you want.
2. In **Settings**, click **Duplicate…** and give it a name. Gallium
   saves a copy with every setting written out, and offers to open it.
3. Edit the file in any text editor. **Gallium updates each time you
   save it**, so you can keep both side by side.

To open it again later, select it in Settings and click **Edit file**.

A skin file only needs the settings it changes. This one is Midnight
with orange accents:

```json
{
  "format": "gallium-skin",
  "name": "Ember",
  "base": "Midnight",
  "colours": {
    "accent": "#ff8a3d",
    "value": "#ff8a3d",
    "toggleSelected": "#ff8a3d",
    "cable": "#ffb070"
  }
}
```

Anything a skin leaves out comes from its `base` skin, or from Dark if
it has no `base`. A `base` can be a built-in skin or one of your own.

If Gallium can't read part of a skin (a misspelt key, a colour it can't
parse, a number out of range), it skips that part, uses the rest, and
shows what's wrong at the top right. Hover over the message to see every
problem. If you save a file that isn't valid JSON, the last good version
stays on screen until you fix it.

## Where skins are kept

Your skins are the `.json` files in the **Gallium/Skins** folder in your
Documents folder. **Open folder**, in Settings, opens it.

| System | Folder |
|---|---|
| Windows | `Documents\Gallium\Skins` |
| macOS | `~/Documents/Gallium/Skins` |
| Linux | `~/Documents/Gallium/Skins` |

## Sharing skins

A skin is one file, so you can send it to anyone. To use a skin someone
sent you, click **Install…** in Settings and choose it. Gallium
copies it into your skins folder and switches to it. You can also just
put the file in the folder yourself.

If the skin uses its own font files (see `font` below), send those with
it, in the same folder. Install copies them too.

## Format

A skin file is a JSON object. Only `format` is required.

| Key | What it is |
|---|---|
| `format` | Always `"gallium-skin"`. |
| `version` | `1`. |
| `name` | The name shown in Settings. Defaults to the file name. |
| `author`, `description` | Optional. For people reading the file. |
| `base` | The skin this one starts from: a built-in or one of yours, by name. Defaults to Dark. |
| `font` | The typeface; see below. |
| `colours` | Colours, by role. |
| `categories` | Node title colours, by kind of node. |
| `shape` | Corner radii, line widths and other sizes. |
| `style` | How certain things are drawn. |

Colours are written `#rrggbb`, or `#rrggbbaa` with transparency
(`#00000080` is half-transparent black). Basic colour names such as
`"white"` also work.

### font

| Key | Default | What it does |
|---|---|---|
| `family` | `Inter` | One of the fonts that come with Gallium (below), `"System"` (your system's default), or the name of any font installed on your computer. |
| `file` | | A `.ttf` or `.otf` file next to the skin file, used in place of `family`. |
| `boldFile`, `italicFile` | | Bold and italic versions of `file`. Without them, `file` is used for everything. |
| `mono` | | The font for the text view. Empty means your system's monospaced font. |

A font named by `family` has to be installed on each computer that uses
the skin. A font given as a `file` travels with the skin, so check its
licence lets you share it.

These fonts come with Gallium, so a skin can use them on any computer:

| `family` | Feel |
|---|---|
| `Inter` | Clean and neutral (the default) |
| `Rajdhani` | Squared-off and technical |
| `Space Mono` | Monospaced, like a typewriter or terminal |
| `Silkscreen` | Blocky 8-bit pixel type, in capitals |
| `Barlow Condensed` | Narrow and industrial, like hardware labels |
| `Varela Round` | Soft and rounded |

### colours

| Key | Default | Used for |
|---|---|---|
| `window` | `#1b1b1f` | Window background, behind the toolbar and panels |
| `canvas` | `#141417` | Node canvas background |
| `grid` | `#2a2a33` | Canvas grid dots or lines |
| `gridMajor` | `#383843` | Every Nth grid dot or line (see shape.gridMajorEvery) |
| `panel` | `#1c1c22` | Macro bar and graph explorer background |
| `panelBorder` | `#333340` | Edges of the macro bar and explorer |
| `card` | `#26262d` | Macro cards in the macro bar |
| `text` | `#eeeef2` | Main text, and the faint logo behind the canvas |
| `textSecondary` | `#c4c4cc` | Port names, captions, secondary text |
| `textDim` | `#85858f` | Hints, status text, section headers, knob and slider captions |
| `accent` | `#4fa3e0` | Focus outlines, ticked checkboxes, accents |
| `accentText` | `#ffffff` | Text drawn on an accent-coloured fill |
| `warning` | `#e0a030` | "modified" markers, warnings |
| `danger` | `#e5534b` | Errors, delete-button hover |
| `highlight` | `#2f4a66` | Selected explorer row, current breadcrumb |
| `selection` | `#4fa3e0` | Selected node outline and the drag-select box |
| `button` | `#2e2e36` | Button fill |
| `buttonBorder` | `#5a5a66` | Button outline |
| `buttonText` | `#e6e6ec` | Button text |
| `buttonOn` | `#3b77a8` | Toggle buttons that are on (Graphs, sync buttons, Link) |
| `buttonPrimary` | `#2f6798` | The main action in a view (Save and apply, dialog confirm) |
| `subgraphButton` | `#63384a` | A subgraph node's Open button |
| `field` | `#18181d` | Text boxes, value boxes and drop-downs |
| `fieldBorder` | `#45454f` | Text box outline |
| `track` | `#3a3a45` | Slider track, knob track |
| `value` | `#4fa3e0` | Slider fill and knob value arc |
| `knob` | `#3c3c46` | Knob cap |
| `knobPointer` | `#ffffff` | Knob pointer (the end dot on an arc knob) |
| `thumb` | `#e8e8ee` | Slider thumb |
| `toggle` | `#242430` | Segmented selector background (LP/HP/BP, Scope/Spectrum/Vector) |
| `toggleSelected` | `#4fa3e0` | Selected segment |
| `toggleText` | `#b4b4be` | Unselected segment text |
| `toggleTextSelected` | `#ffffff` | Selected segment text |
| `nodeBody` | `#2a2a32` | Node body |
| `nodeTitle` | `#3c3c46` | Node title bar |
| `nodeTitleText` | `#ffffff` | Node title text |
| `nodeBorder` | `#50505c` | Node outline |
| `shadow` | `#000000` | Shadow colour under nodes and dialogs (strength: shape.shadow) |
| `portIn` | `#e0a030` | Input port dots |
| `portOut` | `#4fa3e0` | Output port dots |
| `portMidi` | `#b48cff` | MIDI sockets and outputs (square, to tell them apart from the round signal ones) |
| `cable` | `#7fb3e0` | Cables |
| `cableLit` | `#b8dcff` | A cable carrying quiet sound (up to -24 dB), or a value such as a frequency; see shape.cableIdle, and Settings to turn this off |
| `cableLoud` | `#f2c14e` | A cable carrying a full-scale signal (0 dB); cables blend toward it from -24 dB |
| `cableHot` | `#ff5a4a` | A cable carrying sound louder than full scale (+6 dB and up), which would clip at Audio Out |
| `cableActive` | `#ffffff` | The cable being dragged |
| `cableMidi` | `#b48cff` | A MIDI cable; it lights up while a note is held |
| `display` | `#1c1c22` | Background of scopes, spectra, filter curves, waveforms |
| `displayBorder` | `#3c3c46` | Display outline |
| `displayGrid` | `#2e2e38` | Display grid lines |
| `displayText` | `#8a8a96` | Display axis labels |
| `trace` | `#4fa3e0` | Main trace: filter curve, spectrum, waveform, right scope channel |
| `traceAlt` | `#e0a030` | Second trace: left scope channel |
| `traceVector` | `#4fd0a0` | Vector (XY) scope trace |
| `playhead` | `#f4f6fa` | The Sampler's playhead on its waveform |
| `menu` | `#26262e` | Pop-up menu background |
| `menuBorder` | `#45454f` | Pop-up menu outline |
| `menuHighlight` | `#2f4a66` | Highlighted menu item |
| `menuText` | `#eeeef2` | Menu text |
| `menuHeader` | `#8a8a96` | Menu section headers |
| `tooltip` | `#2a2a32` | Tooltip background |
| `scrollbar` | `#4a4a55` | Scrollbar thumb |
| `overlay` | `#000000a6` | Dims the editor behind a dialog |
| `dialog` | `#26262e` | Dialog card |

### categories

The colour a node's title takes (see `style.nodeTitle`).

| Key | Default | Nodes |
|---|---|---|
| `source` | `#4fa3e0` | Oscillator, Sampler |
| `process` | `#b07cf0` | Filter, Shaper, Delay, Feedback |
| `utility` | `#8d93a3` | Envelope, Random, Range, Math, Constant |
| `io` | `#4fd0a0` | MIDI In, Arpeggiator, Audio to MIDI, Audio In/Out, Graph Input/Output |
| `display` | `#e0a030` | Visualizer |
| `subgraph` | `#e0507a` | Subgraph nodes |

### shape

| Key | Default | Range | Used for |
|---|---|---|---|
| `nodeCorner` | 10 | 0 – 24 | Node corner radius, px |
| `nodeBorder` | 1 | 0 – 4 | Node outline width, px |
| `controlCorner` | 6 | 0 – 16 | Button and card corner radius, px |
| `fieldCorner` | 4 | 0 – 12 | Text box, drop-down and display corner radius, px |
| `buttonBorder` | 1 | 0 – 3 | Button outline width, px |
| `lighting` | 0.06 | 0 – 0.5 | Top-to-bottom shading on buttons, knob caps and nodes (0 = flat) |
| `shadow` | 0.45 | 0 – 1 | Strength of the shadow under nodes and dialogs (0 = none) |
| `knobTrack` | 0.17 | 0.05 – 0.5 | Wheel and flat knobs: track width, as a fraction of the knob's radius |
| `knobGlow` | 0.22 | 0 – 1 | Wheel and flat knobs: glow around the value arc (0 = none) |
| `sliderTrack` | 4 | 1 – 10 | Slider track width, px |
| `cableWidth` | 2 | 0.5 – 6 | Cable width, px (Settings > Cable thickness scales it) |
| `cableOutline` | 0.45 | 0 – 1 | Dark outline under cables, so they read over nodes (0 = none) |
| `cableGlow` | 0.14 | 0 – 1 | Soft glow around cables (0 = none) |
| `cableIdle` | 0.5 | 0.1 – 1 | Opacity of a cable carrying no signal, so lit ones stand out (1 = no difference) |
| `cableLitGlow` | 0.3 | 0 – 1 | Extra glow on a cable carrying a signal (0 = none) |
| `gridDot` | 2 | 0.5 – 5 | Grid dot size or line width, px |
| `gridMajorEvery` | 4 | 0 – 16 | Every Nth grid dot or line uses gridMajor (0 = never) |
| `titleTint` | 0.16 | 0 – 1 | How strongly a node's category colour tints its title bar |
| `portHalo` | 0.18 | 0 – 1 | Faint ring around port dots |
| `toggleOutline` | 0 | 0 – 3 | Outline width around segmented selectors (0 = none) |
| `toggleGloss` | 0 | 0 – 0.5 | Shading on the selected segment (0 = flat) |
| `valueFontSize` | 13 | 8 – 18 | Largest font size for a knob or slider's value box; smaller boxes shrink it to fit |
| `captionFontSize` | 11 | 6 – 11 | Font size of the small name above a knob (see style.captions) |

### style

| Key | Default | Values | What they look like |
|---|---|---|---|
| `knob` | `wheel` | `wheel`, `arc`, `flat`, `dial`, `dots`, `needle`, `pie` | wheel: a cap with a pointer inside a thin value ring. arc: a thick value arc with a dot. flat: a plain disc with a ring. dial: a vintage cap inside a ring of tick marks. dots: a ring of LED dots that light up. needle: a gauge, a thin arc with a needle from the centre. pie: a filled wedge |
| `sliderThumb` | `raised` | `raised`, `flat`, `bar`, `ring`, `diamond`, `fader`, `line` | raised: a shaded round cap. flat: a plain dot. bar: a narrow upright handle. ring: a hollow circle. diamond: a small diamond. fader: a mixing-desk fader cap with a centre line. line: a thin upright line |
| `nodeTitle` | `line` | `line`, `fill`, `plain`, `gradient`, `stripe`, `outline`, `dot` | line: a category-coloured line along the top of the node. fill: the title bar takes the category colour. plain: no category colour. gradient: the category colour fades across the title bar. stripe: a category-coloured bar at the left of the title. outline: the node's outline takes the category colour. dot: a category-coloured dot before the title |
| `ports` | `ring` | `ring`, `dot`, `square`, `diamond`, `bar`, `led` | ring: an input set to a constant is drawn as a hollow ring, a driven one as a dot. dot: always a dot. square, diamond: like ring, in that shape. bar: a small upright bar. led: a glowing dot |
| `grid` | `dots` | `dots`, `lines`, `none`, `crosses`, `graph`, `diagonal`, `staggered` | The canvas background pattern. dots: a dot at each grid point. lines: ruled lines. none: plain. crosses: small plus marks. graph: graph paper, fine lines between the main ones. diagonal: slanted lines. staggered: dots offset on every other row |
| `deleteButton` | `plain` | `boxed`, `plain` | boxed: delete buttons have a fill and outline. plain: just the cross, with a fill on hover |
| `captions` | `normal` | `upper`, `normal` | How the small names above knobs and sliders are written: upper: CAPITALS, slightly spaced. normal: as written ("Freq") |
| `buttons` | `raised` | `raised`, `flat`, `outline`, `pill`, `bevel`, `glass` | raised: a shaded fill with an outline. flat: a plain fill, no outline. outline: just an outline until hovered or on. pill: fully rounded ends. bevel: a hardware-style raised edge, pressed in when down. glass: a glossy highlight across the top |
| `cables` | `curve` | `curve`, `straight`, `stepped`, `angled`, `sag` | How cables run: curve: smooth S-curves. straight: straight lines. stepped: right angles with rounded corners. angled: out, across at a slant, and in, like a circuit board. sag: hanging down like real patch cables |
| `toggles` | `pill` | `pill`, `box`, `underline`, `outline`, `inset` | Segmented selectors (LP/HP/BP, Scope/Spectrum/Vector): pill: a rounded track with a filled segment. box: squarer corners. underline: a line under the selected segment. outline: the selected segment outlined. inset: a recessed track with a raised segment |

What each looks like, in the Dark skin:

**knob**

![Knob styles](images/styles/knobs.png)

**sliderThumb** (the sliders in Settings)

![Slider thumb styles](images/styles/sliders.png)

**buttons**

![Button styles](images/styles/buttons.png)

**toggles**

![Selector styles](images/styles/toggles.png)

**nodeTitle**

![Node title styles](images/styles/titles.png)

**ports**

![Port styles](images/styles/ports.png)

**grid**

![Grid styles](images/styles/grids.png)

**cables**

![Cable styles](images/styles/cables.png)

## For developers

- **Adding a built-in skin:** put its `.json` file in `Resources/Skins`
  and re-run CMake. It's compiled into the plugin and appears in the
  skin list. The main skins (Dark, Midnight, Light, Classic, Neon) are
  listed first, in the order set by `builtInOrder` in
  `Source/Editor/SkinManager.cpp`; any other built-in skin goes under
  **More skins**, alphabetically.
- **Adding a setting:** add a line to one of the tables at the top of
  `Source/Editor/Skin.h` (colours, categories or shape), then read it in
  paint code with `gallium::skin::get()`. Loading, saving, "New skin
  from…" and the tables on this page all come from those lines. The
  tables here are produced by `gallium::skin::describeKeysAsMarkdown()`.
- **Drawing:** `GalliumLookAndFeel` draws JUCE's own widgets from the
  active skin and keeps their sizes exactly as `LookAndFeel_V4` has them.
  Gallium's own components (nodes, the canvas, displays, the explorer)
  read the skin in their `paint()` methods. When the skin changes, the
  editor repaints everything, so nothing needs to cache skin values.

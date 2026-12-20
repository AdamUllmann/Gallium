# Gallium's logo

An input and an output, joined by a cable: the hollow orange ring is a
node's input, the solid blue dot its output, and the cable between them is
polished gallium.

| File | What it's for |
|---|---|
| `gallium-mark.svg` | The logo on its own, in colour. |
| `gallium-mark-mono.svg` | The same shape in one colour (`currentColor`, so black unless the page sets a colour). For small print, stamps, and anywhere colour isn't available. |
| `gallium-icon.svg` | The app and plugin icon: the logo on a dark rounded tile. |
| `gallium-icon-small.svg` | The icon redrawn for 16 to 32 px: flat colours, thicker parts, one bend in the cable. Fine detail turns to mush that small. |
| `gallium-icon-1024.png` | `gallium-icon.svg` rendered at 1024 px. The build makes the large icon sizes from it. |
| `gallium-icon-32.png` | `gallium-icon-small.svg` rendered at 32 px. The build uses it for the 16 and 32 px icons. |

All the drawings share one 120 x 120 grid, and the app draws the same
shapes in code (`Source/Editor/Logo.cpp`), so they stay in step. After
changing an SVG, render the PNGs again with any SVG renderer, for example:

```
rsvg-convert -w 1024 -h 1024 gallium-icon.svg -o gallium-icon-1024.png
rsvg-convert -w 32 -h 32 gallium-icon-small.svg -o gallium-icon-32.png
```

The colours: input orange `#e0a030` and output blue `#4fa3e0`, the port
colours of Gallium's default skin, and a silver cable, `#c4cad6`.

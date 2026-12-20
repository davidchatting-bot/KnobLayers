# Layer naming: making layers move on the knob

The knob shows a stack of transparent layers on its 360 × 360 round screen. Layers come
from a PDF's layers (Illustrator: top-level layers) or from transparent PNG files. A layer's
**name** says how it moves. For PNGs the name is the file name, so the syntax uses only
characters that every operating system allows in file names.

```
Red square {rotate=1knob; pivot=70,270}.png
Yellow triangle {rotate=-6seconds; pivot=275,155}.png
Background.png
```

- Text before `{` is just the layer's name.
- Inside the braces: `property=value`, several separated by `;`.
- A layer without braces stays still.
- Capitals don't matter; spaces are optional.

## Properties

| Property | Value | Meaning |
|---|---|---|
| `rotate` | expression, degrees | Turns the layer about its pivot. Positive = counter-clockwise (as in Illustrator's Rotate tool). |
| `pivot` | `x,y` in pixels | The point the layer turns about, measured from the canvas's top-left corner, y downwards (as in image editors). Default: the centre of the page, `180,180`. |

## Inputs

| Input | Value |
|---|---|
| `knob` | Clicks the wheel has turned since the layers were loaded. Right adds, left subtracts. 30 clicks = one turn of the wheel. |
| `seconds` | Time since the layers were loaded, in seconds, counting continuously (so motion is smooth). |

## Expressions

Numbers, inputs, `+`, `-` and brackets. A number written straight before an input or a
bracket multiplies it. There is no `*` or `/`, because file names can't contain them: use
decimals instead of dividing.

| Value | Effect |
|---|---|
| `rotate=1knob` | 1 degree counter-clockwise per click (wheel right) |
| `rotate=-12knob` | Follows the wheel: one turn of the wheel = one clockwise turn |
| `rotate=-6seconds` | Clockwise, one turn a minute |
| `rotate=-0.1seconds` | Clockwise, one turn an hour |
| `rotate=45+3knob` | Starts at 45 degrees, then 3 degrees per click |
| `rotate=0.5(knob+seconds)` | Half of (clicks + seconds) |

Mistakes (an unknown property or input, unbalanced brackets) are listed in red on the
sender page after sending, and that part of the name is ignored.

## Making layers

- **From Illustrator:** Save As → Adobe PDF, Compatibility *Acrobat 6 (PDF 1.5)* or later,
  tick *Create Acrobat Layers from Top-Level Layers*. Make the artboard square. The first
  page is used.
- **As PNGs:** 360 × 360 transparent PNGs (other sizes are fitted and centred). Where a
  layer sits on the canvas is where it appears on the screen.
- Mix both freely in the sender page (`web/index.html`), reorder them, and edit names there.

## Frame rate

The screen redraws only when something moves. Still layers below the first moving one are
flattened into one background when the layers are loaded, so they cost nothing per frame.
Moving layers cost by area: a quarter-screen layer animates at about 45 frames per second,
a full-screen one at about 25.

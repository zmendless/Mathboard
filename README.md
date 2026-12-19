<p align="center">
  <img src="docs/banner.png" width="900" alt="Mathboard: handwritten maths. Write maths by hand with a mouse; it is typeset, solved and graphed for you. Works offline, no account, free and open source.">
</p>

<p align="center">
  An infinite whiteboard for students: draw smoothly with a mouse, write maths by hand, and get it typeset, solved and graphed.
</p>

<p align="center">
  <a href="https://zmendless.github.io/Mathboard/"><b>Open it in your browser</b></a>
  &nbsp;·&nbsp;
  <a href="https://github.com/zmendless/Mathboard/releases/latest"><b>Download for Linux or Windows</b></a>
</p>

<p align="center">
  <a href="https://github.com/zmendless/Mathboard/actions/workflows/tests.yml"><img src="https://github.com/zmendless/Mathboard/actions/workflows/tests.yml/badge.svg" alt="Tests"></a>
  <a href="https://github.com/zmendless/Mathboard/releases/latest"><img src="https://img.shields.io/github/v/release/zmendless/Mathboard?color=1d5fd1" alt="Latest release"></a>
  <a href="LICENSE"><img src="https://img.shields.io/badge/licence-MIT-178a3c" alt="MIT licence"></a>
</p>

<p align="center">
  <img src="docs/demo.gif" width="860" alt="Writing the integral from 0 to pi of sin x dx by hand with a mouse, looping round it, and it turns into typeset maths with the answer, 2">
</p>

Run it yourself: `git clone https://github.com/zmendless/Mathboard && cd Mathboard && python3 serve.py`

Works offline, installs as an app, and keeps every board on your own computer. No account, nothing sent to a server.

## Maths

Write maths by hand, loop round it with the maths tool (M), and it is typeset and worked out.

| | You write | You get |
|---|---|---|
| **Answers** | `12 × 7 =`, `∫₀¹ x² dx =`, `d/dx sin x =`, `log₂ 8 =` | the value, exact where possible |
| **Equations** | `x² + x − 1 = 0`, `sin x = ½` | every real root, general solutions for trig |
| **Working** | a linear or quadratic equation | each step: collect terms, the formula, the discriminant |
| **Systems** | `x + y = 3` and `x − y = 1` together | the solution, graphed where they meet |
| **Inequalities** | `x² − 4 ≥ 0` | x ≤ −2 or x ≥ 2 |
| **Matrices** | `A⁻¹`, `Aᵀ`, `det A`, products and powers | the result |
| **Graphs** | `y = …`, `f(x) = …`, `x² + y² = 4` | the curve, with roots and turning points |
| **Checking** | the lines of your own working | a ✓ or ✗ on each step |

Values and functions you set (`a = 3`, `f(x) = x²`) are used everywhere after. Click empty space with the maths tool to type instead, the way you'd say it: `solve x+2y=6 for y`, `integrate x^2 sin x from 0 to pi`, `limit sin(x)/x as x->0`, `plot x^2`, or LaTeX.

## Drawing

- Smooth mouse ink with a stabiliser, tapered ends, and a calligraphy nib.
- Hold still at the end of a stroke and it snaps to a line, arrow, circle, rectangle or triangle.
- A chisel-tip highlighter, sticky notes, pictures, and dotted, lined or squared paper.
- Negative mode (I): white on black, with sticky notes that keep their colour.

## Keyboard shortcuts

| Key | Action |
|---|---|
| `D` / `F` / `G` | Marker, calligraphy nib, highlighter |
| `E` / `N` | Eraser, neaten handwriting |
| `M` / `S` / `T` | Maths tool, fill snapped shapes, sticky note |
| `B` / `I` / `L` | Boards and paper, Negative mode, spotlight |
| `[` / `]` | Adjust the spotlight size |
| `Shift` while drawing | Draw a straight line |
| `Ctrl+Z` / `Ctrl+Shift+Z` | Undo / redo |
| `Shift` + arrow | Jump most of a screen |
| `W` or `Space` + drag | Pan the board |
| `Ctrl` + `+` / `−` / `0` | Zoom in / out / reset |
| `Ctrl+V` | Paste a picture |
| `Delete` | Remove the item under the pointer |
| `?` | Open the in-app gestures and shortcuts help |

## Download

| | |
|---|---|
| **Windows** | [Download the installer](https://github.com/zmendless/Mathboard/releases/latest/download/Mathboard.Setup.exe), open it, and Mathboard is in your Start menu. |
| **Ubuntu, Debian, Mint** | [Download Mathboard.deb](https://github.com/zmendless/Mathboard/releases/latest/download/Mathboard.deb), open it, and choose **Install**. Mathboard is then in your apps. |
| **Other Linux** | [Download Mathboard.AppImage](https://github.com/zmendless/Mathboard/releases/latest/download/Mathboard.AppImage), allow it to run as a program, and open it. It adds itself to your apps. |

Or install it on Linux with one command in a terminal:

```bash
curl -fsSL https://zmendless.github.io/Mathboard/install.sh | sh
```

The desktop app includes everything the maths needs, the handwriting reader too, so it works offline from the first start. In Chrome or Edge you can also install the website as an app from the address bar.

## Run it from source

```bash
python3 serve.py
```

Then open http://127.0.0.1:8765/. It is a static site, so any static host works too (it runs under a sub-path such as `/Mathboard/`). Boards belong to the address they were drawn at: move them with **Boards → Export backup of all boards** and **Import backup…**.

The desktop app wraps the same files in Electron:

```bash
cd desktop
npm install
npm start
npm run dist:linux
npm run dist:win
```

## Tests

```bash
cd tests && npm install && npm test
```

## Credits

- Logo: the integral sign from MathJax's TeX font (Apache-2.0).
- Icons: [Lucide](https://lucide.dev/) v1.72.0, ISC (`icons/LICENSE`).
- Sounds: Kenney's UI Audio pack, CC0 (`sounds/LICENSE.txt`).
- Maths: [nerdamer](https://github.com/jiggzson/nerdamer) 1.1.13 (MIT), [MathJax](https://www.mathjax.org/) 3.2.2 (Apache-2.0), [transformers.js](https://github.com/huggingface/transformers.js) 3.7.5 (Apache-2.0) and the [TexTeller 3](https://huggingface.co/onnx-community/TexTeller3-ONNX) model (Apache-2.0).

## Licence

[MIT](LICENSE)

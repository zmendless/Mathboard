# How Mathboard is put together

Mathboard is a static site with no build step and no framework: plain JavaScript files loaded by `index.html`, a canvas to draw on, and a service worker so it works offline. The desktop app is the same files in an Electron window.

## The files

| File | What it does |
|---|---|
| `index.html` | The page: canvases, toolbar, panels, the icon sprite, and the script tags in load order. |
| `style.css` | All styling. Colours are tokens on `:root`, redefined for dark mode. |
| `app.js` | The board itself: input, tools, drawing, boards, the maths tool, rendering. Its sections are marked `// ===== name =====` (see below). |
| `ink.js` | Ink geometry: fits smooth curves to a stroke's points and turns them into a filled, variable-width shape (pens, highlighter, calligraphy nib). |
| `shapes.js` | Hold-to-snap: recognises lines, arrows, circles, ellipses, rectangles, triangles and polygons in a stroke. |
| `neaten.js` | The neaten tool: smooths and levels handwriting. |
| `lines.js` | Splits looped handwriting into lines, so each is read on its own. |
| `maths.js` | Handwriting to LaTeX (through the worker) and LaTeX to typeset pictures (MathJax). |
| `maths-worker.js` | Runs the handwriting reader (TexTeller 3 through transformers.js) off the main thread. |
| `algebra.js` | Works the maths out: answers, solving, integrals, working, step checking and graphs, using nerdamer. |
| `store.js` | Saves boards in IndexedDB. Falls back to localStorage only if opening IndexedDB fails, not if a later save fails. |
| `sounds.js` | The quiet interface sounds. |
| `sw.js` | The service worker: the app's files network first, pinned libraries from the cache. |
| `serve.py` | A local server for development, with the headers the maths reader needs. |
| `desktop/main.js` | The Electron app: serves the site from `app://mathboard/` and the bundled maths files. |
| `desktop/fetch-maths.mjs` | Downloads the libraries and the reader's model so the installers work offline. |
| `tests/algebra.test.mjs` | The maths regression suite. |

## Inside `app.js`

`app.js` is one closure, in this order:

- **settings, pens**: the built-in tools and their defaults, and saved preferences.
- **strokes**: what a stroke, shape, note, equation, graph and picture look like, and how they are saved and loaded.
- **board state, saving, boards**: the open board, undo and redo, and saving to `store.js`.
- **rendering**: the layers (pictures and notes, highlighter, ink, invert, and the live layer for the stroke being drawn).
- **pan and zoom, drawing, erasing**: input to strokes. Drawing runs the stabiliser and hands points to `ink.js`.
- **neatening handwriting, handwriting to maths**: the neaten and maths tools. A loop with the maths tool reads the writing (`maths.js`), typesets it, then asks `algebra.js` for an answer.
- **pointer input, toolbar, boards panel, pictures, export and import, start**: wiring.

## How a loop becomes an answer

1. The maths tool's loop picks the strokes it encloses; `lines.js` splits them into lines.
2. Each line is drawn thin into a picture and read as LaTeX by `maths-worker.js`.
3. `maths.js` typesets the LaTeX with MathJax; the equation replaces the handwriting.
4. `algebra.js` `respond()` decides what the equation asks for (an answer, a solution, a graph, a definition) and works it out.

## Making a change

- The maths: change `algebra.js` and add a case to `tests/algebra.test.mjs`, then `cd tests && npm test`.
- Drawing or the board: run `python3 serve.py`, open http://127.0.0.1:8765/ and check it in both normal and Negative mode (I).
- The desktop app: `cd desktop && npm install && npm start`.

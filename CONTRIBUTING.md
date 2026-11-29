# Contributing

Thanks for helping with Mathboard. Small, focused changes are the easiest to review.

New to the code? [ARCHITECTURE.md](ARCHITECTURE.md) explains what each file does and how a loop becomes an answer.

## Run it

```bash
python3 serve.py
```

Open http://127.0.0.1:8765/. There is no build step: edit the files and reload.

## Tests

The maths has a regression suite. Run it before sending a change to anything in `algebra.js` or `maths.js`:

```bash
cd tests && npm install && npm test
```

If you fix a maths bug, add a case for it to `tests/algebra.test.mjs`.

## Sending a change

1. Open an issue first for anything bigger than a bug fix, so we can agree on the approach.
2. Keep each pull request to one change.
3. Check it in Chrome or Firefox, in both normal and Negative mode (I) if it touches the board.

Issues labelled [good first issue](https://github.com/zmendless/Mathboard/labels/good%20first%20issue) are a good place to start.

# What the live Plot costs

[`run.py`](run.py) builds the view twice, with Qt Canvas Painter (the graphics card draws the curves) and without it
(the processor does), and runs one program over each: 1, 4 and 16 curves, a reading every 10 and every 100 ms, a
minute in view, 1200 x 600 and 2400 x 1200 pixels. Run it by hand, on a computer doing nothing else; CI does not.

```sh
python3 -B tests/plot_speed/run.py --build-dir /tmp/plot-speed --qt-prefix /path/to/qt            # no window
python3 -B tests/plot_speed/run.py --build-dir /tmp/plot-speed --qt-prefix /path/to/qt --window   # on the screen
```

It writes `offscreen.json` and `offscreen.md`, or `window.json` and `window.md`, and a picture of every plot, into the
build directory, which is kept and used again. `--curves`, `--interval`, `--size` and `--seconds` choose less.

Both draw with the real graphics card; QtQuick's own part of a frame is there either way. What each can tell:

- **Without a window** the frame goes into a texture, on one thread, asked for 60 times a second at most. Every part of
  a frame is timed by itself: composing it, the time in which the program's thread stands still while the plot is
  painted (`syncMs`), giving the card its work (`renderMs`), the card (`cardMs`). A frame that takes longer than 16.7 ms
  is late. It cannot tell frames missed on a screen, and `processPercent` counts the wait for the card as work.
- **In a window** the frame goes to the screen as in any program, on a thread of its own: frames shown and missed, how
  long the program stands still for each, how late a timer of its own runs, and the processor's share, all of it the
  program's. The window must be seen: do not cover it.

The Plot asks for frames itself: 60 a second at most while it moves smoothly, which it does only where the card draws
the curves; else 20 at most.

## What was measured

26 December 2026, without a window: a laptop with an i9-14900HX, whose screen the processor's own Intel UHD Graphics
drives, Windows 11, Direct3D 11, Qt 6.12.0, GCC 15.1, 5 s each. The middle one of all frames that draw the plot anew;
with Qt Canvas Painter / without it.

| Plot | A reading every | Curves | The program stands still, ms a frame | A frame, ms | Frames a second | Drawing, % of a core |
|---|---|---|---|---|---|---|
| 1200 x 600 | 10 ms | 1 | 1.5 / 2.0 | 4.7 / 3.4 | 19 / 18 | 4 / 5 |
| 1200 x 600 | 10 ms | 2 | 1.9 / 2.4 | 7.3 / 4.1 | 19 / 18 | 5 / 5 |
| 1200 x 600 | 10 ms | 4 | 1.7 / 2.4 | 10 / 4.1 | 19 / 18 | 5 / 6 |
| 1200 x 600 | 10 ms | 8 | 1.6 / 3.4 | 18 / 5.5 | 19 / 18 | 7 / 8 |
| 1200 x 600 | 10 ms | 16 | 2.1 / 5.9 | 32 / 9.2 | 18 / 18 | 13 / 15 |
| 1200 x 600 | 100 ms | 1 | 2.5 / 5.2 | 5.0 / 6.8 | 16 / 10 | 5 / 6 |
| 1200 x 600 | 100 ms | 2 | 1.6 / 5.2 | 4.5 / 6.7 | 16 / 10 | 4 / 6 |
| 1200 x 600 | 100 ms | 4 | 1.6 / 9.9 | 5.5 / 11 | 16 / 10 | 4 / 11 |
| 1200 x 600 | 100 ms | 8 | 1.6 / 24 | 7.8 / 26 | 16 / 10 | 5 / 25 |
| 1200 x 600 | 100 ms | 16 | 1.5 / 79 | 12 / 81 | 16 / 8 | 8 / 62 |
| 2400 x 1200 | 10 ms | 1 | 5.0 / 5.1 | 13 / 8.8 | 33 / 18 | 19 / 10 |
| 2400 x 1200 | 10 ms | 2 | 4.6 / 5.5 | 16 / 9.3 | 31 / 17 | 18 / 11 |
| 2400 x 1200 | 10 ms | 4 | 5.2 / 7.2 | 24 / 11 | 31 / 17 | 24 / 14 |
| 2400 x 1200 | 10 ms | 8 | 5.8 / 9.5 | 38 / 14 | 22 / 18 | 21 / 19 |
| 2400 x 1200 | 10 ms | 16 | 5.1 / 14 | 40 / 20 | 21 / 13 | 26 / 22 |
| 2400 x 1200 | 100 ms | 1 | 4.6 / 7.5 | 10 / 11 | 31 / 10 | 16 / 8 |
| 2400 x 1200 | 100 ms | 2 | 4.0 / 12 | 9.7 / 16 | 31 / 10 | 15 / 13 |
| 2400 x 1200 | 100 ms | 4 | 4.4 / 22 | 11 / 25 | 31 / 10 | 18 / 22 |
| 2400 x 1200 | 100 ms | 8 | 4.9 / 61 | 14 / 65 | 31 / 8 | 21 / 52 |
| 2400 x 1200 | 100 ms | 16 | 4.6 / 167 | 20 / 171 | 31 / 5 | 25 / 90 |

- **More than two readings for every pixel of the plot's width** (here every 10 ms): each curve is a bar for every
  column of pixels. The processor draws them as quickly as the card, or quicker.
- **Fewer readings** (every 100 ms): each curve is a line with soft edges, and QPainter takes the longer for it the more
  it goes up and down. The curves here do so 3 times a minute (the first) to 39 times (the sixteenth), so sixteen take
  more than four times what four take. Up to four curves, two in the large plot, a frame fits between two of a 60 Hz
  screen (16.7 ms).
- The time the program stands still is the one felt: a button pressed meanwhile waits. With the card it is what the
  grid and the labels take, whatever the curves are; the card's own time is in the frame here, and in a window holds up nobody.
- A line is drawn in strips of 32 pixels (`paintLine()` in `TraceFrame.cpp`). Whole, eight curves took 83 ms and sixteen
  203 in the smaller plot, 179 and 641 in the larger.

### In a window

The same laptop, the same day, real windows on its screen of 240 Hz, 10 s each; with Qt Canvas Painter / without it.

| Plot | A reading every | Curves | The program stands still, ms a frame | Frames a second | Frames missed | Processor, % of a core |
|---|---|---|---|---|---|---|
| 1200 x 600 | 10 ms | 1 | 2.1 / 2.7 | 16 / 16 | 0 / 0 | 10 / 12 |
| 1200 x 600 | 10 ms | 4 | 2.3 / 3.3 | 16 / 16 | 0 / 0 | 17 / 11 |
| 1200 x 600 | 10 ms | 16 | 1.6 / 4.9 | 16 / 16 | 0 / 0 | 33 / 23 |
| 1200 x 600 | 100 ms | 1 | 2.6 / 4.5 | 16 / 7 | 0 / 29 | 14 / 8 |
| 1200 x 600 | 100 ms | 4 | 2.7 / 11 | 16 / 6 | 0 / 0 | 14 / 14 |
| 1200 x 600 | 100 ms | 16 | 1.9 / 56 | 16 / 9 | 0 / 0 | 17 / 98 |
| 2400 x 1200 | 10 ms | 1 | 4.3 / 5.6 | 32 / 16 | 0 / 0 | 55 / 21 |
| 2400 x 1200 | 10 ms | 4 | 4.4 / 7.1 | 32 / 16 | 0 / 0 | 57 / 23 |
| 2400 x 1200 | 10 ms | 16 | 4.5 / 14 | 32 / 16 | 6 / 0 | 118 / 37 |
| 2400 x 1200 | 100 ms | 1 | 4.8 / 8.1 | 32 / 9 | 0 / 14 | 40 / 14 |
| 2400 x 1200 | 100 ms | 4 | 4.8 / 23 | 32 / 6 | 0 / 0 | 26 / 25 |
| 2400 x 1200 | 100 ms | 16 | 4.4 / 141 | 32 / 6 | 0 / 1 | 49 / 179 |

As without a window. With the card the program stands still for 2 to 5 ms a frame, however many curves there are; the processor alone
keeps up with four lively curves, and sixteen take 56 ms a frame, 141 in the large plot, where a button pressed meanwhile waits.
With bars, more readings than pixels, the processor needs less of a core than the card's driver does.

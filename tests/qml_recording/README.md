# A recording made and shown from QML

[`run.py`](run.py) builds the check against the installed packages and runs it: a page
with a `TelemetryRecorder`, a `TelemetryHistory` and `TelemetryHistoryPlot`s, over a
device served in the test by the SDK's `DeviceListener`. No board.

```sh
python3 -B tests/qml_recording/run.py --build-dir /tmp/qml-recording \
  --sdk-prefix /path/to/sdk --ux-prefix /path/to/ux --qt-prefix /path/to/qt
```

The SDK prefix needs `qt_connection` and `qt_device_server`, the UX prefix
`TELEMETRY_UX_BUILD_QT_CONNECTION` and `TELEMETRY_UX_BUILD_RECORDING`.

What it holds: not active, nothing is read and no file is made; active before there is
a device, it says so and begins when one comes; each value kept at the recorder's
pace while a field has it read ten times as often; the history following the run as
it is written, a number with its unit and range, a state by its name. The device gone
and back, and other values named, are the same run going on; another file, or
another device at the same address, a run of its own. The connection lost and back again and again,
for a moment and for seconds, while a page of three lines looks on: the run is one entry of the list
and is drawn from its first reading to its newest, a pause at each break, the zoom and Follow of a plot
left as they were; so it is after the next start of the program, chosen beside a newer run, and among
every run. A device that is recorded and goes is looked for by itself (`looks-…`): after 1, 2, 5 and 10 seconds, gone for three
seconds and for forty, ten times one after the other with one line in the log, another one and one without an ID at its place; not a
device that nobody records, and not after `close()`, in a pause or in the middle of a try. The file read back by the
engine alone: who it came from, exact types, units. Stopped, the file is closed. A
file that is no recording is left byte for byte and said, so are a name that is none
and a folder that is not there; a second writer is told so and the first goes on. A
recorder destroyed while it writes leaves a whole run. The orders of events that chance makes of a
device gone and back are each made to happen every time: the connection ends as the recorder has
something else to look at, ends again before the device has said who it is, is opened again at once;
the device says nothing of who it is, or has a new name that cannot be read back. The run is the
same in all of them, no run is begun of a device that has gone, and another device or another
description of it is a run of its own. With one reading a minute the first is in each run's
file, though it came while that was being opened, and none is of a time before its run. A name alone is in the
program's own data folder; its runs are chosen one by one and shown all on one axis. A program
started again over the same file shows the run it writes once it has begun, not the one of the
start before, also after the device was gone and back; a run chosen by hand before that or after, or
opened by its name, stays. A value that only later runs have is drawn of each of them, whatever run
was shown before, and of a new one that comes while every run is shown. Taken off a plot of one's
own it stays off, whatever run is shown then, until it is put on again or other values are declared;
a saved choice brings what was saved and not the rest of the declared.

A recording of 16,000 values, more than the first read brings: from one run to every run
and back four times, and a curve keeps every one of its 12,000 readings; a saved Trend of
a run whose values are still being read, and the user goes to another run or to every run
in that moment, so it is plotted there and neither it nor what is added later is taken
away; what is added while it waits is refused in words. The 4,000 values of another run
take as long among 240 runs as among four; and with every run shown, a run whose list
changed three times between two readings of the file has all of its sessions on the
curve. In every drawn frame of a Trend, that there are no readings is said only where there
are none: while runs are chosen, and when a run ends as its values are listed or looked at,
whose last reading is on the curve after it. A file gone, damaged or held by another program
ends the reading with the reason, whatever of it was being read, for one run and for every
one; the plot of a page says it where the graph would be, and once the file can be read
what failed comes. A file that is not there, and one that is no recording, are each said as what they are. Of a file with more than 4,096 sessions the older ones are not listed, and
none of their readings is among those of every run, which stay shown when the oldest falls
out. Of the sessions looked at one after the other as a recording gains them, the values of a
few are kept; the first reading of a session that came after it was looked at is in its list and
on the curve, whether that session is shown, a newer one or every run. What a session of its own means
to the list and the curves is held for both who use it: the client's Trend, which lists each session,
and a plot, which lists runs (the scenarios with `-whole`). A run of one long session and sixty short
ones is drawn as finely as the long one alone. With the values of three
other sessions laid over the one shown, and a late first reading in each, one look at the file's runs
brings all three, and the list of one more session that is asked for in that moment as well.

Of three runs of two parts, each part with values of its own and all together more than the first read brings, each offers all its
values when it is chosen, one after the other (`every-value`).

With every run shown a state is called by its name, the newest run's when two runs name it
differently, also once a newer run has come and once the runs were read again. Of a run another
program writes, which nobody says is written, `refresh()` and `open()` of the same file bring what was
gained since the last look, each reading once: of a number and of a state, of the run shown, of one
laid over another and of every run, and of the run written here laid over an older one; 40,000 readings at once too, and what came while the value was
still being read.

Of a view of more readings than are drawn one by one, 20,000 of a number, what is copied
and measured are the lowest and highest of each piece of time: the end of the copied
text, the count over the measurements and the mean and deviation say
so with the number of readings, and ten minutes of it are every reading
with the true mean and not a word more. A part of the view says no number, for it would be a guess; a
state, two values of which one is there whole, and every run on one axis have their own words. In a
recording that grows what came since is counted once, and is there reading by reading, of a state too.
Five hours out of twelve, a reading a second, are a line in every column of pixels, but for twenty
minutes in which nothing was read, whether the connection was steady or went every hour; four and a
half of them are every reading either way. A run of a week, of weeks and of a year says its days and its
length, no label of its axis stands on another at 1,000 and at 340 pixels, and the cursor and Measure say
whose day a time is. Told to, the axis says the day under its first label too, a day is shown from midnight to midnight, a hole says all
of it wherever it is pointed at, a step of the keys' cursor is one that is seen, and the end cannot stand on the reference. Followed from a disk where reading the whole of a value takes longer than the time
between two looks, a recording that has grown is read whole again and that read ends; it is not begun at
every look. A state's readings are counted right though one comes as they are read, and of one that
changes at every reading it is said that not all is there. The saved table begins with the mark of UTF-8.

The disk full, the file not to be written, another program at it (a driver that says so, put in for this): the recorder says since
when, by the last reading that is in the file, why, and what to do; the log has it as a problem; tried again in vain it is the same
stop. A file that another process records into (the same program, run beside this one) says so, grows on the plot as one's own does,
and is over when that process is gone, though it was not ended. When it can write again the same run goes on, whole on the plot with the hole between, `saved` counting on and the reason in the
file; so it does when the device went meanwhile. Told to stop it is over, and what comes then is another run.

A device that says no ID goes on in its run at the same address, and the break says in the list and on the plot that it may be another one
since; at another address, or once it says an ID, it is another run, and one with an ID is the same wherever it is.

What is saved of a recording is every reading, whatever is drawn: of a long run from a slow disk the plot says how far it is and
has *Cancel*, which leaves nothing; a history writes it for a program that asks, whole, of some values, or between two times, a
`Date` and a number; one at a time, each refusal in words; and what goes away while two are written leaves no file. The table is
what is drawn where it is drawn, also of a value of another run laid over the one shown, from the start of each and on the time of
day, and of every run. What can be saved is offered with its values, its times and its rows, and has as many when it is saved; what
is all in view is offered once.

The panel, `Panel.cpp`, each scenario in a window of its own. It says every state in words and nothing that is not so: no device, not told to
record, a device with none of the values or without one of them, recording; a file that is absent, and comes, and another run in it that nobody
here tells of; one that is no recording, of an older and of a newer version; no history at all. From 1,200 px to 280 and back each control is there once, over no other, the state in
sight at every width, the keys on what they were on and an open list open; in larger letters too. What the disk offers has its times
and its rows, and the file has as many; it is said how far it is, how it ended and how to go on, and given up nothing is left. A full
disk is a line in red with what is safe, what is lost and what to do, no word of it cut; then the same run goes on, the line of the graph ends
where the band begins, and what is missing stays said until it is put away. A day pressed is shown from midnight to midnight, the one of 23
hours too, where the clocks change; the first label has its day and none stands on another for a run of a day, a week, forty days and four
hundred. The history taken away, given back and its recorder gone while a list is open leave no word in the output. The name folds the panel
where that gives somebody room. In a window of Qt's own styles, *Basic* and *Fusion*, every word of the three lists has 4.5:1 on its ground.

In the panel's lists the row one stands on stays while a run comes above it, and Enter takes that run; a list scrolled with the
wheel stays where it is while runs and values come; and one that is opened again shows the row that is marked. Where the runs are of
more than one device (`panel-devices`) each has its name over its runs, as it is called at that moment, with what lies beside the
file; the mark stays on its run when a name comes over it, and of one device nothing is said. What lies beside the file says that it is
being written, here or by another program, or was cut short; and two devices that are called the same are two.

The list of runs of a recording that is being written is read again every three seconds; in a
file whose reading takes longer than that (a driver that waits, put in for this) it is brought up
to date all the same.

A recording is waited for as long as it works, not for a time: with the sanitizers one of 8,192
values begins in 3 s on a quick machine by itself, and in 9 s when three share a core. A wait of
more than 3 s is in the log with its line, and one of more than 10 s says every ten seconds what
the recording is at. One that failed is said at once, with its error. What hangs is ended by the
time limit of `run.py`.

`run.py` runs each scenario in a process of its own. The program runs one by its name
(`telemetry_qml_recording_check back`), says the names with `--list`, and without either runs
all of them, one after the other.

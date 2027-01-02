# The connection made in QML

[`run.py`](run.py) builds [the example](../../examples/qml_session/README.md) against the
installed packages as a program of its own, then drives its window, unchanged,
over a device served in the test by the SDK's `DeviceListener`. No board.

```sh
python3 -B tests/qml_session/run.py --build-dir /tmp/qml-session \
  --sdk-prefix /path/to/sdk --ux-prefix /path/to/ux --qt-prefix /path/to/qt
```

The SDK prefix needs `qt_connection` and `qt_device_server`, the UX prefix
`TELEMETRY_UX_BUILD_QT_CONNECTION`.

What it holds: the types are there with nothing registered from C++; the window
connects at start by the port given before it was complete, and names the
device; the panels read, watch and take pushes; the application's permission to
change is over every panel's; a second provider has its own selection; the
connection ends and returns from the window's button, and an address being typed
moves nothing; an address that names no device is said in words; the window
closes with the device connected. A close with a watch running leaves the line quiet
first, so another address connects at once (twelve rounds over two devices, a poll
on the wire at each close), and one whose request never answers, behind a relay that
swallows the answers, still ends at its bound and says recovery is required. A QML
warning fails it.

Then a page of `TelemetryField`s over a device that counts what it is asked:
sixty-one widgets on one path are one read a cycle, and none once they are
destroyed; each kind of value in words and as a number, its unit, range and a
reading past it; a path that names nothing, a Command or several values, each
said; the Watchlist untouched by what the fields read. Writing: not before the
program allows it, a number, a bool and an enum's name, a value past the range
or of another kind refused unsent, one the device refuses said, a slider's
hundred moves ending at its last place in fewer writes. The device gone and
back, also in the middle of a write, and a field whose session went first. And
what a handler of one field's change may do: destroy another on its path, move
one to another path - which then never shows the old one's reading - and end the
session.

`allowChanges` said before there is a device holds at the connection, and taken
back while there is none holds too, and a group in `watchPaths` gives its values
once the device is there. And a real slider, pressed five times while
its writes are on their way, is at each place once and never goes back; a value
the device holds already is no refusal; one it does not take puts the slider
back, the second time too.

Commands and Services from a page of QML: before there is a device, where the
program may not change it, and by paths that name no call, each with its reason
and nothing sent; a request by its members' names, one without a member or with a
value past its type refused here, one the device does not take with the device's
reason; a Command only accepted; an answer with an enum's name and an integer no
number holds; a second call meanwhile not made; called again from the handler of
its own end. A device that goes in the middle of a Command leaves it `Unknown`,
and nothing runs it again when the device is back; a session destroyed with a call
on its way ends it the same, the element destroyed by the handler that hears of it
too. Called again from the handler of a property, each end is told once with its
own outcome; another path drops a call on its way.

One reader for everyone, held by what the device counts: two fields on one path at
two intervals are one read at the shorter, and both hear every reading; what the
panels' Watchlist reads as often is not read again, and a field goes on without a
moment of no value when that Watchlist starts, slows down, stops or is emptied.
Beside a program that writes and reads again from every answer, so that the line is
never idle, the Watchlist and the field it serves have a reading at least once in three
intervals and no more of them than one an interval, and the program goes on between them (`--turns` runs this alone).
Beside one that fills all the room for requests with every write the Watchlist stays on; one that keeps all
eight places of the queue has every request taken; and behind 33 seconds of slow requests the Watchlist has
its reading and the connection stays (`--crowded`, a run of its own).
After a write the control never goes back, whoever reads beside it. And readings given
by hand, with the time and the connection they say they are of: one begun before the
one shown, one of another connection, device or descriptor changes nothing; a write is
confirmed only by a reading begun after it, however late an older one comes. (Each of
these guards taken out of the reader fails a check here.)

Two plots declared, by paths and by curves, beside a field: one read for the
three, no Watchlist behind them; units, a state's lane, a curve's colour and
multiplier; curves added and taken away by a binding, a look a person gave kept
until the program gives another; a path the device has not and too many curves
said; a gap while the device is gone.

Whole arrays: four thousand samples and a spectrum, each reading one answer of the
device's, read once for two that want it; the picture's axis round a peak one sample
wide and not shaken by its going; the cursor by the keyboard with its place in `ms` or
`kHz`; paths that name no array, each with its reason; one destroyed by the handler of
its own reading; the device gone and back.

A connection the program keeps: tried until a device comes, with the reason said all the while, made again each time it
ends and when the device itself was started again, not once it is closed, and not where
the program did not ask for it.

What the panels write, by themselves with `--units`: one text of a float in every
window; the lines Ctrl+C gives in the Batch taken back by its "+" row, enums included;
a reply's units and types the same before the call and after it; and the first row of
a Field named by its path's end, in Details and in the Batch's item pane, read or not.
`TELEMETRY_UNITS_SHOTS=<folder>` keeps their pictures.

When the link ends (`telemetry_qml_kept_details`, DE-5): a window with Details and a
Batch over a device on TCP whose link is cut in the middle of an edit, of an open
editor, of a write, a Command, a Service and a Batch. The endpoint and its values stay,
an edit waits, nothing is sent again, and another device starts empty. Two devices of
one kind with one firmware differ by their IDs alone (`two-of-one-kind`): an edit, a write
without an answer, polling, a text in a row of the Watchlist and a Command's arguments left
at the first, the second at another address and at the same; nothing of it comes to the
second, one press writes nothing, and the Log says what was typed, and for whom. The same
one has it all back (`the-same-one`). One that does not say which it is shows its own values
and what was typed beside them, and takes a step more (`does-not-say`). With a loose plug
nothing typed is lost: it is offered again, the newer text of a value first, or it is in the
Log (`breaks-again`), with its value also from inside a struct or an array (`left-in-the-log`). Where something else changes the device the same holds without a break: the arguments are offered, and an edit waits for
the next read (`outdated-by-others`); and Details, Problems and the questions say one thing of what may have run, with a no beside each offer (`one-story`). A cell in which somebody types stays open through all that others write, takes every key, and has beside it what the device holds now; what stands there is the person's, also where the device's value goes through it, and Enter leaves it at any time (`typed-on`). A program that picks its Field on connecting has it back as well
(`picked-on-connect`); two boards with one name are told apart in the Log by their IDs
(`same-name`); a host with bindings of its own tells the identity and the binding in any
order (`host-swaps`). A curve goes on over the break, and its band says whether by the same device (`the-curve`). A Batch is of its connection alone (`batch-stays`). `TELEMETRY_SHOTS=<folder>` keeps a picture of that line.

What was sent and not answered (`telemetry_qml_unanswered`), over the same window, the link cut in the middle of the
device's work: a write from Details, of a struct, from a row and from an element stands in Problems with whose it is and
where, and leaves once that device is back and was read again, the Log then saying what it holds (`a-write`,
`of-elements`); a Command and a Service stand, and are asked about before they go to that device again and to no other
(`a-call`), as a Batch with one of them in it (`a-batch`); another device is connected at once by a person
(`another-one`) and not by the session, which says so (`by-itself`); when the boards are called otherwise meanwhile, no line
names another one than its own (`called-otherwise`); *Put away* (`put-away`); a device without an ID
settles nothing (`does-not-say`); a lost read is not there (`a-read`). Nothing is ever sent again by itself.
`TELEMETRY_SHOTS=<folder>` keeps the question.

What the device wants a person asked about (`telemetry_qml_asked`), over the same window: the question before a Command
with whose it is and the device's own sentence, each time anew, *Cancel* with the keys and nothing sent without *Run*
(`a-command`, `by-keys`); its words where the device has no sentence, where two Commands have one name, and where a
sentence would turn the text round (`what-it-says`); one question with both reasons where it may have run already
(`both-reasons`); by the name of now (`called-now`); it goes with what it is about (`goes-with-it`); in a low window the
words are scrolled and the buttons stay (`low-window`). A Batch is asked about once, before it starts, with each Command
of it that asks (`a-batch`), the first five of many and never in the middle (`many-in-a-batch`), from an item on for what
goes then (`from-an-item`). What a program sends itself is sent (`by-itself`); its own button asks with `press()`: the
same question in the same dialog, a request that does not fit refused with nobody asked (`own-button`), what may have run
already (`own-lost`), and gone with its path, its device, its button and its window (`own-goes-with-it`).
What goes after *Run* is what was asked about, or nothing, and the panel says why: a Batch that another window changes
(`changed-meanwhile`), *Execute from* an item that is moved (`the-item-itself`), other values (`another-value`), the
panel over another session, of two boards without an ID too (`another-provider`), the cable at another board of one kind
or the same one with another firmware (`another-board`), changes locked (`locked-meanwhile`). The second press of a
double click is no answer, wherever it lands, nor one that began then, nor a key (`two-presses`).
`TELEMETRY_SHOTS=<folder>` keeps the questions.

How many digits after the point are drawn (`telemetry_qml_decimals`), over the panels of a device that says so of some of its values: the one rule, value by value, as a program's own label has it (`rule`); the rows, with the
whole number in the tooltip, in the editor and in what is copied, and whole where a limit marks it and the rounding would
hide that (`rows`); Min, Max and Mean beside them (`beside-them`); a format that a person chose first, and a device that has gone (`chosen`); a struct and an array on one
line, in both trees (`on-one-line`); Details, with the whole number in the editor, and what was typed as it was typed
(`details`); a Service's request and its answer (`answers`); the Batch, in its rows and beside them (`in-the-batch`);
the Plot's chips and *Measure*, where a difference smaller than what is drawn is there all the same (`on-the-plot`).
`TELEMETRY_SHOTS=<folder>` keeps pictures of each.

What a device is called (`telemetry_device_names`): the list of names is this run's own and never that of whoever runs it (`not-mine`); the sign of an ID, and the whole of it where two would look alike (`sign`); one ID is
changed in what the file has by then, and what a newer version has put there stands (`one-list`); nothing is written over a file that is broken, newer or read-only, nor while another program has its turn, nor is a name taken that turns the text beside it round, and why is said
(`refused`); a file that cannot be read in that moment takes no name away, is read again by itself, and holds nobody up meanwhile (`not-now`); two programs write 1,000 names of different devices at once, one of them is ended in the middle, and none is lost, nor does a third one that reads meanwhile miss any (`two-writers`); in a session the log, the words and the sign, another program's name at
the next connection, and the folder, which keeps the device's own (`called-here`); a device that keeps its name is called by that (`its-own`); no ID, no name, and a name never says which device it is (`never-the-device`).

Where Details' parts stand (`telemetry_qml_details_places`, DE-3): the buttons, the
facts and the first row at the same place in every state, at 700 and 1,100 px and in
the Batch's pane; the same three buttons there while the device has a write; nothing in
the table cut while the facts are beside it; the columns at the widths of the agreed
layout; why a value is refused beside that value; the focus after each button that goes;
the accent over a new time exactly on it; the marks of a Batch's write; and an array's
table with its facts above. An array's cell left with what is no value, every way there
is, has the value from before the edit, and one line under the cells says why, over
nothing else, at 300, 480 and 1,100 px, in the Batch's pane too. A number refused after
digits that were one (60000 of at most 50000, 300 in a u8) is never sent in part, by
Apply, Execute, Call, Ctrl+Enter, a Batch or a program, in sight or scrolled away; while
it stands in the editor the buttons keep their places and the draft its value. What
is typed on while the device is at work is taken when that is over, and a refused text's
row has its value again then, whether the cell was left, scrolled away, folded or went
with the link. The current row goes on with Tab, and while only a Batch runs the buttons
keep their words. `TELEMETRY_SHOTS=<folder>` keeps a picture of each state. `run.py` gives
each scenario a process, a time limit and a log of its own, three at once; `--list` says
their names, and a name runs that one alone.

The arrays' pictures (`telemetry_qml_array_panel`): which arrays a device has, in the tree's order,
inside structs too and each row of a matrix; what may be typed for a step and what is refused, each with
its words; the peak of a known sine's spectrum at its frequency once the step is typed, and the step of
each array apart, kept by a program's `Settings` or given back by a host in C++. The device counts what it is
asked: nothing while the panel is in a tab behind, in a minimised or a hidden window, and it goes on by
itself; a held snapshot asks for nothing; five arrays chosen while an answer is waited for are one request
more, not five. Over a relay with the pace of 115,200 baud a Watchlist beside it keeps its half. Whatever
cannot be shown says why. The list worked by the keyboard, *Show as a picture* from the three menus and its
absence where nobody listens, and the panel from 360 to 1600 px, nothing over anything.

A combo box that says no width of its own is as wide as its words, chosen, shown or typed.

Last, the style's controls as one page: switches, radio buttons, sliders, a range,
a dial, a text over two lines worked by the keyboard, the same disabled beside them,
and none lower than a control. `TELEMETRY_SHOTS=<folder>` keeps pictures of this and
of the plots. Then three states a person has to see, in the pixels: which button has the keys, an accented one
too; a check box that cannot be ticked; a tab's whole name before its count. `--style` runs these two alone.

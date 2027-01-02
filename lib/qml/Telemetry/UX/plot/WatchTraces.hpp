// The Watchlist's readings kept in memory for the live Plot (LP-1). MIT.
#ifndef TELEMETRY_UX_WATCH_TRACES_HPP
#define TELEMETRY_UX_WATCH_TRACES_HPP
#pragma once
#include <Telemetry/UX/SameDevice.hpp>
#include <Telemetry/UX/UndoHistory.hpp>
#include <Telemetry/UX/WatchFrame.hpp>
#include <Telemetry/UX/ValuesSaver.hpp>
#include <QtCore/QHash>
#include <QtCore/QObject>
#include <QtCore/QPointer>
#include <QtCore/QSet>
#include <QtCore/QStringList>
#include <QtCore/QVariant>
#include <QtQml/qqmlregistration.h>
#include <deque>
#include <functional>
#include <limits>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <vector>

namespace telemetry::ux {

// A value's reading as a number: an integer while a double holds it exactly,
// a finite float, a bool as 0 or 1; nothing for anything else. One rule for
// the live Plot and the recorded history.
[[nodiscard]] std::optional<double> plotValue(const WatchValueBits& value) noexcept;

// One reading of a value: when this PC received it (the steady clock the
// frames carry), and its number; NaN marks a read that brought none - a
// failure, a drained request, a value no number holds - and breaks the line.
struct TraceReading {
	qint64 ns = 0;
	double value = 0;
};

// Every Watchlist value's recent readings, kept by its path whether it is
// plotted or not: the last ten minutes, at most 65,536 readings each. A value
// removed from the Watchlist keeps its readings; watched again, it goes on in
// the same ring. Which values the Plot shows, and their colours, live here
// too, so the Watchlist's menu and the Plot agree. Fed on the GUI thread by
// the provider's completed reads; one appended() per event-loop turn. More
// Plots share the rings (newPlot, LP-2), each with its own curves.
class WatchTraces final : public QObject {
	Q_OBJECT
	QML_ELEMENT
	QML_UNCREATABLE("A provider owns its traces.")
	Q_PROPERTY(QStringList plotted READ plotted NOTIFY plottedChanged)
	Q_PROPERTY(int plotLimit READ plotLimit CONSTANT)
	Q_PROPERTY(quint64 revision READ revision NOTIFY appended)
	// Measurement points on every curve whose own setting is "as the Plot".
	Q_PROPERTY(bool showPoints READ showPoints WRITE setShowPoints NOTIFY appearanceChanged)
	// What bounds a number is drawn as lines (bounds()), this Plot's choice; on
	// until the user turns it off.
	Q_PROPERTY(bool showLimits READ showLimits WRITE setShowLimits NOTIFY appearanceChanged)
	// The Plot moves smoothly while it follows (TraceView::glide), its user's
	// choice; on until turned off. How it is looked at, as Follow is: no step.
	Q_PROPERTY(bool glide READ glide WRITE setGlide NOTIFY appearanceChanged)
	// Each number in a lane of its own, with its own values (analysis, L).
	Q_PROPERTY(bool stacked READ stacked WRITE setStacked NOTIFY appearanceChanged)
	// Bumped whenever a curve's colour, multiplier, offset or points change.
	Q_PROPERTY(quint64 appearanceRevision READ appearanceRevision NOTIFY appearanceChanged)
	// Where the Plot's changes go as steps (UR-1): curves plotted and taken
	// off ("plot.curves", by path, with their place and colour), a curve's look
	// ("plot.look", by path), the Plot's points ("plot.points"), its limit
	// lines ("plot.limits") and its numbers stacked in lanes or not
	// ("plot.stack"). A provider gives its traces its own history; null
	// records nothing. restore() is never a step.
	Q_PROPERTY(telemetry::ux::UndoHistory* history READ history WRITE setHistory NOTIFY historyChanged)
	// Who writes every reading of a recording into a file, for not all of a long one are here;
	// null for a live Plot, which has its own. May still change.
	Q_PROPERTY(telemetry::ux::ValuesSaver* saver READ saver NOTIFY saverChanged)
public:
	static constexpr qint64 keptNs = 600'000'000'000; // ten minutes
	static constexpr std::size_t keptReadings = 65'536;
	// Every ring together: 16,777,216 readings, 256 MB (64 MB until WL-7:
	// this runs on a PC, and 8192 values read once a second fill ten
	// minutes with 4.9 million). Past it the oldest go first - of values no
	// longer watched, then of values not plotted, the plotted last.
	static constexpr std::size_t keptTotal = 16'777'216;
	static constexpr int limit = 16;

	explicit WatchTraces(QObject* parent = nullptr);
	~WatchTraces() override;
	// Another Plot on the same readings (LP-2): its own curves, colours,
	// looks, points, stacking and steps, every ring shared - a value drawn in
	// two Plots costs its readings once. Owned by parent (C++ ownership). A
	// TracePlot takes it as `traces`, beside the `provider` whose readings
	// they are (PlotFeed::forPlot).
	// Frames, paths, recordings and clear() given to any of them reach all,
	// and every one hears appended().
	Q_INVOKABLE telemetry::ux::WatchTraces* newPlot(QObject* parent);
	// Whether other is a Plot on these readings: this one, or one newPlot() made
	// from any of them.
	[[nodiscard]] bool sharesReadings(const WatchTraces& other) const noexcept { return store_ == other.store_; }
	// Whether path is on this Plot or on another on the same readings: the
	// cap keeps a value plotted anywhere to the last.
	[[nodiscard]] bool plottedAnywhere(const QString& path) const;

	// The paths the next frames' rows are: a row's series (its Field id and
	// its leaf, WatchFrameRow) to the value's path, for one membership of the
	// Watchlist. The provider gives them again when the membership changes,
	// at the time of the frame that brought the change (0: now): a value
	// that left or came back breaks its line just before it.
	[[nodiscard]] quint64 membership() const noexcept { return store_->membership; }
	void setPaths(quint64 membership, QHash<quint64, QString> paths, QHash<QString, bool> categorical = {}, qint64 at = 0);
	// An enum value's state names by code, for its lane and its chip (LP-1d).
	void setStates(const QString& path, QHash<qint64, QString> names);
	// The code a reading's number stands for, as setStates keys it: the
	// number cut to what a qint64 holds, so that a 64-bit code never makes
	// an out-of-range conversion.
	[[nodiscard]] static qint64 stateCode(double number) noexcept
	{
		constexpr double limit = 9223372036854775808.0; // 2^63
		if (!(number > -limit))
			return std::numeric_limits<qint64>::min();
		return number >= limit ? std::numeric_limits<qint64>::max() : static_cast<qint64>(number);
	}
	// A value's unit as its device declares it (VL-1), for its chip, its
	// difference and its Measure row; empty where it declares none.
	void setUnit(const QString& path, const QString& unit);
	Q_INVOKABLE QString unit(const QString& path) const;
	// With how many digits after the point its device wants a reading shown, -1 where
	// it does not say, and the two texts a reading has then: the one that is drawn,
	// "230.1", and all of it, "230.1234", for the tooltip. May still change.
	struct Drawn {
		QString text, whole;
	};
	void setDecimals(const QString& path, int decimals, std::function<Drawn(double)> drawn = {});
	Q_INVOKABLE int decimals(const QString& path) const;
	// "" where the device says nothing of decimals, or value is no number.
	Q_INVOKABLE QString drawnText(const QString& path, const QVariant& value) const;
	// "" where the text that is drawn is all of it.
	Q_INVOKABLE QString wholeText(const QString& path, const QVariant& value) const;
	// The range its device declares for a value (VL-1), for the chip that
	// marks a reading past it (VL-3f): the bounds as numbers and the words
	// for a reading above, below or outside (NaN) it, and the bounds as the
	// device's type writes them. clearRange() for none.
	void setRange(const QString& path, double low, double high, const QString& above, const QString& below,
	              const QString& outside, const QString& lowText = {}, const QString& highText = {});
	void clearRange(const QString& path);
	// The user's own limits (S4-H), by path, every one at once; NaN for a
	// bound not set. They are the value's, whichever window shows it.
	struct Limits {
		double low = std::numeric_limits<double>::quiet_NaN();
		double high = std::numeric_limits<double>::quiet_NaN();
		bool operator==(const Limits& other) const;
	};
	void setLimits(QHash<QString, Limits> limits);
	// What bounds a number, for the Plot's lines (VL-3): the device's range
	// and the user's limits, finite bounds only; none for a state.
	struct Bound {
		double value = 0;
		bool upper = false;
		bool own = false; // the user's limit, not the device's
		QString name;     // "max", "min", "high limit", "low limit"
		QString number;   // "300 V"
	};
	[[nodiscard]] QVector<Bound> bounds(const QString& path) const;
	// The same in words, for a tooltip: "Device's range 0 to 300 V · limits
	// 200 to 250 V"; empty with neither.
	Q_INVOKABLE QString boundsWords(const QString& path) const;
	// The words for a reading of path past its device's range ("Above the
	// device's range, 0 to 300 V"); empty within it, for a state, or with no range.
	Q_INVOKABLE QString beyondWords(const QString& path, const QVariant& value) const;
	// Every reading kept, over every ring.
	[[nodiscard]] std::size_t total() const noexcept { return store_->total; }
	// A completed read: each of its rows appended to its value's ring. This is
	// the provider's door and is shaped by the protocol: a series is
	// `id | leaf << 32` (setPaths), and a row counts as a reading only when the
	// frame is Current and its native, item and value statuses are 0 - three of
	// them default to -1, "no reading". A row that carries a value but has a
	// status left at -1 is drawn as a gap, and says so once as a warning. A
	// program with its own numbers uses append(path, reading) below.
	void append(const WatchFrame& frame);

	// A program's own samples (Q12): a number of path, with no WatchFrame,
	// no protocol ID and no setPaths. Every rule of the live readings
	// applies as it does to a frame's: the last ten minutes and at most
	// 65,536 readings of a path, and all paths together at most keptTotal
	// (256 MB), the oldest dropped first - of values no longer fed, then of
	// values not plotted, the plotted last. Nothing grows without bound;
	// setRecorded and appendRecorded are for a recording and are not these.
	//
	// The time base. Each reading carries its own time, ns, on the steady
	// clock the frames carry - std::chrono::steady_clock's own epoch, which
	// nowNs() reads - so a program that samples faster than it delivers
	// keeps the true time of every sample. A program with a clock of its own
	// converts at the door: ns = nowNs() - (its now - the sample's time). The
	// Plot's time of day comes from anchor(), the wall clock at one steady
	// instant, set by the first reading of the first path fed (or frame)
	// and never moved by append: a sample taken at a steady time shows at
	// that time's wall-clock reading. A reading older than the ring's
	// newest joins at its place by time; one more than ten minutes older
	// than the newest is dropped at once. NaN marks "no number" and breaks
	// the line, as everywhere (the Plot draws no line through it).
	// A path fed this way counts as watched, so its chip never says "not
	// read since"; it is plottable at once (plot, plotMany) and numeric -
	// a bool or an enum is fed as 0/1 or its code and drawn as a number.
	//
	// Threads. Only the thread this WatchTraces lives in, the GUI thread
	// for one a QML engine shows: the rings are not locked, and the
	// notification is queued on the application's loop (one appended() per
	// event-loop turn, as every feed). A program that samples on another
	// thread hands the readings over (queued signal, or a mutex-guarded
	// buffer drained on the GUI thread) and calls append there; a debug
	// build asserts the thread.
	//
	// One notification per call, whatever the number of readings: a burst
	// of high-rate samples is one call of the span form. An empty span or an
	// empty path does nothing.
	void append(const QString& path, TraceReading reading);
	void append(const QString& path, std::span<const TraceReading> readings);

	[[nodiscard]] const std::deque<TraceReading>* readings(const QString& path) const;
	Q_INVOKABLE bool categorical(const QString& path) const;
	// A bool's or an enum's reading in words: "true", "Idle"; an enum code
	// with no name "Code 7"; empty for a number.
	Q_INVOKABLE QString stateText(const QString& path, const QVariant& value) const;
	// The time origin every reading's ns is measured against, as this PC's
	// clock: utcMs at monotonicNs (the first frame's stamp).
	[[nodiscard]] WatchTimestamp anchor() const noexcept { return store_->anchor; }
	// The newest reading's time over every ring, or 0 before the first.
	[[nodiscard]] qint64 newestNs() const noexcept { return store_->newestNs; }
	// A steady-clock now, the frames' own clock.
	[[nodiscard]] static qint64 nowNs() noexcept;

	QStringList plotted() const { return plotted_; }
	int plotLimit() const noexcept { return limit; }
	quint64 revision() const noexcept { return store_->revision; }

	// Puts path on the Plot: empty when done, else why not, in words. One
	// step: "Plot device.Voltage".
	Q_INVOKABLE QString plot(const QString& path);
	// Takes path off the Plot, its readings kept: "Remove device.Voltage
	// from the Plot".
	Q_INVOKABLE void unplot(const QString& path);
	// Several on the Plot as one step, in order, up to the first one refused:
	// {added, refusal (why that one could not be, or empty), last (the last
	// one plotted)}. Paths on it already are passed over. A mergeKey joins
	// the step to the step before of the same key (a drop's Watchlist rows).
	Q_INVOKABLE QVariantMap plotMany(const QStringList& paths, const QString& mergeKey = {});
	// Several off it as one step; all of them is "Remove all curves from the
	// Plot".
	Q_INVOKABLE void unplotMany(const QStringList& paths);
	Q_INVOKABLE bool isPlotted(const QString& path) const { return plotted_.contains(path); }
	// Its colour's place in the plot palette: the first free one when it was
	// first plotted, kept for the path.
	Q_INVOKABLE int colorIndex(const QString& path) const { return colors_.value(path, -1); }
	// The colour place the next curve takes: the first free one (WL-10b's
	// "+ Value" shows it before Enter).
	Q_INVOKABLE int nextColorIndex() const { return freeColor(); }
	// The newest reading's number, or undefined when it brought none.
	Q_INVOKABLE QVariant latest(const QString& path) const;
	Q_INVOKABLE int count(const QString& path) const;
	// Every ring emptied; what is plotted stays.
	Q_INVOKABLE void clear();
	// The readings of these values only (the Plot's "Clear readings": the
	// curves it shows); they stay plotted and their lines start again from
	// the next reading. The pauses go once no reading is left anywhere.
	Q_INVOKABLE void clearReadings(const QStringList& paths);

	// A recording shown with the same view (TR-2): the host gives a path's
	// readings - one run's, in time order, NaN for a gap - in place of the
	// frames, and the anchor that gives them this PC's time of day. The live
	// rules do not apply to them: no ten minutes, no cap per path, and the
	// path counts as watched, so its chip never says "not read since". A
	// state value (a bool or an enum) is drawn in a lane, its names from
	// setStates.
	// A long run is not given whole: over a Thinned time a number has the
	// first, the lowest, the highest and the last reading of each piece of it,
	// a state those that differ from the one before, in place of `readings` of
	// them - about so many where that is an estimate. Its times are as those of
	// the readings given. What is saved, copied and measured says so. pieceNs is
	// how long a piece is: two readings of a number that are no further apart are
	// joined, for between them others were left out; 0, not said, and they are as
	// two that followed each other. May still change.
	struct Thinned {
		qint64 fromNs = 0, throughNs = 0, readings = 0;
		bool about = false;
		qint64 pieceNs = 0;
	};
	void setRecorded(const QString& path, std::vector<TraceReading> readings, bool states, std::vector<Thinned> thinned = {});
	// How many readings of path there were between two times where not every
	// one of them is here; nothing where every one is.
	struct Recorded {
		qint64 readings = 0;
		bool about = false;
	};
	// The host's own, and the host's to delete. May still change.
	[[nodiscard]] ValuesSaver* saver() const { return saver_; }
	void setSaver(ValuesSaver* saver);
	// The Thinned times of path, as its readings are. May still change.
	[[nodiscard]] std::span<const Thinned> thinned(const QString& path) const;
	[[nodiscard]] std::optional<Recorded> recordedBetween(const QString& path, qint64 fromNs, qint64 throughNs) const;
	// More readings of a path setRecorded gave, as a run still being written
	// brings them: in time order, after the path's own as a rule; one before
	// the newest joins at its place. Nothing for a path it never gave.
	void appendRecorded(const QString& path, const std::vector<TraceReading>& readings);
	void setAnchor(const WatchTimestamp& anchor);
	// A recorded curve of another run has its own anchor (its run's steady
	// clock origin and start, as setAnchor gives them for the run shown): its
	// readings are given to setRecorded as that run recorded them, and kept
	// where the axis puts them - counted from its own start (axisFromStart,
	// which lines it up with the run shown) or at its own time of day - so
	// every reader of readings() (the cursor, Measure, the pins, find, the
	// CSV, box zoom, the lanes) sees one time base. A zero anchor takes the
	// path back to the shared one. A path with none is as it always was.
	void setRecordedAnchor(const QString& path, const WatchTimestamp& anchor);
	[[nodiscard]] WatchTimestamp recordedAnchor(const QString& path) const { return store_->anchors.value(path, store_->anchor); }
	// What is added to a reading's own time to get the one readings() holds:
	// 0 for a path with no anchor of its own; subtract it to get a reading's
	// own time back.
	[[nodiscard]] qint64 shiftNs(const QString& path) const;
	// Whether a path with an anchor of its own is lined up on its start (true)
	// or kept at its time of day (the default: the Plot's axis). The view
	// that draws the traces sets it with its own axis.
	void setAxisFromStart(bool fromStart);
	[[nodiscard]] bool axisFromStart() const noexcept { return store_->axisFromStart; }

	// A curve's look (LP-1f), kept for its path whether it is plotted or not:
	// its own colour ("#rrggbb", or "" for its palette place), and the
	// multiplier k and offset b it is drawn with, y = k x value + b - for
	// display only, the readings stay as they were read. False, and nothing
	// changed, for a colour that is not #rrggbb or a k or b not finite. One
	// step: "Change the curve of device.Voltage".
	Q_INVOKABLE bool setAppearance(const QString& path, const QString& color, double multiplier, double offset);
	Q_INVOKABLE QString color(const QString& path) const { return appearance_.value(path).color; }
	Q_INVOKABLE double multiplier(const QString& path) const { return appearance_.value(path).multiplier; }
	Q_INVOKABLE double offset(const QString& path) const { return appearance_.value(path).offset; }
	// Its measurement points: 0 as the Plot, 1 shown, 2 hidden. One step,
	// "Change the points of device.Voltage", merged with the next for the
	// same curve within two seconds.
	Q_INVOKABLE void setPoints(const QString& path, int mode);
	Q_INVOKABLE int points(const QString& path) const { return appearance_.value(path).points; }
	// Whether its points are drawn, the Plot's setting applied.
	Q_INVOKABLE bool pointsShown(const QString& path) const;
	bool showPoints() const noexcept { return showPoints_; }
	// One step: "Show measurement points", "Hide measurement points".
	void setShowPoints(bool show);
	bool showLimits() const noexcept { return showLimits_; }
	// One step: "Show limit lines", "Hide limit lines".
	void setShowLimits(bool show);
	bool glide() const noexcept { return glide_; }
	void setGlide(bool glide);
	bool stacked() const noexcept { return stacked_; }
	// One step: "Stack the numbers in lanes", "Put the numbers on one axis".
	void setStacked(bool stacked);
	quint64 appearanceRevision() const noexcept { return appearanceRevision_; }
	UndoHistory* history() const { return history_; }
	void setHistory(UndoHistory* history);
	// What a project keeps of the Plot: the curves plotted, in order, and
	// every curve's look, the Plot's points, its limit lines and its stacking;
	// restore() plots them again, recording no step.
	Q_INVOKABLE QVariantMap capture() const;
	Q_INVOKABLE bool restore(const QVariantMap& state);
	// Every line ends here - the Watchlist stopped, the device went - so
	// the time not read is never drawn as if it were.
	// Why nothing was read for a while (LP-1g): the Watchlist stopped, or
	// the device gone. From the break to the next reading; to 0 while it lasts.
	// NotRecorded: between two runs of a recording shown one after another
	// (TR-4), from one run's last reading to the next run's first.
	enum class PauseReason : quint8 { Stopped, Disconnected, NotRecorded };
	struct Pause {
		qint64 fromNs = 0, toNs = 0;
		PauseReason reason = PauseReason::Stopped;
		// Of a recording: why nothing was recorded, in words for inside a sentence ("the disk
		// was full"), and whether something went wrong. May still change.
		QString why{};
		bool wrong = false;
		// Whether the readings after it are of the device those before it are of; and the
		// connections they came over (WatchFrame::source), 0: not known. May still change.
		SameDevice next = SameDevice::Yes;
		quint32 before = 0, after = 0;
	};
	void breakAll(PauseReason reason = PauseReason::Stopped);
	// Which device a connection is to (its native session, as WatchFrame::source has it), once
	// it has said it; a connection has one. A pause between the readings of two devices says
	// so: the same path is another quantity there. May still change.
	void setDevice(const DeviceSaid& device, quint32 connection);
	// A recording's own pauses in place of the live ones (TR-4): the gaps
	// between the runs it shows, in time order, each ended (toNs set).
	void setRecordedPauses(std::deque<Pause> pauses);
	// The last 1,024 pauses, oldest first.
	[[nodiscard]] const std::deque<Pause>& pauses() const noexcept { return store_->pauses; }
	// Whether path is in the Watchlist now; one that left keeps its readings.
	Q_INVOKABLE bool watched(const QString& path) const { return store_->watched.contains(path); }
	// This PC's time of path's newest reading with a value, NaN when none.
	Q_INVOKABLE double lastReadUtcMs(const QString& path) const;
	// What the Watchlist's optional columns show (S4-H), over the readings
	// of path kept (the last ten minutes) that carry a number: {count,
	// minimum, maximum, mean}, and lastUtcMs as lastReadUtcMs gives it.
	// {count: 0} with no number kept; empty for a path never read.
	Q_INVOKABLE QVariantMap recent(const QString& path) const;
	// Why path cannot be plotted, or empty: a value whose readings are not a
	// number, a bool or an enum (text). A drop passes such a value over and
	// plots the rest.
	Q_INVOKABLE QString refusal(const QString& path) const;

Q_SIGNALS:
	void appended();
	void plottedChanged();
	void appearanceChanged();
	void historyChanged();
	void saverChanged();

private:
	struct Trace {
		std::deque<TraceReading> readings;
		WatchValueType type;
		bool categorical = false;
		qint64 shift = 0; // already added to every reading's ns (setRecordedAnchor)
		std::vector<Thinned> thinned; // in time order, shifted as the readings are
	};
	// Moves the readings of every path with an anchor of its own to where
	// shiftNs() puts them now.
	void rebase();
	void push(Trace& trace, const TraceReading& reading);
	// A curve on the Plot as a "plot.curves" fragment, and a look as a
	// "plot.look" one ({color, k, b, points}; none for a plain look).
	QVariantMap curveFragment(const QString& path) const;
	QVariantMap lookState(const QString& path) const;
	int record(const QString& text, const QString& kind, QVariantMap before, QVariantMap after,
	           const QString& mergeKey = {});
	// A step's states back, recording nothing.
	UndoOutcome apply(const QString& kind, const QVariantMap& state, const QStringList& keys);
	// The first colour no curve on the Plot uses.
	int freeColor() const;
	void enforceCap();
	// What its two connections say of the devices, as far as they have said it; whether that is new.
	bool judge(Pause& pause) const;
	void announce();

	// The readings and what they are, shared by every Plot made from one
	// WatchTraces (newPlot).
	struct Store {
		QHash<QString, Trace> traces;
		QHash<QString, WatchTimestamp> anchors;
		bool axisFromStart = false;
		QHash<quint64, QString> paths;
		QSet<QString> watched;
		// Paths a program feeds with append(path, ...): watched, whatever the
		// Watchlist's membership says.
		QSet<QString> fed;
		std::deque<Pause> pauses;
		// The devices by their connections, whose numbers only rise; and the one read last.
		std::map<quint32, DeviceSaid> devices;
		quint32 readOver = 0;
		QHash<QString, bool> categorical;
		QHash<QString, QHash<qint64, QString>> states;
		QHash<QString, QString> units;
		struct Decimals {
			int count = -1;
			std::function<Drawn(double)> drawn;
		};
		QHash<QString, Decimals> decimals;
		struct Range {
			double low = 0, high = 0;
			QString above, below, outside;
			QString lowText, highText;
			bool operator==(const Range& other) const
			{
				return low == other.low && high == other.high && above == other.above && below == other.below &&
				       outside == other.outside && lowText == other.lowText && highText == other.highText;
			}
		};
		QHash<QString, Range> ranges;
		QHash<QString, Limits> limits;
		WatchTimestamp anchor;
		quint64 membership = ~quint64{0};
		qint64 newestNs = 0;
		std::size_t total = 0;
		quint64 revision = 0;
		bool announcing = false;
		// A frame row with a value and a status left at the default said so.
		bool warnedDefaults = false;
		// Every Plot on these readings.
		QList<QPointer<WatchTraces>> views;
	};
	WatchTraces(std::shared_ptr<Store> store, QObject* parent);
	std::shared_ptr<Store> store_;
	QStringList plotted_;
	QHash<QString, int> colors_;
	struct Appearance {
		QString color;
		double multiplier = 1, offset = 0;
		int points = 0;
		bool plain() const { return color.isEmpty() && multiplier == 1 && offset == 0 && points == 0; }
	};
	QHash<QString, Appearance> appearance_;
	bool showPoints_ = false, stacked_ = false, showLimits_ = true, glide_ = true;
	quint64 appearanceRevision_ = 0;
	QPointer<UndoHistory> history_;
	QPointer<ValuesSaver> saver_;
	UndoFunctions target_;
	// Set while restore() works: what it changes is no step.
	bool quiet_ = false;
};
} // namespace telemetry::ux
#endif

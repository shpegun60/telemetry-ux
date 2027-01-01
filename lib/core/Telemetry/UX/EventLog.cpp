/*
 * @file EventLog.cpp
 * @brief The window's Log and Problems: what happened, and what is wrong now.
 * @author Ruslan Kovtun (shpegun60)
 * SPDX-License-Identifier: MIT
 */
#include "EventLog.hpp"
#include <QtCore/QCoreApplication>
#include <QtCore/QDir>
#include <QtCore/QMetaMethod>
#include <QtCore/QSaveFile>
#include <QtCore/QUrl>
#include <algorithm>
#include <iterator>
#include <utility>

namespace telemetry::ux {

namespace {
int clampedSeverity(int severity) noexcept
{
	return std::clamp(severity, static_cast<int>(Severity::Info), static_cast<int>(Severity::Error));
}

QString timeText(const QDateTime& time)
{
	return time.toString(QStringLiteral("hh:mm:ss"));
}

// A line on its own has to say the day too: in a file, in a message.
QString stampText(const QDateTime& time)
{
	return time.toString(QStringLiteral("yyyy-MM-dd hh:mm:ss"));
}

QStringList itemsOf(const QVariant& value)
{
	QStringList items;
	const auto entries = value.toList();
	for (const auto& item : entries)
		if (const auto text = item.toString(); !text.isEmpty())
			items << text;
	return items;
}

// A grouped event's list after its line in a text export: every item.
QString itemLines(const QStringList& items)
{
	QString out;
	for (const auto& item : items)
		out += QStringLiteral("    ") + item + QLatin1Char('\n');
	return out;
}

// A summary's first line: what "Resolved: " is followed by.
QString firstLine(const QString& text)
{
	const auto end = text.indexOf(QLatin1Char('\n'));
	return end < 0 ? text : text.left(end);
}
} // namespace

LogModel::LogModel(QObject* parent) : QAbstractListModel(parent)
{
	dueTimer_.setSingleShot(true);
	dueTimer_.setTimerType(Qt::PreciseTimer);
	connect(&dueTimer_, &QTimer::timeout, this, &LogModel::showHeld);
}

QString LogModel::severityWord(int severity)
{
	switch (clampedSeverity(severity)) {
		case Severity::Error:
			return tr("Error");
		case Severity::Warning:
			return tr("Warning");
		default:
			return tr("Info");
	}
}

int LogModel::severityOf(const QVariant& result)
{
	bool whole = false;
	const int number = result.toInt(&whole);
	if (!whole || number < int(Outcome::None) || number > int(Outcome::Differs))
		return -1;
	switch (Outcome(number)) {
		case Outcome::None:
		case Outcome::Done:
			return Severity::Info;
		case Outcome::Accepted:
		case Outcome::Unknown:
		case Outcome::Differs:
			return Severity::Warning;
		case Outcome::Refused:
			return Severity::Error;
	}
	return -1;
}

QString LogModel::detailText(const QStringList& items)
{
	if (items.isEmpty())
		return {};
	const auto shown = items.mid(0, detailLines).join(QLatin1Char('\n'));
	const auto rest = static_cast<int>(items.size()) - detailLines;
	return rest > 0 ? shown + QLatin1Char('\n') + tr("and %n more", nullptr, rest) : shown;
}

QString LogModel::lineText(const QString& path, const QString& values, const QString& text)
{
	if (path.isEmpty())
		return values.isEmpty() ? text : values + QStringLiteral("  ") + text;
	auto target = values.isEmpty() ? path : path + QLatin1Char(' ') + values;
	return text.isEmpty() ? target : target + QStringLiteral("  ") + text;
}

QString LogModel::words(const Entry& entry)
{
	return entry.times < 2 ? entry.text
	                       : tr("%1 %L2 times, last at %3").arg(entry.text).arg(entry.times).arg(timeText(entry.last));
}

QString LogModel::line(const Entry& entry)
{
	return lineText(entry.path, entry.values, words(entry));
}

QVariantMap LogModel::mapOf(const Entry& entry)
{
	return {{QStringLiteral("number"), entry.number},     {QStringLiteral("time"), entry.time},
	        {QStringLiteral("timeText"), timeText(entry.time)}, {QStringLiteral("severity"), entry.severity},
	        {QStringLiteral("source"), entry.source},     {QStringLiteral("kind"), entry.kind},
	        {QStringLiteral("path"), entry.path},         {QStringLiteral("values"), entry.values},
	        {QStringLiteral("text"), words(entry)},       {QStringLiteral("detail"), detailText(entry.items)},
	        {QStringLiteral("line"), line(entry)}};
}

QVariantMap LogModel::last() const
{
	return entries_.empty() ? QVariantMap{} : mapOf(entries_.front());
}

void LogModel::setDevice(const QString& name)
{
	if (device_ == name)
		return;
	device_ = name;
	Q_EMIT deviceChanged();
}

QString LogModel::clearedText() const
{
	return cleared_.empty() ? QString{} : clearedAt_.toString(QStringLiteral("hh:mm"));
}

LogEvent LogModel::eventOf(const QVariantMap& event)
{
	const auto word = [&event](const char* name) { return event.value(QString::fromLatin1(name)).toString(); };
	LogEvent out;
	const auto result = event.value(QStringLiteral("result"));
	if (severityOf(result) >= 0)
		out.result = Outcome(result.toInt());
	out.severity = event.value(QStringLiteral("severity")).toInt();
	out.source = word("source");
	out.text = word("text");
	out.kind = word("kind");
	out.path = word("path");
	out.values = word("values");
	out.key = word("key");
	out.items = itemsOf(event.value(QStringLiteral("items")));
	out.join = event.value(QStringLiteral("join")).toBool();
	return out;
}

void LogModel::append(int severity, const QString& source, const QString& text)
{
	LogEvent event;
	event.severity = severity;
	event.source = source;
	event.text = text;
	const QPointer<LogModel> alive(this);
	takePosted();
	if (alive)
		take({std::move(event)});
}

quint64 LogModel::record(const QVariantMap& event)
{
	const QPointer<LogModel> alive(this);
	takePosted();
	return alive ? take({eventOf(event)}) : 0;
}

void LogModel::post(LogEvent event)
{
	if (!event.time.isValid())
		event.time = QDateTime::currentDateTime();
	const std::lock_guard guard(postedLock_);
	posted_.push_back(std::move(event));
	// Asked for once, by the first of them.
	if (posted_.size() == 1)
		QMetaObject::invokeMethod(this, &LogModel::takePosted, Qt::QueuedConnection);
}

std::vector<LogEvent> LogModel::posted() const
{
	const std::lock_guard guard(postedLock_);
	return posted_;
}

void LogModel::takePosted()
{
	std::vector<LogEvent> events;
	{
		const std::lock_guard guard(postedLock_);
		events.swap(posted_);
	}
	if (!events.empty())
		take(std::move(events));
}

LogModel::Entry LogModel::entryOf(LogEvent event)
{
	Entry entry;
	entry.severity = event.result ? severityOf(int(*event.result)) : clampedSeverity(event.severity);
	entry.pending = event.result == Outcome::None && !event.key.isEmpty();
	entry.source = std::move(event.source);
	entry.text = std::move(event.text);
	entry.kind = std::move(event.kind);
	entry.path = std::move(event.path);
	entry.values = std::move(event.values);
	entry.items = std::move(event.items);
	entry.key = std::move(event.key);
	entry.time = event.time.isValid() ? event.time : QDateTime::currentDateTime();
	entry.last = entry.time;
	return entry;
}

// Oldest first. What changes a line that is there is told first, then all that is new comes in at once: a
// view lays itself out once, however many there are. The number of the last one's line.
quint64 LogModel::take(std::vector<LogEvent> events)
{
	const QPointer<LogModel> alive(this);
	const bool heard = isSignalConnected(QMetaMethod::fromSignal(&LogModel::added));
	std::vector<Entry> fresh;
	QHash<QString, std::ptrdiff_t> freshKeys;
	// What is told of: a new line by its place in fresh, a line that was there by its number.
	struct Told {
		std::ptrdiff_t at = -1;
		QVariantMap line;
	};
	std::vector<Told> told;
	std::vector<quint64> touched;
	quint64 number = 0;
	std::ptrdiff_t lastFresh = -1;
	const int errorsBefore = errors_;
	bool clearedLess = false;

	// From the newest on: those of now, then those there were.
	const auto lines = std::ptrdiff_t(entries_.size());
	const auto entryAt = [&](std::ptrdiff_t at) -> Entry& {
		const auto now = std::ssize(fresh);
		return at < now ? fresh[std::size_t(now - 1 - at)] : entries_[std::size_t(at - now)];
	};
	const auto changed = [&](std::ptrdiff_t at) {
		const auto now = std::ssize(fresh);
		lastFresh = at < now ? now - 1 - at : -1;
		if (at >= now) {
			number = entryAt(at).number;
			if (std::find(touched.cbegin(), touched.cend(), number) == touched.cend())
				touched.push_back(number);
		}
	};

	for (auto& event : events) {
		// What was answered with a refusal has a line of its own always.
		const bool joins = event.join, answered = event.result.has_value();
		auto entry = entryOf(std::move(event));

		std::ptrdiff_t place = -1;
		if (!entry.key.isEmpty()) {
			if (held_.erase(entry.key) == 0) {
				if (const auto now = freshKeys.constFind(entry.key); now != freshKeys.cend())
					place = std::ssize(fresh) - 1 - *now;
				else if (const auto there = keyed_.constFind(entry.key); there != keyed_.cend())
					place = std::ssize(fresh) + rowOf(*there);
				// One that is under way and was cleared: its end is an event of its own,
				// and the line that waits for it does not come back.
				if (place < 0 && std::erase_if(cleared_, [&entry](const Entry& each) { return each.pending && each.key == entry.key; }) > 0)
					clearedLess = true;
			}
			if (place >= 0) {
				// Already a line: this event takes its place, at its time.
				auto& shown = entryAt(place);
				if (place >= std::ssize(fresh))
					errors_ += (entry.severity == Severity::Error) - (shown.severity == Severity::Error);
				const bool ends = shown.pending && !entry.pending;
				entry.time = shown.time;
				entry.last = shown.last;
				entry.number = shown.number;
				shown = std::move(entry);
				changed(place);
				if (heard && ends)
					told.push_back({lastFresh, mapOf(shown)});
				continue;
			}
			if (entry.pending) {
				// Under way: a line only if it is still under way at the threshold.
				const auto serial = ++heldSerial_;
				const auto key = entry.key;
				held_[key] = Held{std::move(entry), serial};
				due_.push_back({key, serial, QDeadlineTimer(progressThresholdMs, Qt::PreciseTimer)});
				number = 0;
				lastFresh = -1;
				continue;
			}
		}
		if (joins && (entry.severity < Severity::Error || !answered)) {
			for (std::ptrdiff_t at = 0; at < std::min<std::ptrdiff_t>(std::ssize(fresh) + lines, joinedAcross); ++at) {
				const auto& there = entryAt(at);
				// What happened in between keeps its place: only other lines of the
				// same kind, another slider's, may stand above it.
				const bool alike = there.joins && there.severity == entry.severity && there.kind == entry.kind && there.text == entry.text;
				if (!alike)
					break;
				if (there.path != entry.path || there.source != entry.source)
					continue;
				if (there.last.msecsTo(entry.time) < joinedWithinMs && there.time.msecsTo(entry.time) < joinedAtMostMs)
					place = at;
				break;
			}
			entry.joins = true;
		}
		if (place >= 0) {
			auto& shown = entryAt(place);
			shown.values = entry.values;
			shown.last = entry.time;
			++shown.times;
			changed(place);
			// Told as what it is, one event at its own time.
			if (heard) {
				entry.number = shown.number;
				told.push_back({lastFresh, mapOf(entry)});
			}
			continue;
		}
		fresh.push_back(std::move(entry));
		lastFresh = std::ssize(fresh) - 1;
		if (!fresh.back().key.isEmpty())
			freshKeys.insert(fresh.back().key, lastFresh);
		if (heard && !fresh.back().pending)
			told.push_back({lastFresh, mapOf(fresh.back())});
	}
	waitForHeld();

	if (clearedLess)
		Q_EMIT clearedChanged();
	if (!alive)
		return 0;
	for (const auto each : touched) {
		const auto at = index(rowOf(each));
		if (at.isValid())
			Q_EMIT dataChanged(at, at);
		if (!alive)
			return 0;
	}
	const bool newestChanged = !fresh.empty() || (!touched.empty() && !entries_.empty() &&
	                                              std::find(touched.cbegin(), touched.cend(), entries_.front().number) != touched.cend());
	const bool more = !fresh.empty();
	// The numbers are given as they come in; those beyond the log's room never do.
	const auto many = quint64(fresh.size());
	const auto first = more ? insert(std::move(fresh)) : 0;
	if (!alive)
		return 0;
	if (!more && errors_ != errorsBefore)
		Q_EMIT countChanged();
	if (!alive)
		return 0;
	if (newestChanged)
		Q_EMIT lastChanged();
	for (auto& each : told) {
		if (!alive)
			return 0;
		if (each.at >= 0)
			each.line.insert(QStringLiteral("number"), first + quint64(each.at));
		Q_EMIT added(each.line);
	}
	return lastFresh >= 0 && quint64(lastFresh) < many ? first + quint64(lastFresh) : number;
}
quint64 LogModel::insert(std::vector<Entry> fresh)
{
	const QPointer<LogModel> alive(this);
	std::vector<LogEvent> told;
	if (isSignalConnected(QMetaMethod::fromSignal(&LogModel::appended)))
		for (const auto& each : fresh) {
			LogEvent event;
			event.severity = each.severity;
			event.source = each.source;
			event.text = line(each);
			told.push_back(std::move(event));
		}
	const auto all = fresh.size();
	// More at once than there is room for: the oldest of them are gone before they are seen.
	if (all > std::size_t(maxEntries)) {
		fresh.erase(fresh.begin(), fresh.end() - maxEntries);
		dropped_ = true;
	}
	trimCleared(fresh.size());
	if (!alive)
		return 0;
	// The oldest leave first, before the newest come in as row 0.
	if (const auto over = std::ssize(entries_) + std::ssize(fresh) - maxEntries; over > 0) {
		beginRemoveRows({}, count() - int(over), count() - 1);
		if (!alive)
			return 0;
		for (std::ptrdiff_t each = 0; each < over; ++each) {
			errors_ -= entries_.back().severity == Severity::Error;
			if (keyed_.value(entries_.back().key) == entries_.back().number)
				keyed_.remove(entries_.back().key);
			entries_.pop_back();
		}
		dropped_ = true;
		endRemoveRows();
		if (!alive)
			return 0;
	}
	const auto first = lastNumber_ + 1;
	lastNumber_ += all;
	beginInsertRows({}, 0, int(fresh.size()) - 1);
	if (!alive)
		return 0;
	auto number = first + (all - fresh.size());
	for (auto& each : fresh) {
		each.number = number++;
		errors_ += each.severity == Severity::Error;
		if (!each.key.isEmpty())
			keyed_.insert(each.key, each.number);
		entries_.push_front(std::move(each));
	}
	endInsertRows();
	if (!alive)
		return 0;
	Q_EMIT countChanged();
	for (const auto& each : told) {
		if (!alive)
			return 0;
		Q_EMIT appended(each.severity, each.source, each.text);
	}
	return first;
}

void LogModel::showHeld()
{
	std::vector<Entry> fresh;
	while (!due_.empty()) {
		const auto& due = due_.front();
		const auto found = held_.find(due.key);
		const bool waits = found != held_.end() && found->second.serial == due.serial;
		if (waits && !due.at.hasExpired())
			break;
		if (waits) {
			fresh.push_back(std::move(found->second.entry));
			held_.erase(found);
		}
		due_.pop_front();
	}
	waitForHeld();
	if (fresh.empty())
		return;
	const QPointer<LogModel> alive(this);
	insert(std::move(fresh));
	if (alive)
		Q_EMIT lastChanged();
}

void LogModel::waitForHeld()
{
	while (!due_.empty()) {
		const auto found = held_.find(due_.front().key);
		if (found != held_.end() && found->second.serial == due_.front().serial)
			break;
		due_.pop_front();
	}
	if (due_.empty())
		dueTimer_.stop();
	else if (!dueTimer_.isActive())
		dueTimer_.start(std::max<int>(0, int(due_.front().at.remainingTime())));
}

int LogModel::rowOf(quint64 number) const
{
	// The numbers go down with the rows, whatever the times do.
	const auto at = std::lower_bound(entries_.cbegin(), entries_.cend(), number,
	                                 [](const Entry& entry, quint64 wanted) { return entry.number > wanted; });
	return at != entries_.cend() && at->number == number ? int(at - entries_.cbegin()) : -1;
}

QVariantMap LogModel::errorAfter(quint64 number) const
{
	for (std::size_t row = 0; row < entries_.size() && entries_[row].number > number; ++row)
		if (entries_[row].severity == Severity::Error) {
			auto line = mapOf(entries_[row]);
			line.insert(QStringLiteral("newer"), int(row));
			return line;
		}
	return {};
}

// What was cleared is kept only as long as there is room for it beside what comes.
void LogModel::trimCleared(std::size_t coming)
{
	const auto before = cleared_.size();
	while (!cleared_.empty() && entries_.size() + coming + cleared_.size() > std::size_t(maxEntries)) {
		cleared_.pop_back();
		clearedDropped_ = true;
	}
	if (cleared_.size() != before)
		Q_EMIT clearedChanged();
}

void LogModel::clear()
{
	const QPointer<LogModel> alive(this);
	takePosted();
	if (!alive || entries_.empty())
		return;
	beginResetModel();
	if (!alive)
		return;
	cleared_ = std::exchange(entries_, {});
	keyed_.clear();
	clearedAt_ = QDateTime::currentDateTime();
	clearedDropped_ = std::exchange(dropped_, false);
	errors_ = 0;
	endResetModel();
	if (!alive)
		return;
	Q_EMIT countChanged();
	if (alive)
		Q_EMIT clearedChanged();
	if (alive)
		Q_EMIT lastChanged();
}

void LogModel::undoClear()
{
	const QPointer<LogModel> alive(this);
	takePosted();
	if (!alive || cleared_.empty())
		return;
	const bool newest = entries_.empty();
	beginInsertRows({}, count(), count() + clearedCount() - 1);
	if (!alive)
		return;
	for (auto& each : cleared_) {
		errors_ += each.severity == Severity::Error;
		if (!each.key.isEmpty() && !keyed_.contains(each.key))
			keyed_.insert(each.key, each.number);
		entries_.push_back(std::move(each));
	}
	cleared_.clear();
	dropped_ |= clearedDropped_;
	endInsertRows();
	if (!alive)
		return;
	Q_EMIT countChanged();
	if (alive)
		Q_EMIT clearedChanged();
	if (alive && newest)
		Q_EMIT lastChanged();
}

QString LogModel::newest() const
{
	return entries_.empty() ? QString{} : line(entries_.front());
}

QString LogModel::textOf(const Entry& entry)
{
	return stampText(entry.time) + QStringLiteral("  ") + severityWord(entry.severity) + QStringLiteral("  ") + entry.source +
	       QStringLiteral("  ") + line(entry) + QLatin1Char('\n') + itemLines(entry.items);
}

QString LogModel::text() const
{
	// Said a moment ago and in at the next turn: the whole log has it already, and an operation's later word in
	// the place of its line and at its time, as take() puts it there.
	std::vector<Entry> fresh;
	QHash<QString, std::size_t> freshKeys;
	QHash<quint64, Entry> changed;
	for (auto& event : posted()) {
		auto entry = entryOf(std::move(event));
		if (!entry.key.isEmpty()) {
			if (const auto now = freshKeys.constFind(entry.key); now != freshKeys.cend()) {
				entry.time = entry.last = fresh[*now].time;
				fresh[*now] = std::move(entry);
				continue;
			}
			if (const auto there = keyed_.constFind(entry.key); there != keyed_.cend() && !held_.contains(entry.key)) {
				changed.insert(*there, std::move(entry));
				continue;
			}
			// Under way, and not for long yet.
			if (entry.pending)
				continue;
			freshKeys.insert(entry.key, fresh.size());
		}
		fresh.push_back(std::move(entry));
	}
	QString out;
	for (auto entry = entries_.crbegin(); entry != entries_.crend(); ++entry) {
		auto now = changed.find(entry->number);
		if (now != changed.end())
			now->time = now->last = entry->time;
		out += textOf(now != changed.end() ? *now : *entry);
	}
	for (const auto& entry : fresh)
		out += textOf(entry);
	return out;
}

QString LogModel::text(const QVariantList& rows) const
{
	std::vector<int> chosen;
	for (const auto& row : rows)
		if (const int at = row.toInt(); at >= 0 && at < count())
			chosen.push_back(at);
	// Oldest first, as a file is read.
	std::sort(chosen.begin(), chosen.end(), std::greater<>());
	QString out;
	for (const int row : chosen)
		out += textOf(entries_[static_cast<std::size_t>(row)]);
	return out;
}

QString LogModel::fileText() const
{
	return heading(count() == 1 ? tr("1 event") : tr("%L1 events").arg(count())) + text();
}

QString LogModel::fileText(const QVariantList& rows, const QString& chosenBy) const
{
	return heading(tr("%L1 of %L2 events, %3").arg(rows.size()).arg(count()).arg(chosenBy)) + text(rows);
}

QString LogModel::heading(const QString& what) const
{
	const auto who = device_.isEmpty() ? QCoreApplication::applicationName() : device_;
	return tr("Log of %1, saved %2. %3.")
	           .arg(who, QDateTime::currentDateTime().toString(QStringLiteral("yyyy-MM-dd hh:mm")), what) +
	       QStringLiteral("\n\n");
}

QString LogModel::fileName(const QString& title) const
{
	auto who = title.isEmpty() ? device_ : title;
	// What a file's name cannot hold on one system or another, and a comma.
	for (const auto letter : QStringLiteral("\\/:*?\"<>|,"))
		who.remove(letter);
	who = who.simplified();
	const auto when = QDateTime::currentDateTime().toString(QStringLiteral("yyyy-MM-dd hhmm"));
	return who.isEmpty()     ? tr("Log %1.txt").arg(when)
	       : title.isEmpty() ? tr("%1 log %2.txt").arg(who, when)
	                         : tr("%1 %2.txt").arg(who, when);
}

QString LogModel::saveTo(const QString& localFile) const
{
	return saveText(localFile, text());
}

QString LogModel::saveTo(const QString& localFile, const QVariantList& rows) const
{
	return saveText(localFile, text(rows));
}

QString LogModel::saveText(const QString& localFile, const QString& capturedText) const
{
	const auto path = localFile.startsWith(QStringLiteral("file:")) ? QUrl(localFile).toLocalFile() : localFile;
	QSaveFile file(path);
	if (!file.open(QIODevice::WriteOnly | QIODevice::Text))
		return tr("Could not write %1: %2").arg(QDir::toNativeSeparators(path), file.errorString());
	const auto bytes = capturedText.toUtf8();
	if (file.write(bytes) != bytes.size()) {
		file.cancelWriting();
		return tr("Could not write %1: %2").arg(QDir::toNativeSeparators(path), file.errorString());
	}
	if (!file.commit())
		return tr("Could not write %1: %2").arg(QDir::toNativeSeparators(path), file.errorString());
	return {};
}

int LogModel::rowCount(const QModelIndex& parent) const
{
	return parent.isValid() ? 0 : count();
}

QVariant LogModel::data(const QModelIndex& index, int role) const
{
	if (!index.isValid() || index.row() >= count())
		return {};
	const auto& entry = entries_[static_cast<std::size_t>(index.row())];
	switch (role) {
		case Qt::DisplayRole:
		case TextRole:
			return words(entry);
		case LineRole:
			return line(entry);
		case SeverityRole:
			return entry.severity;
		case SourceRole:
			return entry.source;
		case TimeRole:
			return entry.time;
		case TimeTextRole:
			return timeText(entry.time);
		case ProblemRole:
			return entry.severity >= Severity::Warning;
		case KindRole:
			return entry.kind;
		case PathRole:
			return entry.path;
		case ValuesRole:
			return entry.values;
		case DetailRole:
			return detailText(entry.items);
		case NumberRole:
			return entry.number;
		default:
			return {};
	}
}

QHash<int, QByteArray> LogModel::roleNames() const
{
	return {{SeverityRole, "severity"}, {SourceRole, "source"}, {TimeRole, "time"},
	        {TimeTextRole, "timeText"}, {TextRole, "text"},     {ProblemRole, "problem"},
	        {KindRole, "kind"},         {PathRole, "path"},     {ValuesRole, "values"},
	        {DetailRole, "detail"},     {LineRole, "line"},     {NumberRole, "number"}};
}

LogFilterModel::LogFilterModel(LogModel* log, QObject* parent) : QSortFilterProxyModel(parent)
{
	setSourceModel(log);
}

LogModel* LogFilterModel::log() const
{
	return qobject_cast<LogModel*>(sourceModel());
}

void LogFilterModel::setLog(LogModel* log)
{
	if (log == sourceModel())
		return;
	setSourceModel(log);
	Q_EMIT logChanged();
}

const LogModel::Entry* LogFilterModel::entry(int row) const
{
	const auto* source = log();
	const int at = source ? mapToSource(index(row, 0)).row() : -1;
	return at < 0 ? nullptr : &source->entries_[std::size_t(at)];
}

int LogFilterModel::rowOf(quint64 number) const
{
	const int at = log() ? log()->rowOf(number) : -1;
	return at < 0 ? -1 : mapFromSource(log()->index(at)).row();
}

quint64 LogFilterModel::numberAt(int row) const
{
	const auto* shown = entry(row);
	return shown ? shown->number : 0;
}

QString LogFilterModel::dayOver(int row) const
{
	const auto* shown = entry(row);
	if (!shown)
		return {};
	const auto* above = row > 0 ? entry(row - 1) : nullptr;
	const auto day = shown->time.date();
	return day == (above ? above->time.date() : QDate::currentDate()) ? QString{} : day.toString(Qt::ISODate);
}

QVariantMap LogFilterModel::after(quint64 number) const
{
	int came = 0, worst = Severity::Info;
	for (; came < rowCount(); ++came) {
		const auto* shown = entry(came);
		if (!shown || shown->number <= number)
			break;
		worst = std::max(worst, shown->severity);
	}
	return {{QStringLiteral("count"), came}, {QStringLiteral("worst"), worst}};
}

void LogFilterModel::setText(const QString& text)
{
	if (text == text_)
		return;
	beginFilterChange();
	text_ = text;
	words_ = text.split(QLatin1Char(' '), Qt::SkipEmptyParts);
	endFilterChange(QSortFilterProxyModel::Direction::Rows);
	Q_EMIT filterChanged();
}

void LogFilterModel::setMinimumSeverity(int severity)
{
	severity = clampedSeverity(severity);
	if (severity == minimumSeverity_)
		return;
	beginFilterChange();
	minimumSeverity_ = severity;
	endFilterChange(QSortFilterProxyModel::Direction::Rows);
	Q_EMIT filterChanged();
}

QVariantList LogFilterModel::sourceRows() const
{
	QVariantList rows;
	for (int row = 0; row < rowCount(); ++row)
		rows.push_back(mapToSource(index(row, 0)).row());
	return rows;
}

bool LogFilterModel::filterAcceptsRow(int sourceRow, const QModelIndex&) const
{
	const auto* source = log();
	if (!source || sourceRow >= source->count())
		return false;
	const auto& entry = source->entries_[std::size_t(sourceRow)];
	if (entry.severity < minimumSeverity_)
		return false;
	if (words_.isEmpty())
		return true;
	const auto line = LogModel::line(entry);
	const auto time = timeText(entry.time);
	// Every item of the list too, also those a row does not show. A number alone is not looked
	// for in the time: "28" would find every event of a 28th second.
	return std::all_of(words_.cbegin(), words_.cend(), [&](const QString& word) {
		const auto in = [&word](const QString& text) { return text.contains(word, Qt::CaseInsensitive); };
		return in(line) || in(entry.source) || (word.contains(QLatin1Char(':')) && time.contains(word)) ||
		       std::any_of(entry.items.cbegin(), entry.items.cend(), in);
	});
}

ProblemsModel::ProblemsModel(LogModel* log, QObject* parent) : QAbstractListModel(parent), log_(log) {}

int ProblemsModel::errorCount() const noexcept
{
	return static_cast<int>(std::count_if(problems_.begin(), problems_.end(),
	                                      [](const Problem& problem) { return problem.severity == Severity::Error; }));
}

int ProblemsModel::warningCount() const noexcept
{
	return count() - errorCount();
}

QVariantMap ProblemsModel::first() const
{
	QVariantMap out;
	if (problems_.empty())
		return out;
	const auto names = roleNames();
	for (auto name = names.cbegin(); name != names.cend(); ++name)
		out.insert(QString::fromLatin1(name.value()), data(index(0), name.key()));
	return out;
}

bool ProblemsModel::lists() const noexcept
{
	return std::any_of(problems_.begin(), problems_.end(), [](const Problem& problem) { return !problem.items.isEmpty(); });
}

bool ProblemsModel::offers() const noexcept
{
	return std::any_of(problems_.begin(), problems_.end(), [](const Problem& problem) { return !problem.fix.isEmpty() || problem.place; });
}

quint64 ProblemsModel::lineOf(const QString& key) const
{
	const int row = rowOf(key);
	return row < 0 ? 0 : problems_[static_cast<std::size_t>(row)].line;
}

void ProblemsModel::offer(const QString& key, const QString& fixText, bool place)
{
	const int row = rowOf(key);
	if (row < 0)
		return;
	auto& problem = problems_[static_cast<std::size_t>(row)];
	if (problem.fix == fixText && problem.place == place)
		return;
	problem.fix = fixText;
	problem.place = place;
	const QPointer<ProblemsModel> alive(this);
	Q_EMIT dataChanged(index(row), index(row));
	if (alive)
		Q_EMIT changed();
}

QString ProblemsModel::fixOf(const QString& key) const
{
	const int row = rowOf(key);
	return row < 0 ? QString{} : problems_[static_cast<std::size_t>(row)].fix;
}

void ProblemsModel::offerAlso(const QString& key, const QString& words)
{
	const int row = rowOf(key);
	if (row < 0 || problems_[static_cast<std::size_t>(row)].also == words)
		return;
	problems_[static_cast<std::size_t>(row)].also = words;
	const QPointer<ProblemsModel> alive(this);
	Q_EMIT dataChanged(index(row), index(row));
	if (alive)
		Q_EMIT changed();
}

void ProblemsModel::also(const QString& key)
{
	if (has(key))
		Q_EMIT alsoAsked(key);
}

void ProblemsModel::fix(const QString& key)
{
	if (has(key))
		Q_EMIT fixAsked(key);
}

void ProblemsModel::goTo(const QString& key)
{
	if (has(key))
		Q_EMIT placeAsked(key);
}

int ProblemsModel::rowOf(const QString& key) const
{
	for (std::size_t row = 0; row < problems_.size(); ++row)
		if (problems_[row].key == key)
			return static_cast<int>(row);
	return -1;
}

bool ProblemsModel::has(const QString& key) const
{
	return rowOf(key) >= 0;
}

QStringList ProblemsModel::keys(const QString& prefix) const
{
	QStringList found;
	for (const auto& problem : problems_)
		if (problem.key.startsWith(prefix))
			found << problem.key;
	return found;
}

QString ProblemsModel::text(const QVariantList& rows) const
{
	QString out;
	const auto line = [&](const Problem& problem) {
		out += stampText(problem.since) + QStringLiteral("  ") + LogModel::severityWord(problem.severity) +
		       QStringLiteral("  ") + problem.source + QStringLiteral("  ") + problem.text + QLatin1Char('\n') +
		       itemLines(problem.items);
	};
	if (rows.isEmpty()) {
		for (const auto& problem : problems_)
			line(problem);
		return out;
	}
	for (const auto& row : rows)
		if (const int at = row.toInt(); at >= 0 && at < count())
			line(problems_[static_cast<std::size_t>(at)]);
	return out;
}

void ProblemsModel::raise(const QString& key, int severity, const QString& source, const QString& text,
                          const QString& scope, const QStringList& items)
{
	put(key, severity, source, text, scope, items, true);
}

void ProblemsModel::raiseSaid(const QString& key, int severity, const QString& source, const QString& text,
                              const QString& scope, const QStringList& items)
{
	put(key, severity, source, text, scope, items, false);
}

void ProblemsModel::put(const QString& key, int severity, const QString& source, const QString& text,
                        const QString& scope, const QStringList& items, bool told)
{
	const QPointer<ProblemsModel> alive(this);
	// A problem is a warning or an error; an Info is an event, not a problem.
	const int level = std::max(clampedSeverity(severity), static_cast<int>(Severity::Warning));
	if (const int row = rowOf(key); row >= 0) {
		auto& problem = problems_[static_cast<std::size_t>(row)];
		const bool moves = problem.severity != level;
		problem.text = text;
		problem.items = items;
		problem.source = source;
		problem.scope = scope;
		if (!moves) {
			const auto at = index(row);
			Q_EMIT dataChanged(at, at);
			if (alive)
				Q_EMIT changed();
			return;
		}
		// Its severity changed: it moves to its own group, said nothing.
		auto kept = problem;
		kept.severity = level;
		if (!remove(row, false))
			return;
		problems_.reserve(problems_.size() + 1);
		const auto at = level == Severity::Error ? errorCount() : count();
		beginInsertRows({}, at, at);
		if (!alive)
			return;
		problems_.insert(problems_.begin() + at, std::move(kept));
		endInsertRows();
		if (!alive)
			return;
		Q_EMIT countsChanged();
		if (alive)
			Q_EMIT changed();
		return;
	}
	// Errors first, then warnings, each in the order they came.
	const int at = level == Severity::Error ? errorCount() : count();
	beginInsertRows({}, at, at);
	if (!alive)
		return;
	problems_.insert(problems_.begin() + at,
	                 Problem{key, source, scope, text, items, level, QDateTime::currentDateTime(), {}, {}, false, 0});
	endInsertRows();
	if (!alive)
		return;
	// Record the new fact before notifying its count: a direct receiver may
	// resolve it at once, whose Log line must follow the original one. One
	// line, its list held in it.
	if (told && log_) {
		const auto line = log_->record({{QStringLiteral("severity"), level},
		                                {QStringLiteral("source"), source},
		                                {QStringLiteral("text"), text},
		                                {QStringLiteral("items"), items}});
		if (!alive)
			return;
		if (const int row = rowOf(key); row >= 0 && problems_[static_cast<std::size_t>(row)].line == 0)
			problems_[static_cast<std::size_t>(row)].line = line;
	}
	Q_EMIT countsChanged();
	if (alive)
		Q_EMIT changed();
}

bool ProblemsModel::remove(int row, bool told, const QString& words, int severity, const QStringList& items)
{
	const QPointer<ProblemsModel> alive(this);
	const auto problem = problems_[static_cast<std::size_t>(row)];
	beginRemoveRows({}, row, row);
	if (!alive)
		return false;
	problems_.erase(problems_.begin() + row);
	endRemoveRows();
	if (!alive)
		return false;
	if (told && log_) {
		// What changed, when the raiser says it; else the summary alone,
		// never the list nor a line of it read as if it still held.
		if (!words.isEmpty())
			log_->record({{QStringLiteral("severity"), clampedSeverity(severity)},
			              {QStringLiteral("source"), problem.source},
			              {QStringLiteral("text"), words},
			              {QStringLiteral("items"), items}});
		else
			log_->append(Severity::Info, problem.source, tr("Resolved: %1").arg(firstLine(problem.text)));
	}
	return !alive.isNull();
}

void ProblemsModel::resolve(const QString& key)
{
	if (const int row = rowOf(key); row >= 0) {
		const QPointer<ProblemsModel> alive(this);
		if (remove(row, true))
			Q_EMIT countsChanged();
		if (alive)
			Q_EMIT changed();
	}
}

void ProblemsModel::withdraw(const QString& key)
{
	if (const int row = rowOf(key); row >= 0) {
		const QPointer<ProblemsModel> alive(this);
		if (remove(row, false))
			Q_EMIT countsChanged();
		if (alive)
			Q_EMIT changed();
	}
}

void ProblemsModel::resolveWith(const QString& key, const QString& words, int severity, const QStringList& items)
{
	if (const int row = rowOf(key); row >= 0) {
		const QPointer<ProblemsModel> alive(this);
		if (remove(row, true, words, severity, items))
			Q_EMIT countsChanged();
		if (alive)
			Q_EMIT changed();
	}
}

void ProblemsModel::resolveScope(const QString& scope)
{
	// The keys first: each removal is announced and logged, and a listener may
	// resolve another problem meanwhile, so rows are found again one by one.
	QStringList keys;
	for (const auto& problem : problems_)
		if (problem.scope == scope)
			keys << problem.key;
	bool any = false;
	for (const auto& key : std::as_const(keys)) {
		const int row = rowOf(key);
		// Gone, or raised again meanwhile in another scope: not this one's.
		if (row < 0 || problems_[static_cast<std::size_t>(row)].scope != scope)
			continue;
		if (!remove(row, true))
			return;
		any = true;
	}
	const QPointer<ProblemsModel> alive(this);
	if (any)
		Q_EMIT countsChanged();
	if (any && alive)
		Q_EMIT changed();
}

int ProblemsModel::rowCount(const QModelIndex& parent) const
{
	return parent.isValid() ? 0 : count();
}

QVariant ProblemsModel::data(const QModelIndex& index, int role) const
{
	if (!index.isValid() || index.row() >= count())
		return {};
	const auto& problem = problems_[static_cast<std::size_t>(index.row())];
	switch (role) {
		case Qt::DisplayRole:
		case TextRole:
			return problem.text;
		case KeyRole:
			return problem.key;
		case SeverityRole:
			return problem.severity;
		case SourceRole:
			return problem.source;
		case ScopeRole:
			return problem.scope;
		case SinceRole:
			return problem.since;
		case SinceTextRole:
			return timeText(problem.since);
		case DetailRole:
			return LogModel::detailText(problem.items);
		case FixRole:
			return problem.fix;
		case AlsoRole:
			return problem.also;
		case PlaceRole:
			return problem.place;
		default:
			return {};
	}
}

QHash<int, QByteArray> ProblemsModel::roleNames() const
{
	return {{KeyRole, "key"},   {SeverityRole, "severity"}, {SourceRole, "source"},       {ScopeRole, "scope"},
	        {TextRole, "text"}, {SinceRole, "since"},       {SinceTextRole, "sinceText"}, {DetailRole, "detail"},
	        {FixRole, "fix"},   {PlaceRole, "place"}, {AlsoRole, "also"}};
}

} // namespace telemetry::ux

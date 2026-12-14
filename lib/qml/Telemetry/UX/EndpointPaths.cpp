// Finding a device's endpoints by a typed name or path (BA-1). MIT.
#include "EndpointPaths.hpp"
#include <Telemetry/UX/PathGrammar.hpp>

#include <QtCore/QCoreApplication>
#include <QtCore/QRegularExpression>
#include <QtCore/QSet>

namespace telemetry::ux::endpoint_paths {
namespace {
QString tr(const char* text)
{
	return QCoreApplication::translate("EndpointPaths", text);
}

// A typed line names a path, not a name: it has a separator of the grammar.
bool pathLike(const QString& text)
{
	return text.contains(QLatin1Char('.')) || text.contains(QLatin1Char('[')) || text.contains(QLatin1Char('/'));
}

bool isWordStart(QChar previous, QChar at)
{
	return (previous.isLower() && at.isUpper()) || (previous.isLetter() && at.isDigit()) ||
	       (previous.isDigit() && at.isLetter());
}
} // namespace

QStringList words(const QString& path)
{
	QStringList out;
	QString word;
	const auto flush = [&] {
		if (!word.isEmpty())
			out.append(word.toCaseFolded());
		word.clear();
	};
	QChar previous;
	for (const QChar at : path) {
		if (at == QLatin1Char('.') || at == QLatin1Char('[') || at == QLatin1Char(']') || at == QLatin1Char('/') ||
		    at == QLatin1Char('\\') || at == QLatin1Char('_') || at.isSpace()) {
			flush();
			previous = QChar{};
			continue;
		}
		if (!word.isEmpty() && isWordStart(previous, at))
			flush();
		word.append(at);
		previous = at;
	}
	flush();
	return out;
}

int nameRank(const QString& path, const QStringList& terms)
{
	static const QRegularExpression separators(QStringLiteral("[./]"));
	const auto segments = path.split(separators, Qt::SkipEmptyParts);
	if (segments.isEmpty() || terms.isEmpty())
		return -1;
	const auto last = segments.last().toCaseFolded();
	if (terms.size() == 1 && last == terms.first().toCaseFolded())
		return 0;
	QStringList starts;
	for (const auto& segment : segments)
		starts.append(segment.toCaseFolded());
	starts += words(path);
	for (const auto& term : terms) {
		const auto folded = term.toCaseFolded();
		bool found = false;
		for (const auto& start : std::as_const(starts))
			if (start.startsWith(folded)) {
				found = true;
				break;
			}
		if (!found)
			return -1;
	}
	return last.startsWith(terms.last().toCaseFolded()) ? 1 : 2;
}

int kindCategory(const QString& word)
{
	const auto folded = word.toCaseFolded();
	if (folded == QLatin1String("read") || folded == QLatin1String("field") || folded == QLatin1String("fields"))
		return 1;
	if (folded == QLatin1String("command") || folded == QLatin1String("commands"))
		return 2;
	if (folded == QLatin1String("service") || folded == QLatin1String("services"))
		return 3;
	return 0;
}

QString kindWord(int category)
{
	switch (category) {
		case 1: return tr("Field");
		case 2: return tr("Command");
		case 3: return tr("Service");
	}
	return {};
}

Pick resolve(const QString& line, const QVector<EndpointEntry>& list)
{
	Pick pick;
	auto text = line.trimmed();
	if (text.isEmpty()) {
		pick.status = QStringLiteral("empty");
		return pick;
	}
	// A leading kind word chooses among endpoints that share a path.
	int category = 0;
	const auto space = text.indexOf(QLatin1Char(' '));
	if (space > 0) {
		category = kindCategory(text.left(space));
		if (category)
			text = text.mid(space + 1).trimmed();
	}
	// "path = value": a write of a Field, or of a value inside one (WL-10b).
	static const QRegularExpression blank(QStringLiteral("\\s"));
	if (const auto equals = text.indexOf(QLatin1Char('=')); equals > 0) {
		const auto before = text.left(equals).trimmed();
		if (!before.isEmpty() && !before.contains(blank)) {
			pick.value = text.mid(equals + 1).trimmed();
			pick.hasValue = true;
			text = before;
		}
	}
	// Words after a Command's or a Service's path or name: the first word
	// names it when it names a Command or a Service and nothing else; the
	// rest are its values in the item's own form, "value=2 factor=3"
	// (WL-10b). After a Field's path, "name=value" words write its members.
	if (const auto gap = text.indexOf(blank); gap > 0 && !pick.hasValue) {
		const auto target = text.left(gap);
		bool callable = false, other = false;
		const bool targetIsPath = pathLike(target);
		for (const auto& entry : list) {
			if (category != 0 && entry.category != category)
				continue;
			const bool named = targetIsPath ? entry.path.compare(target, Qt::CaseInsensitive) == 0
			                                : entry.name.compare(target, Qt::CaseInsensitive) == 0;
			if (named)
				(entry.category == 1 ? other : callable) = true;
		}
		if ((callable && !other) ||
		    (other && !callable && targetIsPath && text.mid(gap + 1).contains(QLatin1Char('=')))) {
			pick.tail = text.mid(gap + 1).trimmed();
			pick.hasTail = true;
			text = target;
		}
	}
	pick.path = text;
	if (text.contains(QLatin1Char('='))) {
		pick.status = QStringLiteral("error");
		pick.message = tr("Write it as path = value: %1").arg(line.trimmed());
		return pick;
	}
	const auto wanted = [category](const EndpointEntry& entry) {
		return category == 0 || entry.category == category;
	};
	const bool isPath = pathLike(text);
	if (isPath) {
		for (const auto& entry : list)
			if (wanted(entry) && entry.path == text)
				pick.matches.push_back(entry);
		if (pick.matches.isEmpty())
			for (const auto& entry : list)
				if (wanted(entry) && entry.path.compare(text, Qt::CaseInsensitive) == 0)
					pick.matches.push_back(entry);
		if (pick.matches.isEmpty()) {
			// A value inside a Field: the Batch reads the whole Field.
			const EndpointEntry* field = nullptr;
			for (const auto& entry : list)
				if (entry.category == 1 && (category == 0 || category == 1) &&
				    (text.startsWith(entry.path + QLatin1Char('.')) || text.startsWith(entry.path + QLatin1Char('['))) &&
				    (!field || entry.path.size() > field->path.size()))
					field = &entry;
			if (field) {
				pick.matches.push_back(*field);
				pick.member = true;
			}
		}
	} else {
		for (const auto& entry : list)
			if (wanted(entry) && entry.name.compare(text, Qt::CaseInsensitive) == 0)
				pick.matches.push_back(entry);
	}
	if (pick.matches.isEmpty()) {
		pick.status = QStringLiteral("missing");
		pick.message = isPath ? tr("%1 is not on this device.").arg(text)
		                      : tr("Nothing on this device is named %1.").arg(text);
		return pick;
	}
	if (pick.matches.size() > 1) {
		pick.status = QStringLiteral("choose");
		pick.message = tr("%L1 endpoints are named %2. Down to choose.").arg(pick.matches.size()).arg(text);
		return pick;
	}
	const auto& entry = pick.matches.first();
	if (entry.category != 1 && entry.requestBytes == 0 && pick.hasTail && !pick.tail.isEmpty()) {
		pick.status = QStringLiteral("error");
		pick.message = tr("%1 takes no input; remove \"%2\".").arg(entry.path, pick.tail);
		return pick;
	}
	if (entry.category != 1 && pick.hasValue) {
		pick.status = QStringLiteral("error");
		pick.message = tr("%1 is a %2: give its values after it, as name=value.").arg(entry.path, kindWord(entry.category));
		return pick;
	}
	pick.status = QStringLiteral("adds");
	return pick;
}

} // namespace telemetry::ux::endpoint_paths

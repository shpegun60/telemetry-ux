// A program over one of the devices, with a folder of its own for the copies, and what it was told. MIT.
#ifndef TELEMETRY_TESTS_FILES_PROGRAM_HPP
#define TELEMETRY_TESTS_FILES_PROGRAM_HPP
#pragma once
#include "Checks.hpp"
#include <Telemetry/UX/DeviceBytes.hpp>
#include <Telemetry/UX/EventLog.hpp>
#include <QtCore/QDir>
#include <QtCore/QDirIterator>
#include <QtCore/QFileInfo>
#include <QtCore/QTemporaryDir>
#include <QtTest/QTest>

namespace files {
using Files = telemetry::ux::TelemetryFiles;
using Transfers = telemetry::ux::DeviceFileTransfers;

inline QString native(const QString& path)
{
	return QDir::toNativeSeparators(path);
}

// Every line of a log, the newest first: "Files  readme.txt was not opened: ...".
inline QStringList lines(telemetry::ux::TelemetryLog* log)
{
	QStringList out;
	for (int row = 0; row < log->lines()->count(); ++row) {
		const auto at = log->lines()->index(row);
		out << at.data(telemetry::ux::LogModel::SourceRole).toString() + QStringLiteral("  ") + at.data(telemetry::ux::LogModel::LineRole).toString();
	}
	return out;
}

inline bool says(telemetry::ux::TelemetryLog* log, const QString& line)
{
	const bool there = await([&] { return lines(log).contains(line); }, 2000);
	if (!there)
		std::printf("  not said: %s\n  but: %s\n", qPrintable(line), qPrintable(lines(log).join(QStringLiteral("\n       "))));
	return there;
}

// A program over a pump, with a folder of its own, and what it was told.
struct Program {
	explicit Program(Who who = Who::Pump, bool asks = false) : address(who)
	{
		session.setPort(address.port());
		files.setFolder(dir.filePath(QStringLiteral("devices")));
		if (asks)
			ask();
		QObject::connect(&files, &Files::finished, &files, [this](const QString& path, const QString& problem) { ended << path + QStringLiteral(": ") + problem; });
		QObject::connect(&files, &Files::opening, &files, [this](const QString& path, const QString& file, const QString& view, bool beside) {
			opened << path + QLatin1Char(' ') + QDir(dir.path()).relativeFilePath(file) + QLatin1Char(' ') + view + (beside ? QStringLiteral(" beside") : QString());
		});
	}
	void ask()
	{
		QObject::connect(&files, &Files::asked, &files, [this](const QVariantMap& question) { asked << question; });
	}
	bool connects() { return files::connects(session); }
	bool closes()
	{
		session.close();
		return await([this] { return !session.connected(); });
	}
	bool idle() { return files::idle(files); }
	QString copyOf(const QString& path) const { return dir.filePath(QStringLiteral("devices/") + files::folderOf(Who::Pump) + path); }
	QString latestOf(const QString& path) const { return copyOf(QStringLiteral("/device versions/latest") + path); }
	// So many questions have come; each comes in a turn of its own.
	bool asks(qsizetype count) { return await([&] { return asked.size() >= count; }) && asked.size() == count; }
	QString bench(const QString& path) const { return dir.filePath(QStringLiteral("bench") + path); }
	bool answer(Files::Answer how) { return files.answer(files.question().value(QStringLiteral("number")).toInt(), how); }
	// Read, and changed by another program.
	QByteArray change(const QString& path, char to = '9')
	{
		CHECK(files.open(path) && idle());
		auto bytes = files::read(copyOf(path));
		CHECK(bytes == files::bytesOf(Who::Pump, path));
		bytes[5] = to;
		CHECK(files::write(copyOf(path), bytes));
		return bytes;
	}

	QTemporaryDir dir;
	Address address;
	telemetry::ux::TelemetrySession session;
	Files& files = *session.files();
	QStringList ended, opened;
	QList<QVariantMap> asked;
};

// The plan of a store is as long.
constexpr auto everything = 5000;

// Over a store, whose files can be written.
struct Writer : Program {
	explicit Writer(Who who = Who::Store, bool asks = true) : Program(who, asks), whom(who) { session.setAllowChanges(true); }

	Who whom;
	// What went there by an order, as this program counts it.
	qint64 ordered = 0;

	QString copy(const QString& path) const { return files.folder() + QLatin1Char('/') + folder() + path; }
	QString folder() const
	{
		const auto named = files::folderOf(whom);
		if (named.isEmpty())
			return QStringLiteral("127.0.0.1_%1").arg(address.port());
		// Whatever it was called when it was made.
		const auto there = QDir(files.folder()).entryList({QStringLiteral("*") + named.mid(named.indexOf(QLatin1Char(' '))).replace(QLatin1Char('['), QStringLiteral("[[]"))}, QDir::Dirs);
		return there.isEmpty() ? named : there[0];
	}
	bool joins()
	{
		const bool there = connects() && await([&] { return files.list()->fileCount() > 0 && !files.list()->loading(); });
		if (!there)
			std::printf("  not there: connected %d, connecting %d, identity %d, list %d of %d, loading %d; %s; %s\n", session.connected(), session.connecting(), int(session.connection()->identityState()), files.list()->fileCount(),
			            int(session.connection()->discoveredPaths().size()), files.list()->loading(), qPrintable(session.connection()->lastError()), qPrintable(lines(session.log()).value(0)));
		return there;
	}
	bool turns(Who who)
	{
		whom = who;
		address.turn(who);
		return closes() && joins();
	}
	// Read, and one byte in the middle of it another one, by another program.
	QByteArray edits(const QString& path, char to)
	{
		CHECK(files.open(path) && idle());
		auto bytes = files::read(copy(path));
		bytes[bytes.size() / 2] = to;
		CHECK(files::write(copy(path), bytes));
		telemetry::ux::DeviceBytes::changed();
		return bytes;
	}
	QVariant fact(const char* name) const { return files.question().value(QLatin1String(name)); }
	bool asksToWrite(const char* after = nullptr)
	{
		return await([&] { return fact("what") == QStringLiteral("write") && !asked.isEmpty() && asked.last().value(QStringLiteral("number")) == fact("number"); }) &&
		       fact("after").toString() == QLatin1String(after ? after : "");
	}
	QStringList kept() const
	{
		QStringList out;
		for (QDirIterator each(files.folder() + QLatin1Char('/') + folder() + QStringLiteral("/device versions"), QDir::Files, QDirIterator::Subdirectories); each.hasNext();)
			out << each.next();
		out.sort();
		return out;
	}
	telemetry::ux::ProblemsModel* problems() { return session.log()->problems(); }
	QStringList troubles()
	{
		QStringList out;
		for (const auto& key : keys())
			out << problems()->index(rowOf(key), 0).data(telemetry::ux::ProblemsModel::TextRole).toString();
		return out;
	}
	// Of the files: a line that is cut is a problem of the connection as well.
	QStringList keys()
	{
		QStringList out;
		for (int row = 0; row < problems()->rowCount(); ++row)
			if (problems()->index(row, 0).data(telemetry::ux::ProblemsModel::SourceRole).toString() == QStringLiteral("Files"))
				out << problems()->index(row, 0).data(telemetry::ux::ProblemsModel::KeyRole).toString();
		return out;
	}
	int rowOf(const QString& key)
	{
		int row = 0;
		while (row < problems()->rowCount() && problems()->index(row, 0).data(telemetry::ux::ProblemsModel::KeyRole).toString() != key)
			++row;
		return row;
	}
	// The link of the one, as a press on it.
	void presses() { problems()->fix(keys().value(0)); }
	// For as long as something could still come of it.
	bool quiet(int milliseconds = 150)
	{
		const auto now = address.written();
		QTest::qWait(milliseconds);
		return address.written() == now;
	}
};
} // namespace files
#endif

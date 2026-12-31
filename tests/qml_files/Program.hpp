// A program over one of the devices, with a folder of its own for the copies, and what it was told. MIT.
#ifndef TELEMETRY_TESTS_FILES_PROGRAM_HPP
#define TELEMETRY_TESTS_FILES_PROGRAM_HPP
#pragma once
#include "Checks.hpp"
#include <Telemetry/UX/EventLog.hpp>
#include <QtCore/QDir>
#include <QtCore/QFileInfo>
#include <QtCore/QTemporaryDir>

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
} // namespace files
#endif

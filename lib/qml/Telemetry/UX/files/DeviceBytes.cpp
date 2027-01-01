/*
 * @file DeviceBytes.cpp
 * @brief The device's bytes as read, kept in the device's folder and found again.
 * @author Ruslan Kovtun (shpegun60)
 * SPDX-License-Identifier: MIT
 */
#include "DeviceBytes.hpp"
#include <Telemetry/UX/DiskWork.hpp>
#include <QtCore/QCoreApplication>
#include <QtCore/QCryptographicHash>
#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include <QtCore/QHash>
#include <QtCore/QLocale>
#include <QtCore/QMutex>
#include <QtCore/QRegularExpression>
#include <QtCore/QSaveFile>
#include <algorithm>
#include <atomic>

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace telemetry::ux {
namespace {

// The records' folder kept out of the way of the user's files.
void hide(const QString& folder)
{
#ifdef Q_OS_WIN
	const auto native = QDir::toNativeSeparators(folder);
	const auto* path = reinterpret_cast<const wchar_t*>(native.utf16());
	const auto attributes = GetFileAttributesW(path);
	if (attributes != INVALID_FILE_ATTRIBUTES && !(attributes & FILE_ATTRIBUTE_HIDDEN))
		SetFileAttributesW(path, attributes | FILE_ATTRIBUTE_HIDDEN);
#else
	Q_UNUSED(folder);
#endif
}

QString tr(const char* text)
{
	return QCoreApplication::translate("DeviceBytes", text);
}

QString absolute(const QString& path)
{
	return QDir::cleanPath(QFileInfo(path).absoluteFilePath());
}

// Folders above a copy that are searched for its record.
constexpr int maxLevels = 16;

// Moves on whenever a record is kept or removed here: every comparison
// made before it is looked at again. The records are written only by this
// class, in this process.
std::atomic<quint64> recordsChanged{1};

// What is on its way to the disk, or was refused by it, by its place: it is what is known meanwhile.
struct Waiting {
	struct Kept {
		DeviceBytes::Record record;
		QByteArray bytes;
		quint64 number = 0;
		// It is on its way off the disk.
		bool gone = false;
	};
	QMutex lock;
	QHash<QString, Kept> kept;
	quint64 last = 0;
};
Waiting& waiting()
{
	static auto* const all = new Waiting;
	return *all;
}
std::optional<Waiting::Kept> waitingAt(const QString& bytesFile)
{
	const QMutexLocker lock(&waiting().lock);
	const auto at = waiting().kept.constFind(bytesFile);
	return at == waiting().kept.cend() ? std::nullopt : std::optional(*at);
}
quint64 waits(const QString& bytesFile, const DeviceBytes::Record& record, const QByteArray& bytes, bool gone)
{
	const QMutexLocker lock(&waiting().lock);
	const auto number = ++waiting().last;
	waiting().kept.insert(bytesFile, {record, bytes, number, gone});
	return number;
}
// That one is on the disk, or off it, and nothing else has come after it.
void arrived(const QString& bytesFile, quint64 number)
{
	const QMutexLocker lock(&waiting().lock);
	if (const auto at = waiting().kept.constFind(bytesFile); at != waiting().kept.cend() && at->number == number)
		waiting().kept.erase(at);
}
void takeOff(const QString& bytesFile)
{
	QFile::remove(bytesFile + QStringLiteral(".json"));
	QFile::remove(bytesFile);
}
// Before the disk is written here and now: whatever goes to the same place is there first, and is past.
void settle(const QString& bytesFile)
{
	if (!waitingAt(bytesFile))
		return;
	disk::finish();
	const QMutexLocker lock(&waiting().lock);
	waiting().kept.remove(bytesFile);
}

// Where localFile's record goes inside deviceFolder, as bytesFile; otherwise
// why it cannot go there.
QString placeOf(const QString& deviceFolder, const QString& localFile, QString& bytesFile)
{
	if (deviceFolder.isEmpty() || localFile.isEmpty())
		return tr("No device folder to keep the device's bytes in.");
	const QDir device(absolute(deviceFolder));
	const auto relative = device.relativeFilePath(absolute(localFile));
	// "..foo" is a name; only ".." itself, or a path through it, leaves the folder.
	if (relative.isEmpty() || relative == QStringLiteral("..") || relative.startsWith(QStringLiteral("../")) ||
	    QDir::isAbsolutePath(relative))
		return tr("The copy is not inside the device's folder.");
	bytesFile = device.filePath(DeviceBytes::folderName() + QLatin1Char('/') + relative);
	return {};
}

DeviceBytes::Record recordFor(const QString& bytesFile, const QString& devicePath, const QByteArray& bytes, const QDateTime& readAt, bool written)
{
	return {bytesFile, devicePath, bytes.size(), readAt, QCryptographicHash::hash(bytes, QCryptographicHash::Sha256), written};
}

// What its second file says.
QByteArray wordsOf(const DeviceBytes::Record& it)
{
	return QJsonDocument(QJsonObject{
	    {QStringLiteral("devicePath"), it.devicePath},
	    {QStringLiteral("size"), it.size},
	    {QStringLiteral("readAt"), it.readAt.toString(Qt::ISODateWithMs)},
	    {QStringLiteral("written"), it.written},
	    {QStringLiteral("sha256"), QString::fromLatin1(it.sha256.toHex())},
	}).toJson();
}

// Both files of a record, the one with the bytes first: with one of them alone there is none.
QString put(const QString& deviceFolder, const DeviceBytes::Record& it, const QByteArray& words, const QByteArray& bytes)
{
	if (!QDir().mkpath(QFileInfo(it.bytesFile).absolutePath()))
		return tr("Could not make the folder for %1.").arg(QDir::toNativeSeparators(it.bytesFile));
	hide(QDir(absolute(deviceFolder)).filePath(DeviceBytes::folderName()));
	QSaveFile data(it.bytesFile);
	if (!data.open(QIODevice::WriteOnly) || data.write(bytes) != bytes.size() || !data.commit())
		return data.errorString();
	QSaveFile meta(it.bytesFile + QStringLiteral(".json"));
	++recordsChanged;
	if (!meta.open(QIODevice::WriteOnly) || meta.write(words) != words.size() || !meta.commit())
		return meta.errorString();
	return {};
}

} // namespace

QString DeviceBytes::folderName()
{
	return QStringLiteral(".device-bytes");
}

QString DeviceBytes::keep(const QString& deviceFolder, const QString& localFile, const QString& devicePath,
                          const QDateTime& readAt)
{
	// Where it would go is checked before the copy is read.
	QString bytesFile;
	if (const auto refused = placeOf(deviceFolder, localFile, bytesFile); !refused.isEmpty())
		return refused;
	QFile source(localFile);
	if (!source.open(QIODevice::ReadOnly))
		return source.errorString();
	return keepBytes(deviceFolder, localFile, devicePath, source.readAll(), readAt);
}

bool DeviceBytes::matches(const QString& localFile, const QString& devicePath, const QByteArray& bytes)
{
	const auto record = find(localFile);
	return record && record->devicePath == devicePath && record->size == bytes.size() &&
	       record->sha256 == QCryptographicHash::hash(bytes, QCryptographicHash::Sha256);
}

bool DeviceBytes::inside(const QString& deviceFolder, const QString& localFile)
{
	QString bytesFile;
	return placeOf(deviceFolder, localFile, bytesFile).isEmpty();
}

QString DeviceBytes::keepBytes(const QString& deviceFolder, const QString& localFile, const QString& devicePath,
                               const QByteArray& bytes, const QDateTime& readAt, bool written)
{
	QString bytesFile;
	if (const auto refused = placeOf(deviceFolder, localFile, bytesFile); !refused.isEmpty())
		return refused;
	settle(bytesFile);
	const auto record = recordFor(bytesFile, devicePath, bytes, readAt, written);
	return put(deviceFolder, record, wordsOf(record), bytes);
}

QString DeviceBytes::keepLater(const QString& deviceFolder, const QString& localFile, const QString& devicePath, const QByteArray& bytes, const QDateTime& readAt, bool written, QObject* to,
                               std::function<void(const QString&)> refused)
{
	QString bytesFile;
	if (const auto why = placeOf(deviceFolder, localFile, bytesFile); !why.isEmpty())
		return why;
	const auto record = recordFor(bytesFile, devicePath, bytes, readAt, written);
	const auto number = waits(bytesFile, record, bytes, false);
	++recordsChanged;
	disk::later([deviceFolder, record, words = wordsOf(record), bytes, number] {
		// The device's folder may have another name by now, or be gone: it is not made anew for that.
		const auto why = QFileInfo(deviceFolder).isDir() ? put(deviceFolder, record, words, bytes) : tr("the folder %1 is not there any more").arg(QDir::toNativeSeparators(deviceFolder));
		if (why.isEmpty())
			arrived(record.bytesFile, number);
		else
			takeOff(record.bytesFile);
		return why;
	}, to, [refused = std::move(refused)](const QString& why) {
		if (!why.isEmpty() && refused)
			refused(why);
	});
	return {};
}

void DeviceBytes::finish()
{
	disk::finish();
}

namespace {

// Where localFile's record is: the nearest `.device-bytes` above it holding
// one, as its bytes file; empty when there is none.
QString recordOf(const QString& localFile)
{
	if (localFile.isEmpty())
		return {};
	const auto file = absolute(localFile);
	// A record's own bytes are never copies with records of their own.
	if (file.contains(QLatin1Char('/') + DeviceBytes::folderName() + QLatin1Char('/')))
		return {};
	QDir folder = QFileInfo(file).absoluteDir();
	for (int level = 0; level < maxLevels; ++level) {
		const auto bytesFile =
		    folder.filePath(DeviceBytes::folderName() + QLatin1Char('/') + folder.relativeFilePath(file));
		if (const auto at = waitingAt(bytesFile); at ? !at->gone : QFileInfo::exists(bytesFile + QStringLiteral(".json")))
			return bytesFile;
		if (!folder.cdUp())
			break;
	}
	return {};
}

} // namespace

void DeviceBytes::forget(const QString& localFile)
{
	const auto bytesFile = recordOf(localFile);
	if (bytesFile.isEmpty())
		return;
	++recordsChanged;
	if (!waitingAt(bytesFile))
		return takeOff(bytesFile);
	disk::later([bytesFile, number = waits(bytesFile, {}, {}, true)] {
		takeOff(bytesFile);
		arrived(bytesFile, number);
		return QString{};
	});
}

QString DeviceBytes::devicePathOf(const QString& localFile)
{
	const auto record = find(localFile);
	return record ? record->devicePath : QString{};
}

namespace {
// What compare() found for a copy, with what it was found from.
struct Compared {
	DeviceBytes::Comparison result;
	QString devicePath;
	qint64 copySize = -1;
	QDateTime copyTime;
	quint64 records = 0;
};
struct ComparedRows {
	QMutex lock;
	QHash<QString, Compared> rows;
};
ComparedRows& comparedRows()
{
	static ComparedRows kept;
	return kept;
}
// A tree's rows; more are forgotten at once and made again as asked.
constexpr qsizetype maxCompared = 8192;
} // namespace

void DeviceBytes::changed()
{
	++recordsChanged;
}

DeviceBytes::Comparison DeviceBytes::compare(const QString& localFile, const QString& devicePath)
{
	const QFileInfo info(localFile);
	Comparison result;
	if (localFile.isEmpty() || !info.isFile())
		return result;
	const auto key = absolute(localFile);
	const auto size = info.size();
	const auto time = info.lastModified();
	const auto records = recordsChanged.load();
	{
		auto& compared = comparedRows();
		const QMutexLocker lock(&compared.lock);
		const auto known = compared.rows.constFind(key);
		if (known != compared.rows.constEnd() && known->copySize == size && known->copyTime == time &&
		    known->records == records && known->devicePath == devicePath)
			return known->result;
	}
	result.exists = true;
	result.savedAt = time;
	// The record's bytes, checked against their hash; none of another path.
	if (const auto device = reference(localFile, devicePath); device && size <= FileContent::maxBytes) {
		QFile file(localFile);
		if (file.open(QIODevice::ReadOnly)) {
			const auto copy = file.readAll();
			const auto& bytes = device->bytes;
			const auto common = std::min(copy.size(), bytes.size());
			qint64 differs = std::max(copy.size(), bytes.size()) - common;
			for (qsizetype i = 0; i < common; ++i)
				differs += copy[i] != bytes[i] ? 1 : 0;
			result.known = true;
			result.differs = differs;
			result.written = device->written;
			result.readAt = device->at;
		}
	}
	auto& compared = comparedRows();
	const QMutexLocker lock(&compared.lock);
	if (compared.rows.size() >= maxCompared)
		compared.rows.clear();
	compared.rows.insert(key, {result, devicePath, size, time, records});
	return result;
}

std::optional<DeviceBytes::Record> DeviceBytes::find(const QString& localFile)
{
	const auto bytesFile = recordOf(localFile);
	if (const auto at = waitingAt(bytesFile); at && !at->gone)
		return at->record;
	{
		QFile meta(bytesFile + QStringLiteral(".json"));
		if (!bytesFile.isEmpty() && meta.open(QIODevice::ReadOnly)) {
			const auto object = QJsonDocument::fromJson(meta.readAll()).object();
			Record record;
			record.bytesFile = bytesFile;
			record.devicePath = object.value(QStringLiteral("devicePath")).toString();
			record.size = object.value(QStringLiteral("size")).toInteger(-1);
			record.readAt = QDateTime::fromString(object.value(QStringLiteral("readAt")).toString(), Qt::ISODateWithMs);
			record.sha256 = QByteArray::fromHex(object.value(QStringLiteral("sha256")).toString().toLatin1());
			record.written = object.value(QStringLiteral("written")).toBool();
			// Bytes gone or cut, or a record that does not read: none.
			if (record.size < 0 || record.sha256.size() != 32 || QFileInfo(bytesFile).size() != record.size)
				return std::nullopt;
			return record;
		}
	}
	return std::nullopt;
}

std::optional<FileContent::Reference> DeviceBytes::reference(const QString& localFile, const QString& devicePath)
{
	const auto record = find(localFile);
	if (!record || (!devicePath.isEmpty() && record->devicePath != devicePath))
		return std::nullopt;
	const auto at = waitingAt(record->bytesFile);
	QFile data(record->bytesFile);
	if (!at && !data.open(QIODevice::ReadOnly))
		return std::nullopt;
	auto bytes = at ? at->bytes : data.readAll();
	if (QCryptographicHash::hash(bytes, QCryptographicHash::Sha256) != record->sha256)
		return std::nullopt;
	FileContent::Reference reference;
	reference.bytes = std::move(bytes);
	reference.written = record->written;
	reference.at = record->readAt;
	const QLocale locale;
	const auto time = locale.toString(record->readAt.time(), QLocale::ShortFormat);
	const bool today = record->readAt.date() == QDate::currentDate();
	const auto date = locale.toString(record->readAt.date(), QLocale::ShortFormat);
	// Whole phrases, so a translator can reorder each.
	auto when = record->written ? (today ? tr("the device's bytes as written today at %1").arg(time)
	                                     : tr("the device's bytes as written on %1 at %2").arg(date, time))
	                            : (today ? tr("the device's bytes as read today at %1").arg(time)
	                                     : tr("the device's bytes as read on %1 at %2").arg(date, time));
	// The date and time stay on one line wherever the sentence wraps.
	static const QRegularExpression digit(QStringLiteral("\\d"));
	const auto from = when.indexOf(digit);
	if (from >= 0) {
		auto tail = when.mid(from);
		tail.replace(QLatin1Char(' '), QChar(0x00a0));
		tail.replace(QLatin1Char('-'), QChar(0x2011));
		when = when.left(from) + tail;
	}
	reference.label = when;
	return reference;
}

FileContent::ReferenceLookup DeviceBytes::lookup()
{
	return [](const QString& localFile, const QString& devicePath) { return reference(localFile, devicePath); };
}

} // namespace telemetry::ux

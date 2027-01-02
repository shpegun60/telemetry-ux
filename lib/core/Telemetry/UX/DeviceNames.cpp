// MIT.
#include "DeviceNames.hpp"
#include "SameDevice.hpp"
#include <QtCore/QDeadlineTimer>
#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include <QtCore/QLockFile>
#include <QtCore/QSaveFile>
#include <QtCore/QStandardPaths>
#include <QtCore/QThread>
#include <QtCore/QVariantMap>
#include <algorithm>
#include <iterator>
#include <utility>

namespace telemetry::ux {
namespace {
constexpr int thisFormat = 1;
// Another program writes for some milliseconds. The turn of one that was ended in it is over at once, for the system knows
// that it runs no more; of one that was ended as it began, and had not written down who it is, after this time.
constexpr int turnWaitMs = 500, turnOverMs = 10000;
constexpr int mostBytes = 64; // telemetry::protocol::identity::maxText
// On Windows whoever replaces the file holds it for a moment. Nobody waits for that in the window's thread: it is read
// once more after a twentieth of a second, and then less and less often. A file that was there and is not is gone after
// a fifth of one. Only who has pressed Rename waits, and no longer than five tries.
constexpr int readTries = 5, readWaitMs = 10, readFirstMs = 50, readAgainMs = 1000, readAgainMost = 40, goneMs = 200;

QString nameKey() { return QStringLiteral("name"); }
QString namesKey() { return QStringLiteral("names"); }

struct Read {
	QJsonObject all;
	QString problem; // as a clause
	bool passes = false; // it was not there, or not to be read, in this moment
};
Read readOnceNow(const QString& path)
{
	QFile file(path);
	if (path.isEmpty())
		return {};
	if (!file.exists())
		return {{}, {}, true};
	const auto called = QDir::toNativeSeparators(path);
	if (!file.open(QIODevice::ReadOnly))
		return {{}, DeviceNames::tr("%1 cannot be read: %2").arg(called, file.errorString()), true};
	const auto bytes = file.readAll();
	if (file.error() != QFileDevice::NoError || bytes.size() != file.size())
		return {{}, DeviceNames::tr("%1 cannot be read: %2").arg(called, file.errorString()), true};
	const auto document = QJsonDocument::fromJson(bytes);
	const auto all = document.object();
	const auto format = all.value(QStringLiteral("format"));
	if (format.toInt() > thisFormat)
		return {{}, DeviceNames::tr("%1 was written by a newer version of the program").arg(called)};
	if (!document.isObject() || format.toInt() != thisFormat || (all.contains(namesKey()) && !all.value(namesKey()).isObject()))
		return {{}, DeviceNames::tr("%1 is no list of names").arg(called)};
	return {all, {}};
}
// Of a press. known: it has been there.
Read readNow(const QString& path, bool known)
{
	for (int left = readTries;; --left) {
		auto read = readOnceNow(path);
		if (!read.passes || (!known && read.problem.isEmpty()) || left == 1)
			return read;
		QThread::msleep(readWaitMs);
	}
}
// What turns the text after it round, or holds it in a direction until it is closed: a number beside the name, the ID for one,
// would stand the other way about, and the rest of the line with it. A mark that is a letter's own direction (U+200E,
// U+200F, U+061C) turns no more than such a letter does: withSign() has both.
bool isTurning(QChar each)
{
	return (each >= QChar(0x202A) && each <= QChar(0x202E)) || (each >= QChar(0x2066) && each <= QChar(0x2069));
}
// Whether it draws anything: spaces, marks for the layout, and a few letters that are blank, do not.
bool isSeen(char32_t each)
{
	switch (QChar::category(each)) {
		case QChar::Separator_Space:
		case QChar::Separator_Line:
		case QChar::Separator_Paragraph:
		case QChar::Other_Control:
		case QChar::Other_Format:
		case QChar::Other_Surrogate:
			return false;
		default:
			break;
	}
	static constexpr char32_t blank[][2] = {{0x034F, 0x034F}, {0x115F, 0x1160}, {0x17B4, 0x17B5}, {0x180B, 0x180F}, {0x2065, 0x2065}, {0x2800, 0x2800},
	                                        {0x3164, 0x3164}, {0xFE00, 0xFE0F}, {0xFFA0, 0xFFA0}, {0xFFF0, 0xFFF8}, {0xE0000, 0xE0FFF}};
	return std::none_of(std::begin(blank), std::end(blank), [each](const auto& range) { return each >= range[0] && each <= range[1]; });
}
QHash<QString, QString> namesIn(const QJsonObject& all)
{
	QHash<QString, QString> out;
	const auto names = all.value(namesKey()).toObject();
	for (auto at = names.begin(); at != names.end(); ++at)
		if (const auto name = at.value().toObject().value(nameKey()).toString(); DeviceNames::problemOf(name).isEmpty())
			out.insert(at.key(), name);
	return out;
}
QString ownFile()
{
	if (qEnvironmentVariableIsSet("TELEMETRY_DEVICE_NAMES"))
		return qEnvironmentVariable("TELEMETRY_DEVICE_NAMES");
	const auto folder = QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation);
	return folder.isEmpty() ? QString{} : QDir(folder).filePath(QStringLiteral("Telemetry/device-names.json"));
}
} // namespace

DeviceNames::DeviceNames() : file_(ownFile())
{
	again_.setSingleShot(true);
	connect(&again_, &QTimer::timeout, this, [this] { read(); });
}

// Never deleted: whoever asks last is not known.
DeviceNames& DeviceNames::instance()
{
	static auto* const one = new DeviceNames;
	return *one;
}

void DeviceNames::readOnce() const
{
	if (!read_)
		const_cast<DeviceNames*>(this)->reload();
}

QString DeviceNames::name(const QString& id) const
{
	if (id.isEmpty())
		return {};
	readOnce();
	return names_.value(id);
}

QString DeviceNames::problem() const
{
	readOnce();
	return problem_;
}

QString DeviceNames::file() const
{
	return file_;
}

void DeviceNames::setFile(const QString& path)
{
	if (file_ == path)
		return;
	file_ = path;
	there_ = false;
	// Another list: nothing of the one before is known in it.
	misses_ = 0;
	if (!read(false))
		take({});
}

void DeviceNames::reload()
{
	misses_ = 0;
	read();
}

// What cannot be read takes no name away that is known.
bool DeviceNames::read(bool keeps)
{
	read_ = true;
	again_.stop();
	const auto now = readOnceNow(file_);
	// It was there a moment ago.
	const bool missing = now.passes && now.problem.isEmpty() && there_;
	if (missing && !missing_.isValid())
		missing_.start();
	if (now.problem.isEmpty() && (!missing || missing_.elapsed() >= goneMs)) {
		there_ = !now.passes && !file_.isEmpty();
		missing_.invalidate();
		say({});
		take(namesIn(now.all));
		return true;
	}
	if (now.passes && misses_ < readAgainMost)
		again_.start(std::min(readAgainMs, readFirstMs << std::min(misses_++, 5)));
	if (!missing) {
		missing_.invalidate();
		say(now.problem);
	}
	return keeps;
}

void DeviceNames::say(const QString& problem)
{
	if (std::exchange(problem_, problem) != problem)
		Q_EMIT problemChanged();
}

void DeviceNames::take(QHash<QString, QString> names)
{
	const auto before = std::exchange(names_, std::move(names));
	QStringList others;
	for (auto at = before.cbegin(); at != before.cend(); ++at)
		if (names_.value(at.key()) != at.value())
			others << at.key();
	for (auto at = names_.cbegin(); at != names_.cend(); ++at)
		if (!before.contains(at.key()))
			others << at.key();
	for (const auto& id : std::as_const(others))
		Q_EMIT changed(id);
}

QString DeviceNames::setName(const QString& id, const QString& name)
{
	if (id.isEmpty())
		return tr("the device does not say which one it is");
	if (file_.isEmpty())
		return tr("this program keeps no names");
	if (const auto why = name.isEmpty() ? QString{} : problemOf(name); !why.isEmpty())
		return why;
	const auto called = QDir::toNativeSeparators(file_);
	if (const auto folder = QFileInfo(file_).absolutePath(); !QDir().mkpath(folder))
		return tr("%1 cannot be made").arg(QDir::toNativeSeparators(folder));
	QLockFile turn(file_ + QStringLiteral(".turn"));
	turn.setStaleLockTime(turnOverMs);
	if (!turn.tryLock(turnWaitMs))
		return turn.error() == QLockFile::LockFailedError ? tr("another program is writing the names, try again")
		                                                  : tr("%1 cannot be written: its folder takes no file").arg(called);
	auto [all, problem, passes] = readNow(file_, there_);
	if (!problem.isEmpty()) {
		say(problem);
		return problem;
	}
	// What a newer version has added stands as it is.
	auto names = all.value(namesKey()).toObject();
	auto entry = names.value(id).toObject();
	if (name.isEmpty())
		entry.remove(nameKey());
	else
		entry.insert(nameKey(), name);
	if (entry.isEmpty())
		names.remove(id);
	else
		names.insert(id, entry);
	if (names != all.value(namesKey()).toObject()) {
		all.insert(QStringLiteral("format"), thisFormat);
		all.insert(namesKey(), names);
		const auto bytes = QJsonDocument(all).toJson();
		// One that reads it just then holds it on Windows, for a moment.
		for (const QDeadlineTimer until(turnWaitMs);;) {
			QSaveFile file(file_);
			if (file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size() && file.commit())
				break;
			if (until.hasExpired() || (QFileInfo::exists(file_) && !QFileInfo(file_).isWritable()))
				return tr("%1 cannot be written: %2").arg(called, file.errorString());
			QThread::msleep(20);
		}
	}
	read_ = there_ = true;
	missing_.invalidate();
	again_.stop();
	say({});
	take(namesIn(all));
	return {};
}

QString DeviceNames::problemOf(const QString& name)
{
	if (name.trimmed().isEmpty())
		return tr("a name cannot be empty");
	if (name.trimmed() != name)
		return tr("it starts or ends with a space");
	if (const auto bytes = name.toUtf8().size(); bytes > mostBytes)
		return tr("too long: %1 of at most %2 bytes").arg(bytes).arg(mostBytes);
	if (std::any_of(name.cbegin(), name.cend(), [](QChar each) { return each.category() == QChar::Other_Control; }))
		return tr("it holds a tab or other control character");
	const auto letters = name.toUcs4();
	if (std::none_of(letters.cbegin(), letters.cend(), isSeen))
		return tr("nothing of it can be seen");
	if (std::any_of(name.cbegin(), name.cend(), isTurning))
		return tr("it holds a mark that turns the text after it round");
	return {};
}

QString DeviceNames::shortId(const QString& id)
{
	return id.size() <= 16 ? id : id.left(10) + QChar(0x2026) + id.right(4);
}

QString DeviceNames::signOf(const QString& id, const QStringList& others) const
{
	readOnce();
	const auto sign = shortId(id);
	const auto alike = [&](const QString& other) { return other != id && shortId(other) == sign; };
	return std::any_of(others.cbegin(), others.cend(), alike) || std::any_of(names_.keyBegin(), names_.keyEnd(), alike) ? id : sign;
}

QString DeviceNames::withSign(const QString& name, const QString& sign)
{
	if (sign.isEmpty() || name.isEmpty())
		return name + sign;
	const auto letters = name.toUcs4();
	const bool leftwards = std::any_of(letters.cbegin(), letters.cend(), [](uint each) {
		const auto way = QChar::direction(each);
		return way == QChar::DirR || way == QChar::DirAL;
	});
	return name + (leftwards ? QStringLiteral("\u200E ") : QStringLiteral(" ")) + sign;
}

bool DeviceNames::isShared(const QString& id, const QString& name) const
{
	readOnce();
	for (auto at = names_.cbegin(); at != names_.cend(); ++at)
		if (at.key() != id && at.value() == name)
			return true;
	return false;
}

QStringList DeviceNames::calledAll(const QVariantList& devices) const
{
	struct One {
		DeviceSaid said;
		bool known;
	};
	QList<One> all;
	QStringList ids;
	for (const auto& device : devices) {
		const auto it = device.toMap();
		const auto keeps = it.value(QStringLiteral("keeps"));
		all.append({{.id = it.value(QStringLiteral("id")).toString(), .name = it.value(nameKey()).toString(), .keeps = keeps.toBool()}, keeps.isValid()});
		ids.append(all.last().said.id);
	}
	QStringList out;
	for (const auto& [said, known] : std::as_const(all)) {
		const auto name = said.shown();
		const bool twin = !said.id.isEmpty() && !name.isEmpty() &&
		                  (isShared(said.id, name) || std::any_of(all.cbegin(), all.cend(), [&](const One& other) { return !other.said.id.isEmpty() && other.said.id != said.id && other.said.shown() == name; }));
		out << (name.isEmpty() && !said.id.isEmpty()              ? signOf(said.id, ids)
		        : twin || (known && !said.sign().isEmpty()) ? withSign(name, signOf(said.id, ids))
		                                                       : name);
	}
	return out;
}

QString DeviceSaid::shown() const
{
	const auto given = keeps ? QString{} : DeviceNames::instance().name(id);
	if (!given.isEmpty() || std::none_of(name.cbegin(), name.cend(), isTurning))
		return given.isEmpty() ? name : given;
	// Its own may have anything in it; what stands beside it reads the right way all the same.
	auto own = name;
	return own.removeIf(isTurning);
}

QString DeviceSaid::told() const
{
	return DeviceNames::withSign(words(), sign());
}

QString DeviceSaid::sign() const
{
	const auto& names = DeviceNames::instance();
	if (id.isEmpty() || shown().isEmpty() || ((keeps || !names.name(id).isEmpty()) && !names.isShared(id, shown())))
		return {};
	return names.signOf(id);
}
} // namespace telemetry::ux

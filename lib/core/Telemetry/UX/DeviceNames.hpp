/*
 * @file DeviceNames.hpp
 * @brief The names a person gives to devices that keep none themselves.
 * @author Ruslan Kovtun (shpegun60)
 * SPDX-License-Identifier: MIT
 *
 * A name belongs to an ID, never to a port: without an ID there is none, and a name never stands for the
 * device, which its whole ID alone decides (SameDevice.hpp). A device that keeps its name has its own
 * (ConnectionSession::keepsName()), and nothing here is asked about it: another computer would say
 * something else. What a device is called is DeviceSaid::shown() and words(), which ask here.
 *
 * All programs of one person on this computer have one list, so a board named in one has its name in the
 * others: Telemetry/device-names.json where the system keeps settings (QStandardPaths::GenericConfigLocation),
 *
 *   { "format": 1, "names": { "1D003F001251333239353333": { "name": "Pump 3" } } }
 *
 * It is written only by setName(), which a person presses for: a program that is given away makes none. It is
 * not watched: a name that another program has given is read at the next connection, or by reload(). A file that
 * cannot be read takes no name away that is known.
 * TELEMETRY_DEVICE_NAMES in the environment is another file, or empty for none: a check sets it, for the
 * list is its person's own. Of the GUI thread. May still change.
 */
#ifndef TELEMETRY_UX_DEVICE_NAMES_HPP
#define TELEMETRY_UX_DEVICE_NAMES_HPP
#pragma once
#include <QtCore/QElapsedTimer>
#include <QtCore/QHash>
#include <QtCore/QObject>
#include <QtCore/QString>
#include <QtCore/QStringList>
#include <QtCore/QTimer>
#include <QtCore/QVariantList>

namespace telemetry::ux {
class DeviceNames final : public QObject {
	Q_OBJECT
public:
	static DeviceNames& instance();

	// The name given to the device with this ID; "" where there is none.
	QString name(const QString& id) const;
	// Gives it, and with "" takes it away. "" when it is written; otherwise why it is not, as a clause, and
	// the file is as it was. One ID is changed in what the file has by then, in one turn with every other
	// program that writes it: two IDs never touch each other, and of one the last press stands. Nothing is
	// written over a file that is no list of names, or that a newer version wrote.
	QString setName(const QString& id, const QString& name);
	// The file once more: another program may have given a name since. At each connection of a device that
	// keeps none (TelemetrySession does), and before a person is asked for one. Where it cannot be read in
	// that moment, for another program holds it, the names stay that are known, and it is read again by itself,
	// beside the window's work and not in it.
	void reload();
	// Why nothing is read of the file, and nothing would be written, as a clause; "" when all is well, and
	// when there is no file yet.
	QString problem() const;

	// The list; "" for none at all. A program of its own may have its own.
	QString file() const;
	void setFile(const QString& path);

	// Why a name cannot be given, as a clause; "" when it can. The device's own rule for one, so that it can
	// go into the device one day: 64 bytes, no space at its ends, nothing that is no text; and something of
	// it has to be seen, and nothing of it may turn the text after it round, which the device does not ask.
	static QString problemOf(const QString& name);
	// The text without a mark that would turn what stands after it round: for words that a device says of itself.
	static QString straight(const QString& text);
	// An ID for the eye: its first ten signs and the last four, "1D003F0012…3333"; one of sixteen or less
	// whole. It looks at nothing else, so that one written on a sticker stays true. It never stands for
	// the device.
	static QString shortId(const QString& id);
	// The same beside a name, where two that are known here would look alike: then the whole ID. others: IDs
	// that are known beyond the list.
	QString signOf(const QString& id, const QStringList& others = {}) const;
	// A name and the sign beside it, as they stand in a line: the one place that puts them together. A name of a
	// script that goes from the right to the left, or one that ends in a mark of it, would take the sign's first
	// digits to its other side; then a mark stands between them that nobody sees (U+200E).
	static QString withSign(const QString& name, const QString& sign);
	// Another ID of the list has this name.
	bool isShared(const QString& id, const QString& name) const;
	// What each of these is called in a list of devices, as it is called now: DeviceSaid::told(), and
	// the sign stands beside a name as well that two of the list have. One is a map: id, name (the
	// device's own) and keeps, whether that is a name it keeps itself (ConnectionSession::keepsName());
	// of one that was written down without keeps it is not known, and then that alone is no reason for
	// a sign. Of one without a name the sign alone, and "" for one that does not say who it is either.
	QStringList calledAll(const QVariantList& devices) const;

Q_SIGNALS:
	// The name of this ID is another one, or there is none any more.
	void changed(const QString& id);
	void problemChanged();

private:
	DeviceNames();
	bool read(bool keeps = true);
	void take(QHash<QString, QString> names);
	void say(const QString& problem);
	void readOnce() const;
	QString file_, problem_;
	QHash<QString, QString> names_;
	QTimer again_;
	QElapsedTimer missing_; // since when the file is not where it was
	int misses_ = 0;
	bool read_ = false, there_ = false;
};
} // namespace telemetry::ux
#endif

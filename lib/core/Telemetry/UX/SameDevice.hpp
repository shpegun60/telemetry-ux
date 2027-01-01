/*
 * @file SameDevice.hpp
 * @brief The one answer to "is this the same device?".
 * @author Ruslan Kovtun (shpegun60)
 * SPDX-License-Identifier: MIT
 *
 * Three things that never stand for one another:
 * - the description's fingerprint says whether data and firmware fit: the layout, the
 *   types. Two devices of one kind with one firmware have the same;
 * - the device's ID, from its identity file, says which physical device it is;
 * - the port or the address says where it is connected. Boards change places on one COM6.
 *
 * Whoever keeps something of a device over a break that can act on one - what was typed for
 * it, polling - asks sameDevice() when a device is there again, and decides nothing by a
 * fingerprint or an address (doc/QmlElements.md, "Which device it is"). May still change.
 */
#ifndef TELEMETRY_UX_SAME_DEVICE_HPP
#define TELEMETRY_UX_SAME_DEVICE_HPP
#pragma once
#include <QtCore/QString>

namespace telemetry::ux {
// What a device says of itself.
struct DeviceSaid {
	QString id{};   // "" for one that does not say which one it is
	QString name{}; // for people; it proves nothing
	QString description{}; // its description's fingerprint
	// It has not said yet: ask again once it has.
	bool reading = false;
	// Its name is its own and outlives a restart (ConnectionSession::keepsName()): nobody gives
	// it another one here. Else the name is its firmware's, the same in every board of it.
	bool keeps = false;
	// What it is called, wherever a person reads it: by itself where it keeps a name, else as a
	// person called it on this computer (DeviceNames), else as its firmware says, without a mark
	// that would turn what stands beside it round; "" for one without a name. Nobody asks the device's own name for that, and nobody fills this by hand:
	// deviceHere() does, in <Telemetry/UX/DeviceHere.hpp>.
	QString shown() const;
	// Its ID for the eye (DeviceNames::shortId()) where that name does not tell which one it is:
	// one that is its firmware's alone, or that another one has too; "" else, and without an ID.
	QString sign() const;
	// ... and where something has to stand there: the ID of one without a name; "" for one
	// that says neither.
	QString words() const { return shown().isEmpty() ? id : shown(); }
	// words() with the sign beside them where there is one: "NUCLEO-H7S3L8 1D003F0012…3333". For
	// a place where two boards of one kind may follow one another: what is looked for, whose a
	// run is, who was at a port.
	QString told() const { return sign().isEmpty() ? words() : words() + QLatin1Char(' ') + sign(); }
};

enum class SameDevice {
	Yes,
	NotSaid, // neither has an ID: it may be the same one, and may not
	No
};

// sameConnection: the connection has not ended between the two.
inline SameDevice sameDevice(const DeviceSaid& before, const DeviceSaid& now, bool sameConnection = false)
{
	if (sameConnection)
		return SameDevice::Yes;
	if (now.reading)
		return SameDevice::NotSaid;
	if (before.id != now.id)
		return SameDevice::No;
	return now.id.isEmpty() ? SameDevice::NotSaid : SameDevice::Yes;
}

// Whether what is kept of the one has its place in the other: the same types at the same
// paths. It says nothing of which device it is.
inline bool sameDescription(const DeviceSaid& before, const DeviceSaid& now)
{
	return !before.description.isEmpty() && before.description == now.description;
}
} // namespace telemetry::ux
#endif

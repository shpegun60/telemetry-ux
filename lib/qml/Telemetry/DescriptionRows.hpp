/*
 * @file DescriptionRows.hpp
 * @brief What changed in a device's description, as rows for a person: their order, their weight, their advice.
 * @author Ruslan Kovtun (shpegun60)
 * SPDX-License-Identifier: MIT
 *
 * May still change.
 *
 * The one place that decides in which order changes stand, how much each of them
 * weighs and what it asks of whoever builds the program. TelemetrySession.changes,
 * and with it TelemetryRefusal, takes them from here, and so does a host's own window
 * over two descriptions: everybody shows the same order, and colours by `weight`
 * alone - the warning colour for "breaks" and "misleads", the ordinary one for "minor".
 */
#ifndef TELEMETRY_UX_DESCRIPTION_ROWS_HPP
#define TELEMETRY_UX_DESCRIPTION_ROWS_HPP
#pragma once
#include <integration/qt/DescriptionChanges.hpp>
#include <QtCore/QVariantList>

namespace telemetry::ux {

// The changes that integration::qt::descriptionChanges() found, each as
// { what, path, was, is, standsBefore, answer, text, weight, advice }:
//   what     added, gone, type, access, ask, unit, range, step, decimals, default, order or other
//   was, is  in words; of what is asked before a Command the device's sentence in quotes, or yes where it has none; of a
//            struct's members in another order those that moved, each with its place: "Ki 2nd, Kd 3rd"
//   standsBefore  of a member that is new or gone, the one after it that both have: "target". Empty where none is
//   weight   breaks (gone, type, access): code that uses the value has to change;
//            misleads (unit, range, the order of a struct's members, a new member that moves those after it): it builds as
//            before, and its numbers mean something else; or a Command that a person is to be asked about now, and is not;
//            minor: the rest, the order of the device's own values too
//   advice   what to do about it, in words, true of what the next build prints; "" for a kind of change that came with an SDK after this library
// First what breaks, then what misleads, then the rest; by path in each. May still change.
[[nodiscard]] QVariantList descriptionRows(const integration::qt::DescriptionChanges& changes);

} // namespace telemetry::ux
#endif

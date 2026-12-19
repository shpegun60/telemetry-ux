/*
 * @file ProtocolTerms.hpp
 * @brief Whether a status in plain words also names the protocol's own term (S4-F).
 * @author Ruslan Kovtun (shpegun60)
 * SPDX-License-Identifier: MIT
 *
 * One switch for the process, off by default. A program with QML sets it through
 * Wording, which tells its windows; one without sets it here.
 */
#ifndef TELEMETRY_UX_PROTOCOL_TERMS_HPP
#define TELEMETRY_UX_PROTOCOL_TERMS_HPP
#pragma once
#include <QtCore/QString>

namespace telemetry::ux::protocol_terms {
[[nodiscard]] bool shown() noexcept;
// What it was before.
bool show(bool on) noexcept;
// The words, and while the terms are shown the term after them in brackets:
// "the device did not answer in time [client Timeout (7)]".
[[nodiscard]] QString with(const QString& words, const QString& term);
} // namespace telemetry::ux::protocol_terms
#endif

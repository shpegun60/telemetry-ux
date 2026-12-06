/*
 * @file FileStatusWords.hpp
 * @brief Why a device refused a file request, in plain words, from one table (S4-F).
 * @author Ruslan Kovtun (shpegun60)
 * SPDX-License-Identifier: MIT
 *
 * The device file service's own answer (resource::Status), the part of the
 * status table StatusWords cannot hold without the files component: why()
 * the plain clause, "the device has no such file"; term() the protocol's
 * name, "resource InvalidFile (1)"; said() the clause with the term while
 * Wording.protocolTerms is on. Ok has no why.
 */
#ifndef TELEMETRY_UX_FILESTATUSWORDS_HPP
#define TELEMETRY_UX_FILESTATUSWORDS_HPP
#pragma once

#include <resource/Types.hpp>
#include <QtCore/QString>

namespace telemetry::ux::file_status_words {
QString why(resource::Status status);
QString term(resource::Status status);
QString said(resource::Status status);
} // namespace telemetry::ux::file_status_words

#endif // TELEMETRY_UX_FILESTATUSWORDS_HPP

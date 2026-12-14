/*
 * @file WorkbenchTypes.hpp
 * @brief The SDK's Workbench in the sizes this library uses it.
 * @author Ruslan Kovtun (shpegun60)
 * SPDX-License-Identifier: MIT
 */
#ifndef TELEMETRY_UX_WORKBENCH_TYPES_HPP
#define TELEMETRY_UX_WORKBENCH_TYPES_HPP
#pragma once
#include <integration/inspector/InspectorModel.hpp>
#include <integration/workbench/WorkbenchModel.hpp>
#include <cstddef>

namespace telemetry::ux {
// The largest Field value the GUI reads whole (a struct read for its
// members included) and the largest it writes back.
inline constexpr std::size_t workbenchPayloadBytes = 4096;
inline constexpr std::size_t workbenchSnapshotBytes = 65536;
using Inspector =
    telemetry::integration::inspector::InspectorModel<8, workbenchPayloadBytes, workbenchSnapshotBytes>;
// ReadMany copies its bounded binding into the existing FIFO completion slot.
// This opt-in GUI budget does not change the portable Workbench default.
using Workbench = telemetry::integration::workbench::WorkbenchModel<8, workbenchPayloadBytes,
                                                                    workbenchSnapshotBytes, 1536>;
using WorkbenchView = telemetry::integration::workbench::WorkbenchView<8, workbenchPayloadBytes,
                                                                       workbenchSnapshotBytes, 1536>;
} // namespace telemetry::ux
#endif

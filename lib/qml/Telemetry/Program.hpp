/*
 * @file Program.hpp
 * @brief The two calls of a program's main(): the panels' style, and its first window.
 * @author Ruslan Kovtun (shpegun60)
 * SPDX-License-Identifier: MIT
 *
 *   int main(int argc, char** argv)
 *   {
 *       QGuiApplication application(argc, argv);
 *       QGuiApplication::setOrganizationName("Own");
 *       QGuiApplication::setApplicationName("Thermostat");
 *       telemetry::ux::useTelemetryStyle();
 *       QQmlApplicationEngine engine;
 *       return telemetry::ux::showWindow(engine, "Thermostat", "Main") ? application.exec() : 1;
 *   }
 *
 * May still change.
 */
#ifndef TELEMETRY_UX_PROGRAM_HPP
#define TELEMETRY_UX_PROGRAM_HPP
#pragma once
#include <QtCore/QString>
#include <QtQml/QQmlApplicationEngine>

namespace telemetry::ux {

// The controls look as the panels were designed: the style TelemetryDark. Before
// the engine is made. May still change.
void useTelemetryStyle();

// Loads <type>.qml of the program's QML module and shows it, one that forgot
// `visible: true` too. When it cannot be made, a window says in which file and
// line and why, as the log does; the program then ends with 1 once that window is
// closed. False: not even that window could be made, and the log has it all.
// May still change.
[[nodiscard]] bool showWindow(QQmlApplicationEngine& engine, const QString& module, const QString& type);

} // namespace telemetry::ux
#endif

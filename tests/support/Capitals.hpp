// Folders where settings.csv and Settings.csv are two files: on Linux, on some volumes of macOS, and on Windows where a folder is told so. MIT.
#pragma once
#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QProcess>

namespace capitals {
// The same name in capitals and not is two files there, or one.
inline bool apart(const QString& folder)
{
	const auto one = folder + QStringLiteral("/one.tmp"), other = folder + QStringLiteral("/ONE.tmp");
	QFile first(one);
	const bool two = first.open(QIODevice::WriteOnly) && !QFile::exists(other);
	first.remove();
	return two;
}
// Made, and told to keep them apart where the system can: what it does then is as apart() says.
inline bool makeApart(const QString& folder)
{
	QDir().mkpath(folder);
#ifdef Q_OS_WIN
	QProcess tell;
	tell.start(QStringLiteral("fsutil"), {QStringLiteral("file"), QStringLiteral("setCaseSensitiveInfo"), QDir::toNativeSeparators(folder), QStringLiteral("enable")});
	(void)tell.waitForFinished();
#endif
	return apart(folder);
}
} // namespace capitals

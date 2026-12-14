// Links, names past MAX_PATH and names that stay inside a folder. MIT.
#include "LocalPath.hpp"

#include <QtCore/QDir>
#include <QtCore/QFileInfo>

namespace telemetry::recording {
bool linkedComponent(const QString& path)
{
    auto current = QDir::cleanPath(QFileInfo(path).absoluteFilePath());
    for (;;) {
        const QFileInfo info(current);
        if (info.isSymbolicLink() || info.isJunction() || info.isShortcut() || info.isAlias())
            return true;
        const auto parent = info.absolutePath();
        if (parent == current)
            return false;
        current = parent;
    }
}

// Qt's own file APIs reach past MAX_PATH because Qt hands Windows an
// extended-length name (\\?\C:\... or \\?\UNC\server\share\...). SQLite opens
// the name it is given, so a plain one fails once the database, or the -wal,
// -shm or -journal name SQLite makes by appending to it, passes 260
// characters. QLockFile creates its file under the extended name but deletes
// it under the plain one, so past MAX_PATH it leaves the lock behind and the
// next owner finds it taken; given the
// extended name, it deletes what it made. The path must be absolute and clean:
// Windows does not normalise a name with this prefix. Always, not only when
// long: one spelling for every caller, as Qt's own, rather than a threshold
// that a suffix would make easy to get wrong by a few characters.
QString extendedLengthPath(const QString& path)
{
#ifdef Q_OS_WIN
    const auto native = QDir::toNativeSeparators(QDir::cleanPath(QFileInfo(path).absoluteFilePath()));
    if (native.startsWith(QLatin1String("\\\\")))
        return QStringLiteral("\\\\?\\UNC\\") + native.mid(2);
    return QStringLiteral("\\\\?\\") + native;
#else
    return path;
#endif
}

bool databaseName(const QString& file)
{
    const auto parts = file.split(u'/', Qt::KeepEmptyParts);
    if (file.size() > 512 || !parts.last().endsWith(u".sqlite") || parts.last().size() <= 7)
        return false;
    for (const auto& part : parts) {
        // "." and "..", and what Windows drops from a name's end.
        if (part.isEmpty() || part.size() > 200 || part.endsWith(u'.') || part.endsWith(u' ') || part.startsWith(u' '))
            return false;
        for (const auto c : part)
            if (c < u' ' || QStringView(u"<>:\"|?*\\").contains(c))
                return false;
    }
    return true;
}
} // namespace telemetry::recording

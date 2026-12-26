// SPDX-License-Identifier: Apache-2.0
#include "DesktopApplications.hpp"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QLocale>
#include <QMap>
#include <QProcess>
#include <QSet>
#include <QStandardPaths>
#include <QTextStream>

#include <algorithm>

namespace ax310::app
{
namespace
{
    [[nodiscard]] QMap<QString, QString> readEntry(QString const& path)
    {
        QFile file(path);
        if (!file.open(QIODevice::ReadOnly | QIODevice::Text))
            return {};

        QMap<QString, QString> fields;
        QTextStream stream(&file);
        bool inEntry = false;
        while (!stream.atEnd())
        {
            auto const line = stream.readLine().trimmed();
            if (line.startsWith(QLatin1Char('[')))
            {
                inEntry = line == QStringLiteral("[Desktop Entry]");
                continue;
            }
            auto const separator = line.indexOf(QLatin1Char('='));
            if (inEntry && !line.startsWith(QLatin1Char('#')) && separator > 0)
                fields.insert(line.left(separator), line.mid(separator + 1));
        }
        return fields;
    }

    [[nodiscard]] bool on(QMap<QString, QString> const& entry, QString const& key)
    {
        return entry.value(key).compare(QStringLiteral("true"), Qt::CaseInsensitive) == 0;
    }

    [[nodiscard]] QString unescape(QString const& value)
    {
        QString result;
        bool escaped = false;
        for (auto const character: value)
        {
            if (!escaped && character == QLatin1Char('\\'))
            {
                escaped = true;
                continue;
            }
            if (escaped)
            {
                if (character == QLatin1Char('s'))
                    result.append(QLatin1Char(' '));
                else if (character == QLatin1Char('n') || character == QLatin1Char('r')
                         || character == QLatin1Char('t'))
                    result.append(QLatin1Char(' '));
                else
                    result.append(character);
                escaped = false;
            }
            else
                result.append(character);
        }
        if (escaped)
            result.append(QLatin1Char('\\'));
        return result;
    }

    [[nodiscard]] QString localizedName(QMap<QString, QString> const& entry)
    {
        auto const locale = QLocale::system().name();
        QStringList const variants {
            locale, locale.section(QLatin1Char('_'), 0, 0)
        };
        for (auto const& variant: variants)
        {
            auto const translated = entry.value(QStringLiteral("Name[%1]").arg(variant));
            if (!translated.isEmpty())
                return unescape(translated);
        }
        return unescape(entry.value(QStringLiteral("Name")));
    }

    [[nodiscard]] bool matchesDesktop(QString const& values, QStringList const& desktops)
    {
        auto const list = values.split(QLatin1Char(';'), Qt::SkipEmptyParts);
        return std::any_of(desktops.cbegin(), desktops.cend(), [&](QString const& desktop) { return list.contains(desktop); });
    }

    void collectDesktopFiles(QDir const& directory, QStringList& paths)
    {
        auto const entries = directory.entryInfoList(QDir::Files | QDir::Dirs | QDir::Readable
                                                      | QDir::NoDotAndDotDot, QDir::Name);
        for (auto const& entry: entries)
        {
            if (entry.isDir() && !entry.isSymLink())
                collectDesktopFiles(QDir(entry.absoluteFilePath()), paths);
            else if (entry.isFile() && entry.fileName().endsWith(QStringLiteral(".desktop")))
                paths.append(entry.absoluteFilePath());
        }
    }

    [[nodiscard]] bool visibleApplication(QMap<QString, QString> const& entry)
    {
        if (entry.value(QStringLiteral("Type")) != QStringLiteral("Application")
            || on(entry, QStringLiteral("Hidden")) || on(entry, QStringLiteral("NoDisplay")))
            return false;

        if (entry.value(QStringLiteral("Exec")).isEmpty() && !on(entry, QStringLiteral("DBusActivatable")))
            return false;

        auto const tryExec = entry.value(QStringLiteral("TryExec"));
        if (!tryExec.isEmpty() && QStandardPaths::findExecutable(tryExec).isEmpty())
            return false;

        auto const desktops = qEnvironmentVariable("XDG_CURRENT_DESKTOP").split(QLatin1Char(':'), Qt::SkipEmptyParts);
        auto const only = entry.value(QStringLiteral("OnlyShowIn"));
        if (!only.isEmpty() && !matchesDesktop(only, desktops))
            return false;
        return !matchesDesktop(entry.value(QStringLiteral("NotShowIn")), desktops);
    }
} // namespace

QList<DesktopApplication> desktopApplications(QStringList dataRoots)
{
    if (dataRoots.isEmpty())
    {
        dataRoots = QStandardPaths::standardLocations(QStandardPaths::GenericDataLocation);
        // Flatpak exports are usually already in XDG_DATA_DIRS.
        dataRoots.append(QStandardPaths::writableLocation(QStandardPaths::HomeLocation)
                         + QStringLiteral("/.local/share/flatpak/exports/share"));
        dataRoots.append(QStringLiteral("/var/lib/flatpak/exports/share"));
        dataRoots.removeDuplicates();
    }

    QList<DesktopApplication> result;
    QSet<QString> seen;
    for (auto const& root: dataRoots)
    {
        QDir const directory(QDir(root).filePath(QStringLiteral("applications")));
        QStringList paths;
        collectDesktopFiles(directory, paths);
        for (auto const& path: paths)
        {
            auto id = directory.relativeFilePath(path);
            id.replace(QLatin1Char('/'), QLatin1Char('-'));
            if (seen.contains(id))
                continue;
            // Hidden user entries suppress an entry with the same ID from a lower-priority directory.
            seen.insert(id);
            auto const entry = readEntry(path);
            if (!visibleApplication(entry))
                continue;
            auto const name = localizedName(entry);
            if (!name.isEmpty())
                result.append(DesktopApplication { id, name, path });
        }
    }
    std::sort(result.begin(), result.end(), [](DesktopApplication const& left, DesktopApplication const& right) {
        auto const compared = QString::localeAwareCompare(left.name.toCaseFolded(), right.name.toCaseFolded());
        return compared == 0 ? left.id < right.id : compared < 0;
    });
    return result;
}

bool launchDetached(QString const& executable, QStringList const& arguments)
{
    auto const path = QStandardPaths::findExecutable(executable);
    if (path.isEmpty())
        return false;
    QProcess process;
    process.setProgram(path);
    process.setArguments(arguments);
    process.setStandardInputFile(QProcess::nullDevice());
    process.setStandardOutputFile(QProcess::nullDevice());
    process.setStandardErrorFile(QProcess::nullDevice());
    return process.startDetached();
}

QString launchDesktopApplication(QString const& desktopId)
{
    for (auto const& app: desktopApplications())
    {
        if (app.id != desktopId)
            continue;
        // The desktop launcher handles Exec field codes, working directory and D-Bus activation.
        if (launchDetached(QStringLiteral("gio"), { QStringLiteral("launch"), app.path })
            || launchDetached(QStringLiteral("gtk-launch"), { app.id }))
            return QStringLiteral("Inicio solicitado: %1").arg(app.name);
        return QStringLiteral("No hay un lanzador de aplicaciones disponible (gio o gtk-launch).");
    }
    return QStringLiteral("La aplicación seleccionada ya no está disponible.");
}

} // namespace ax310::app

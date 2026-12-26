// SPDX-License-Identifier: Apache-2.0
#include "ButtonShortcuts.hpp"

#include "DesktopApplications.hpp"

#include <QColor>
#include <QDesktopServices>
#include <QFileInfo>
#include <QProcess>
#include <QRegularExpression>
#include <QSettings>
#include <QStandardPaths>
#include <QStringList>
#include <QUrl>

#include <memory>

namespace ax310::app
{
namespace
{
    [[nodiscard]] std::unique_ptr<QSettings> openShortcuts(QString const& filePath)
    {
        if (filePath.isEmpty())
            return std::make_unique<QSettings>(QSettings::IniFormat, QSettings::UserScope,
                                               QStringLiteral("ax310"), QStringLiteral("button-shortcuts"));

        return std::make_unique<QSettings>(filePath, QSettings::IniFormat);
    }

    [[nodiscard]] bool webUrl(QString const& target)
    {
        QUrl const url(target, QUrl::StrictMode);
        return url.isValid() && !url.host().isEmpty()
            && (url.scheme() == QStringLiteral("https") || url.scheme() == QStringLiteral("http"));
    }

    [[nodiscard]] QString launchWeb(QString const& target)
    {
        if (!webUrl(target))
            return QStringLiteral("Introduce una página http:// o https:// válida.");

        return QDesktopServices::openUrl(QUrl(target, QUrl::StrictMode))
            ? QStringLiteral("Apertura solicitada al navegador.")
            : QStringLiteral("No se pudo abrir el navegador.");
    }

} // namespace

ButtonShortcuts defaultButtonShortcuts()
{
    // The first two shortcuts are ready to use; the other two are unassigned.
    return {{
        { QStringLiteral("Spotify"), QStringLiteral("spotify"), {}, QStringLiteral("#1DB954") },
        { QStringLiteral("ChatGPT"), QStringLiteral("chatgpt"), {}, QStringLiteral("#FFFFFF") },
        { QStringLiteral("Botón 3"), QStringLiteral("none"), {}, QStringLiteral("#4285F4") },
        { QStringLiteral("Botón 4"), QStringLiteral("none"), {}, QStringLiteral("#A855F7") },
    }};
}

QString validateButtonShortcut(ButtonShortcut const& shortcut)
{
    if (shortcut.name.trimmed().isEmpty() || shortcut.name.size() > 48)
        return QStringLiteral("El nombre debe tener de 1 a 48 caracteres.");

    static QRegularExpression const hex(QStringLiteral(R"(^#[0-9A-Fa-f]{6}$)"));
    if (!hex.match(shortcut.colour).hasMatch() || !QColor(shortcut.colour).isValid())
        return QStringLiteral("Usa un color RGB en formato #RRGGBB.");

    if (shortcut.target.size() > 2048)
        return QStringLiteral("El destino es demasiado largo.");

    if (shortcut.action == QStringLiteral("web"))
        return webUrl(shortcut.target) ? QString {} : QStringLiteral("Introduce una URL http:// o https://.");

    if (shortcut.action == QStringLiteral("desktop"))
    {
        return !shortcut.target.isEmpty() && shortcut.target.endsWith(QStringLiteral(".desktop"))
            && !shortcut.target.contains(QLatin1Char('/')) && !shortcut.target.contains(QLatin1Char('\\'))
            ? QString {} : QStringLiteral("Selecciona una aplicación instalada.");
    }

    if (shortcut.action == QStringLiteral("app"))
    {
        auto const parts = QProcess::splitCommand(shortcut.target);
        return !parts.isEmpty() && !parts.front().isEmpty()
            ? QString {} : QStringLiteral("Introduce el ejecutable de la aplicación.");
    }

    if (shortcut.action == QStringLiteral("none") || shortcut.action == QStringLiteral("spotify")
        || shortcut.action == QStringLiteral("chatgpt"))
        return {};

    return QStringLiteral("Acción no reconocida.");
}

ButtonShortcuts loadButtonShortcuts(QString const& filePath)
{
    auto const store = openShortcuts(filePath);
    auto shortcuts = defaultButtonShortcuts();
    for (auto const button: AllButtons)
    {
        auto& shortcut = shortcuts[indexOf(button)];
        store->beginGroup(QStringLiteral("button_%1").arg(static_cast<int>(indexOf(button))));
        ButtonShortcut const saved {
            store->value(QStringLiteral("name"), shortcut.name).toString(),
            store->value(QStringLiteral("action"), shortcut.action).toString(),
            store->value(QStringLiteral("target"), shortcut.target).toString(),
            store->value(QStringLiteral("colour"), shortcut.colour).toString(),
        };
        store->endGroup();
        if (validateButtonShortcut(saved).isEmpty())
            shortcut = saved;
    }
    return shortcuts;
}

bool storeButtonShortcut(Button button, ButtonShortcut const& shortcut, QString const& filePath)
{
    if (indexOf(button) >= ButtonCount || !validateButtonShortcut(shortcut).isEmpty())
        return false;

    auto const store = openShortcuts(filePath);
    store->beginGroup(QStringLiteral("button_%1").arg(static_cast<int>(indexOf(button))));
    store->setValue(QStringLiteral("name"), shortcut.name);
    store->setValue(QStringLiteral("action"), shortcut.action);
    store->setValue(QStringLiteral("target"), shortcut.target);
    store->setValue(QStringLiteral("colour"), shortcut.colour);
    store->endGroup();
    store->sync();
    return store->status() == QSettings::NoError;
}

QString launchButtonShortcut(ButtonShortcut const& shortcut)
{
    if (auto const error = validateButtonShortcut(shortcut); !error.isEmpty())
        return error;

    if (shortcut.action == QStringLiteral("none"))
        return QStringLiteral("Botón sin acción.");

    if (shortcut.action == QStringLiteral("spotify"))
    {
        if (launchDetached(QStringLiteral("spotify")) || launchDetached(QStringLiteral("spotify-launcher")))
            return QStringLiteral("Inicio de Spotify solicitado.");

        auto const desktopFile = QStringLiteral("applications/com.spotify.Client.desktop");
        auto const installed = !QStandardPaths::locate(QStandardPaths::GenericDataLocation, desktopFile).isEmpty()
            || QFileInfo::exists(QStringLiteral("/var/lib/flatpak/exports/share/") + desktopFile)
            || QFileInfo::exists(QStandardPaths::writableLocation(QStandardPaths::HomeLocation)
                                 + QStringLiteral("/.local/share/flatpak/exports/share/") + desktopFile);
        if (installed && launchDetached(QStringLiteral("flatpak"),
                                       { QStringLiteral("run"), QStringLiteral("com.spotify.Client") }))
            return QStringLiteral("Inicio de Spotify (Flatpak) solicitado.");

        return launchWeb(QStringLiteral("https://open.spotify.com/"));
    }

    if (shortcut.action == QStringLiteral("chatgpt"))
        return launchWeb(QStringLiteral("https://chatgpt.com/"));

    if (shortcut.action == QStringLiteral("web"))
        return launchWeb(shortcut.target);

    if (shortcut.action == QStringLiteral("desktop"))
        return launchDesktopApplication(shortcut.target);

    // The executable and arguments are passed separately, never through a shell.
    auto parts = QProcess::splitCommand(shortcut.target);
    auto const executable = parts.takeFirst();
    return launchDetached(executable, parts)
        ? QStringLiteral("Inicio solicitado: %1").arg(shortcut.name)
        : QStringLiteral("No se pudo iniciar %1. Comprueba el ejecutable.").arg(shortcut.name);
}

} // namespace ax310::app

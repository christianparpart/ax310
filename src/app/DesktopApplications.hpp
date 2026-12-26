// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <QList>
#include <QString>
#include <QStringList>

namespace ax310::app
{

struct DesktopApplication
{
    QString id;
    QString name;
    QString path;
};

/// Enumerates launchable, visible XDG desktop entries, respecting data-directory precedence.
/// Explicit data roots are useful for testing without scanning the user's applications.
[[nodiscard]] QList<DesktopApplication> desktopApplications(QStringList dataRoots = {});

/// Starts an executable detached from the console, discarding inherited output.
[[nodiscard]] bool launchDetached(QString const& executable, QStringList const& arguments = {});

/// Looks up a desktop ID again at launch time; never interprets its contents as shell code.
[[nodiscard]] QString launchDesktopApplication(QString const& desktopId);

} // namespace ax310::app

// SPDX-License-Identifier: Apache-2.0
#include <app/DesktopApplications.hpp>

#include <QByteArray>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QTemporaryDir>

#include <catch2/catch_test_macros.hpp>

using namespace ax310;

namespace
{
    void writeEntry(QString const& root, QString const& id, QByteArray const& data)
    {
        QString const path = QDir(root).filePath(QStringLiteral("applications/") + id);
        REQUIRE(QDir().mkpath(QFileInfo(path).absolutePath()));
        QFile file(path);
        REQUIRE(file.open(QIODevice::WriteOnly));
        REQUIRE(file.write(data) == data.size());
    }
} // namespace

TEST_CASE("installed application list respects XDG priority and visibility", "[shortcuts][desktop]")
{
    QTemporaryDir const user;
    QTemporaryDir const system;
    REQUIRE(user.isValid());
    REQUIRE(system.isValid());
    writeEntry(system.path(), QStringLiteral("spotify.desktop"),
               "[Desktop Entry]\nType=Application\nName=Spotify System\nExec=spotify\n");
    writeEntry(user.path(), QStringLiteral("spotify.desktop"),
               "[Desktop Entry]\nType=Application\nName=Spotify User\nExec=spotify\n");
    writeEntry(system.path(), QStringLiteral("hidden.desktop"),
               "[Desktop Entry]\nType=Application\nName=Hidden\nExec=test\n");
    writeEntry(user.path(), QStringLiteral("hidden.desktop"),
               "[Desktop Entry]\nHidden=true\n");
    writeEntry(system.path(), QStringLiteral("nodisplay.desktop"),
               "[Desktop Entry]\nType=Application\nName=Internal\nNoDisplay=true\nExec=test\n");
    writeEntry(system.path(), QStringLiteral("nested/chat.desktop"),
               "[Desktop Entry]\nType=Application\nName=ChatGPT\nExec=test\n");
    auto const apps = app::desktopApplications({ user.path(), system.path() });
    REQUIRE(apps.size() == 2);
    CHECK(apps[0].name == QStringLiteral("ChatGPT"));
    CHECK(apps[0].id == QStringLiteral("nested-chat.desktop"));
    CHECK(apps[1].name == QStringLiteral("Spotify User"));
    CHECK(apps[1].id == QStringLiteral("spotify.desktop"));
}

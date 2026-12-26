// SPDX-License-Identifier: Apache-2.0
#include <app/ButtonShortcuts.hpp>

#include <QTemporaryDir>

#include <catch2/catch_test_macros.hpp>

using namespace ax310;

TEST_CASE("button shortcuts have two ready actions and two unassigned buttons", "[shortcuts]")
{
    auto const shortcuts = app::defaultButtonShortcuts();
    CHECK(shortcuts[0].action == QStringLiteral("spotify"));
    CHECK(shortcuts[1].action == QStringLiteral("chatgpt"));
    CHECK(shortcuts[2].action == QStringLiteral("none"));
    CHECK(shortcuts[3].action == QStringLiteral("none"));
    for (auto const& shortcut: shortcuts)
        CHECK(app::validateButtonShortcut(shortcut).isEmpty());
}

TEST_CASE("a shortcut keeps its destination and colour in a separate settings file", "[shortcuts]")
{
    QTemporaryDir const directory;
    REQUIRE(directory.isValid());
    auto const file = directory.filePath(QStringLiteral("buttons.ini"));
    app::ButtonShortcut const wanted { QStringLiteral("Steam"), QStringLiteral("app"),
                                       QStringLiteral("steam"), QStringLiteral("#00FF77") };
    REQUIRE(app::storeButtonShortcut(Button::BottomLeft, wanted, file));
    auto const loaded = app::loadButtonShortcuts(file);
    CHECK(loaded[indexOf(Button::BottomLeft)].name == wanted.name);
    CHECK(loaded[indexOf(Button::BottomLeft)].target == wanted.target);
    CHECK(loaded[indexOf(Button::BottomLeft)].colour == wanted.colour);
    CHECK(loaded[indexOf(Button::TopLeft)].action == QStringLiteral("spotify"));
}

TEST_CASE("invalid button colours actions and destinations are refused", "[shortcuts]")
{
    auto shortcut = app::defaultButtonShortcuts()[0];
    shortcut.colour = QStringLiteral("blue");
    CHECK_FALSE(app::validateButtonShortcut(shortcut).isEmpty());
    shortcut.colour = QStringLiteral("#000000");
    shortcut.action = QStringLiteral("invalid");
    CHECK_FALSE(app::validateButtonShortcut(shortcut).isEmpty());
    shortcut.action = QStringLiteral("web");
    shortcut.target = QStringLiteral("file:///etc/passwd");
    CHECK_FALSE(app::validateButtonShortcut(shortcut).isEmpty());
    shortcut.target = QStringLiteral("https://chatgpt.com");
    CHECK(app::validateButtonShortcut(shortcut).isEmpty());
    shortcut.action = QStringLiteral("desktop");
    shortcut.target = QStringLiteral("org.kde.konsole.desktop");
    CHECK(app::validateButtonShortcut(shortcut).isEmpty());
    shortcut.target = QStringLiteral("/tmp/arbitrary.desktop");
    CHECK_FALSE(app::validateButtonShortcut(shortcut).isEmpty());
    shortcut.action = QStringLiteral("app");
    shortcut.target.clear();
    CHECK_FALSE(app::validateButtonShortcut(shortcut).isEmpty());
    shortcut.target = QStringLiteral("spotify");
    CHECK(app::validateButtonShortcut(shortcut).isEmpty());
}

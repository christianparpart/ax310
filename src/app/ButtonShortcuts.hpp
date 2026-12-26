// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <ax310/Types.hpp>

#include <QString>

#include <array>

namespace ax310::app
{

struct ButtonShortcut
{
    QString name;
    QString action;
    QString target;
    QString colour;
};

using ButtonShortcuts = std::array<ButtonShortcut, ButtonCount>;

[[nodiscard]] ButtonShortcuts defaultButtonShortcuts();
[[nodiscard]] QString validateButtonShortcut(ButtonShortcut const& shortcut);
[[nodiscard]] ButtonShortcuts loadButtonShortcuts(QString const& filePath = {});
[[nodiscard]] bool storeButtonShortcut(Button button, ButtonShortcut const& shortcut,
                                      QString const& filePath = {});

/// Invoked on the GUI thread only, in response to a physical press or a test click.
/// Returns a message describing the request or the reason it could not be sent.
[[nodiscard]] QString launchButtonShortcut(ButtonShortcut const& shortcut);

} // namespace ax310::app

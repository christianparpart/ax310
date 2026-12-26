// SPDX-License-Identifier: Apache-2.0
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import AX310.App

Dialog {
    id: editor
    objectName: "buttonEditor"
    title: "Botones físicos"
    modal: true
    width: parent ? Math.min(parent.width - 32, 760) : 760
    height: parent ? Math.min(parent.height - 32, kind.currentValue === "desktop" ? 690 : 485) : 485
    padding: 20
    spacing: 12
    anchors.centerIn: parent
    closePolicy: Popup.CloseOnEscape
    standardButtons: Dialog.NoButton

    property int selected: 0
    property string feedback: ""
    property string selectedDesktopId: ""
    property string previousCommand: ""
    readonly property var filteredApplications: {
        const all = ax310Device ? ax310Device.installedApplications : []
        const query = searchField.text.trim().toLowerCase()
        const matches = []
        for (let i = 0; i < all.length; ++i) {
            const app = all[i]
            if (query === "" || app.name.toLowerCase().includes(query) || app.id.toLowerCase().includes(query))
                matches.push(app)
        }
        return matches
    }
    readonly property var actions: [
        { label: "Sin acción", value: "none" },
        { label: "Spotify", value: "spotify" },
        { label: "ChatGPT", value: "chatgpt" },
        { label: "Aplicación instalada", value: "desktop" },
        { label: "Página web", value: "web" }
    ]
    readonly property var positions: ["Superior izq.", "Superior der.", "Inferior izq.", "Inferior der."]

    function selectButton(i) {
        if (!ax310Device || i < 0 || i >= ax310Device.buttonShortcuts.length)
            return
        selected = i
        const shortcut = ax310Device.buttonShortcuts[i]
        nameField.text = shortcut.name
        let kindIndex = 0
        const action = shortcut.action === "app" ? "desktop" : shortcut.action
        for (let n = 0; n < actions.length; ++n) {
            if (actions[n].value === action)
                kindIndex = n
        }
        kind.currentIndex = kindIndex
        previousCommand = shortcut.action === "app" ? shortcut.target : ""
        selectedDesktopId = shortcut.action === "desktop" ? shortcut.target : ""
        targetField.text = shortcut.action === "web" ? shortcut.target : ""
        searchField.text = ""
        hexField.text = shortcut.colour
        feedback = ""
    }

    onOpened: {
        if (ax310Device)
            ax310Device.refreshInstalledApplications()
        selectButton(selected)
    }

    contentItem: ScrollView {
        id: scroll
        clip: true
        contentWidth: availableWidth
        ColumnLayout {
            width: scroll.availableWidth
            spacing: 12

            Text {
                Layout.fillWidth: true
                text: "Selecciona un botón según su posición en el AX310."
                color: Theme.inkDim
                font.pixelSize: 13
                wrapMode: Text.WordWrap
            }

            GridLayout {
                columns: 2
                Layout.fillWidth: true
                rowSpacing: 8
                columnSpacing: 8
                Repeater {
                    model: 4
                    delegate: Rectangle {
                        id: tile
                        required property int index
                        readonly property var shortcut: ax310Device ? ax310Device.buttonShortcuts[index] : null
                        Layout.fillWidth: true
                        Layout.preferredHeight: 58
                        color: editor.selected === index ? "#293237" : Theme.ground
                        radius: 5
                        border.width: editor.selected === index ? 2 : 1
                        border.color: shortcut ? shortcut.colour : Theme.rule

                        RowLayout {
                            anchors.fill: parent
                            anchors.margins: 10
                            spacing: 10
                            Rectangle {
                                width: 20; height: 20; radius: 4
                                color: tile.shortcut ? tile.shortcut.colour : Theme.rule
                                border.color: Theme.inkDim
                            }
                            ColumnLayout {
                                Layout.fillWidth: true
                                spacing: 1
                                Text {
                                    Layout.fillWidth: true
                                    text: editor.positions[tile.index]
                                    color: Theme.inkDim
                                    font.pixelSize: 11
                                    elide: Text.ElideRight
                                }
                                Text {
                                    Layout.fillWidth: true
                                    color: Theme.ink
                                    text: tile.shortcut ? tile.shortcut.name : ""
                                    font.pixelSize: 15
                                    font.bold: true
                                    elide: Text.ElideRight
                                }
                            }
                        }
                        MouseArea { anchors.fill: parent; onClicked: editor.selectButton(tile.index) }
                    }
                }
            }

            RowLayout {
                Layout.fillWidth: true
                spacing: 12
                ColumnLayout {
                    Layout.fillWidth: true
                    Text { text: "Nombre"; color: Theme.ink; font.pixelSize: 12 }
                    TextField {
                        id: nameField
                        objectName: "shortcutName"
                        Layout.fillWidth: true
                        maximumLength: 48
                        placeholderText: "Mi aplicación"
                    }
                }
                ColumnLayout {
                    Layout.fillWidth: true
                    Text { text: "Acción"; color: Theme.ink; font.pixelSize: 12 }
                    ComboBox {
                        id: kind
                        objectName: "shortcutAction"
                        Layout.fillWidth: true
                        model: editor.actions
                        textRole: "label"
                        valueRole: "value"
                    }
                }
            }

            ColumnLayout {
                Layout.fillWidth: true
                visible: kind.currentValue === "web"
                Text {
                    text: "Dirección web"
                    color: Theme.ink
                    font.pixelSize: 12
                }
                TextField {
                    id: targetField
                    objectName: "shortcutTarget"
                    Layout.fillWidth: true
                    maximumLength: 2048
                    placeholderText: "https://ejemplo.com"
                }
            }

            ColumnLayout {
                Layout.fillWidth: true
                spacing: 6
                visible: kind.currentValue === "desktop"

                RowLayout {
                    Layout.fillWidth: true
                    Text {
                        text: "Aplicaciones instaladas"
                        color: Theme.ink
                        font.pixelSize: 12
                    }
                    Item { Layout.fillWidth: true }
                    Text {
                        text: editor.filteredApplications.length + " resultados"
                        color: Theme.inkDim
                        font.pixelSize: 11
                    }
                    Button {
                        text: "Actualizar"
                        onClicked: if (ax310Device) ax310Device.refreshInstalledApplications()
                    }
                }
                TextField {
                    id: searchField
                    objectName: "applicationSearch"
                    Layout.fillWidth: true
                    placeholderText: "Buscar por nombre de aplicación…"
                }
                Text {
                    Layout.fillWidth: true
                    visible: editor.previousCommand !== "" && editor.selectedDesktopId === ""
                    text: "Acceso anterior: elige una aplicación para reemplazarlo."
                    color: Theme.inkDim
                    wrapMode: Text.WordWrap
                    font.pixelSize: 12
                }
                Rectangle {
                    Layout.fillWidth: true
                    Layout.preferredHeight: 158
                    color: Theme.ground
                    border.color: Theme.rule
                    radius: 5

                    ListView {
                        id: applicationList
                        objectName: "applicationList"
                        anchors.fill: parent
                        anchors.margins: 5
                        clip: true
                        model: editor.filteredApplications
                        spacing: 3
                        ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }

                        delegate: Rectangle {
                            id: appRow
                            required property var modelData
                            width: Math.max(0, ListView.view.width - 14)
                            height: 38
                            radius: 4
                            color: modelData.id === editor.selectedDesktopId ? "#293F4C" : "transparent"
                            border.color: modelData.id === editor.selectedDesktopId ? Theme.creator : Theme.rule
                            RowLayout {
                                anchors.fill: parent
                                anchors.leftMargin: 10
                                anchors.rightMargin: 10
                                Text {
                                    Layout.fillWidth: true
                                    text: appRow.modelData.name
                                    color: Theme.ink
                                    font.pixelSize: 14
                                    elide: Text.ElideRight
                                }
                                Text {
                                    Layout.maximumWidth: 220
                                    text: appRow.modelData.id
                                    color: Theme.inkDim
                                    font.pixelSize: 10
                                    elide: Text.ElideRight
                                }
                            }
                            MouseArea {
                                anchors.fill: parent
                                onClicked: {
                                    editor.selectedDesktopId = appRow.modelData.id
                                    nameField.text = appRow.modelData.name.substring(0, 48)
                                    editor.previousCommand = ""
                                }
                            }
                        }
                    }
                    Text {
                        anchors.centerIn: parent
                        visible: applicationList.count === 0
                        text: "No hay aplicaciones que coincidan"
                        color: Theme.inkDim
                    }
                }
                Text {
                    Layout.fillWidth: true
                    text: editor.selectedDesktopId === "" ? "Selecciona una aplicación de la lista."
                        : "Seleccionada: " + editor.selectedDesktopId
                    color: Theme.inkDim
                    font.pixelSize: 11
                    elide: Text.ElideRight
                }
            }

            Text { text: "Color RGB"; color: Theme.ink; font.pixelSize: 12 }
            RowLayout {
                Layout.fillWidth: true
                spacing: 8
                Repeater {
                    model: ["#1DB954", "#FFFFFF", "#4285F4", "#A855F7", "#FF365D", "#FF9800", "#50E9EF", "#000000"]
                    delegate: Rectangle {
                        required property string modelData
                        Layout.preferredWidth: 28
                        Layout.preferredHeight: 28
                        radius: 4
                        color: modelData
                        border.width: hexField.text.toUpperCase() === modelData ? 3 : 1
                        border.color: hexField.text.toUpperCase() === modelData ? "#E6EAEC" : "#566169"
                        MouseArea { anchors.fill: parent; onClicked: hexField.text = modelData }
                    }
                }
                Item { Layout.fillWidth: true }
                TextField {
                    id: hexField
                    objectName: "shortcutColour"
                    Layout.preferredWidth: 110
                    maximumLength: 7
                    placeholderText: "#RRGGBB"
                }
            }

            RowLayout {
                Layout.fillWidth: true
                spacing: 8
                Button {
                    text: "Guardar"
                    highlighted: true
                    enabled: !!ax310Device && (kind.currentValue !== "desktop" || editor.selectedDesktopId !== "")
                    onClicked: {
                        const result = ax310Device.saveButtonShortcut(editor.selected, nameField.text,
                                                                      kind.currentValue,
                                                                      kind.currentValue === "desktop" ? editor.selectedDesktopId : targetField.text,
                                                                      hexField.text)
                        editor.feedback = result === "" ? "Guardado. El color se aplica al AX310 conectado." : result
                    }
                }
                Button {
                    text: "Probar guardado"
                    enabled: !!ax310Device
                    onClicked: ax310Device.triggerButtonShortcut(editor.selected)
                }
                Item { Layout.fillWidth: true }
                Button { text: "Cerrar"; onClicked: editor.close() }
            }
            Text {
                Layout.fillWidth: true
                text: editor.feedback
                color: Theme.ink
                visible: text.length > 0
                wrapMode: Text.WordWrap
            }
            Text {
                Layout.fillWidth: true
                text: ax310Device ? ax310Device.buttonStatus : ""
                color: Theme.inkDim
                visible: text.length > 0
                wrapMode: Text.WordWrap
            }
        }
    }

    background: Rectangle {
        color: Theme.chassis
        radius: 8
        border.color: "#566169"
    }
}

// SPDX-License-Identifier: GPL-3.0-or-later
pragma ComponentBehavior: Bound

import QtCore
import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Dialogs
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import org.kde.coreaddons as KCoreAddons
import io.github.n4n0gh.obfuskate

Kirigami.ApplicationWindow {
    id: root

    // Set by main.cpp when a file is given on the command line or from Dolphin
    property url initialFile

    property int page: 0
    property bool fitToWindow: true
    property real manualZoom: 1
    // What to do once unsaved changes are saved or discarded
    property var pendingAction: null
    property bool closeConfirmed: false

    readonly property int tool: blurAction.checked ? Document.Blur : Document.Fill

    width: Kirigami.Units.gridUnit * 48
    height: Kirigami.Units.gridUnit * 32
    minimumWidth: Kirigami.Units.gridUnit * 20
    minimumHeight: Kirigami.Units.gridUnit * 16
    title: doc.loaded ? doc.fileName : ""

    Settings {
        property alias width: root.width
        property alias height: root.height
    }

    // Runs `action` now, or after asking what to do with unsaved changes
    function guard(action: var): void {
        if (doc.modified) {
            pendingAction = action;
            unsavedDialog.open();
        } else {
            action();
        }
    }

    function openFile(url: url): void {
        guard(() => doc.open(url));
    }

    function goToPage(index: int): void {
        page = Math.max(0, Math.min(index, doc.pageCount - 1));
    }

    function setZoom(value: real): void {
        manualZoom = Math.max(0.05, Math.min(value, 16));
        fitToWindow = false;
    }

    Component.onCompleted: {
        if (initialFile.toString() !== "") {
            doc.open(initialFile);
        }
    }

    onClosing: close => {
        if (doc.modified && !closeConfirmed) {
            close.accepted = false;
            guard(() => {
                closeConfirmed = true;
                root.close();
            });
        }
    }

    Document {
        id: doc

        onContentChanged: {
            root.page = 0;
            root.fitToWindow = true;
            errorMessage.visible = false;
        }
        // Undo and redo may change a page that is not on screen: show it
        onPageEdited: index => root.page = index
        onFailed: message => {
            root.pendingAction = null;
            errorMessage.text = message;
            errorMessage.visible = true;
        }
        onSaved: fileName => {
            errorMessage.visible = false;
            root.showPassiveNotification(i18nc("@info:status %1 is a file name", "Saved as %1", fileName));
            if (root.pendingAction) {
                const action = root.pendingAction;
                root.pendingAction = null;
                action();
            }
        }
    }

    QQC2.ActionGroup {
        id: toolGroup
    }

    FileDialog {
        id: openDialog
        title: i18nc("@title:window", "Open File")
        nameFilters: [
            i18nc("File type filter", "Images and PDF documents (%1)", "*.png *.jpg *.jpeg *.webp *.bmp *.gif *.tif *.tiff *.avif *.heic *.heif *.jxl *.svg *.pdf"),
            i18nc("File type filter", "All files (*)")
        ]
        onAccepted: doc.open(selectedFile)
    }

    FileDialog {
        id: saveDialog
        title: i18nc("@title:window", "Save File")
        fileMode: FileDialog.SaveFile
        nameFilters: doc.isPdf ? [
            i18nc("File type filter", "PDF document, all pages (*.pdf)"),
            i18nc("File type filter", "Image of the current page (*.png *.jpg *.jpeg *.webp)")
        ] : [
            i18nc("File type filter", "Images (*.png *.jpg *.jpeg *.webp *.bmp *.tif *.tiff)"),
            i18nc("File type filter", "PDF document (*.pdf)")
        ]
        onAccepted: root.saveTo(selectedFile)
        onRejected: root.pendingAction = null
    }

    function saveAs(): void {
        saveDialog.selectedFile = doc.suggestedSaveUrl();
        saveDialog.open();
    }

    // A PDF document can be saved with or without its text; that is asked
    // where the text can be read at all
    function saveTo(url: url): void {
        if (doc.savesAsPdf(url) && doc.textRecognitionAvailable()) {
            pdfKindDialog.target = url;
            pdfKindDialog.open();
        } else {
            doc.save(url, root.page, false);
        }
    }

    Kirigami.PromptDialog {
        id: pdfKindDialog

        property url target

        title: i18nc("@title:window", "Save PDF Document")
        subtitle: i18nc("@info %1 is a file name", "“%1” can be saved as pictures of its pages alone, in which nothing can be searched for or selected, or with the text that is still visible added to it. Nothing is read from under a bar or a blurred area. Reading the text takes a moment for every page.", doc.fileName)
        standardButtons: Kirigami.Dialog.Cancel
        customFooterActions: [
            Kirigami.Action {
                text: i18nc("@action:button Saves a PDF document made of pictures of the pages only", "Save as Pictures")
                icon.name: "viewimage"
                onTriggered: {
                    pdfKindDialog.close();
                    doc.save(pdfKindDialog.target, root.page, false);
                }
            },
            Kirigami.Action {
                text: i18nc("@action:button Saves a PDF document whose text can be searched and selected", "Save with Text")
                icon.name: "edit-select-text"
                onTriggered: {
                    pdfKindDialog.close();
                    doc.save(pdfKindDialog.target, root.page, true);
                }
            }
        ]
        onRejected: root.pendingAction = null
    }

    // What the opened file says about itself. Nothing of it is written into
    // the copy unless it is switched on here. The dialog works on a draft
    // that reaches the document when it is confirmed.
    Kirigami.Dialog {
        id: metadataDialog

        function setAll(kept: bool): void {
            for (let i = 0; i < metadataDraft.count; ++i) {
                // An entry without a value has nothing that could be kept
                metadataDraft.setProperty(i, "kept", kept && metadataDraft.get(i).value !== "");
            }
        }

        title: i18nc("@title:window", "Metadata")
        preferredWidth: Kirigami.Units.gridUnit * 36
        preferredHeight: Kirigami.Units.gridUnit * 30
        standardButtons: Kirigami.Dialog.Ok | Kirigami.Dialog.Cancel

        onAboutToShow: {
            metadataDraft.clear();
            for (const entry of doc.metadata) {
                metadataDraft.append(entry);
            }
            metadataList.positionViewAtBeginning();
        }
        onAccepted: {
            const entries = [];
            for (let i = 0; i < metadataDraft.count; ++i) {
                const entry = metadataDraft.get(i);
                entries.push({ kept: entry.kept, value: entry.value });
            }
            doc.setMetadata(entries);
        }

        ListView {
            id: metadataList

            implicitWidth: Kirigami.Units.gridUnit * 36
            implicitHeight: Kirigami.Units.gridUnit * 24
            clip: true
            model: ListModel {
                id: metadataDraft
            }

            header: ColumnLayout {
                width: metadataList.width
                spacing: 0

                QQC2.Label {
                    Layout.fillWidth: true
                    Layout.margins: Kirigami.Units.largeSpacing
                    wrapMode: Text.WordWrap
                    text: doc.isPdf
                        ? i18nc("@info %1 is a file name", "This is what “%1” says about itself. None of it is written into the censored copy, except for the entries that are switched on here; their text can be changed first. The entries are written when the copy is saved as a PDF document.", doc.fileName)
                        : i18nc("@info %1 is a file name", "This is what “%1” says about itself. None of it is written into the censored copy, except for the entries that are switched on here; their text can be changed first. The entries are written when the copy is saved as a PNG, JPEG, WebP or TIFF picture.", doc.fileName)
                }
                RowLayout {
                    Layout.leftMargin: Kirigami.Units.largeSpacing
                    Layout.rightMargin: Kirigami.Units.largeSpacing
                    Layout.bottomMargin: Kirigami.Units.smallSpacing
                    spacing: Kirigami.Units.smallSpacing

                    QQC2.Button {
                        text: i18nc("@action:button Marks every entry of the metadata to be written into the saved file", "Keep All")
                        icon.name: "edit-select-all"
                        onClicked: metadataDialog.setAll(true)
                    }
                    QQC2.Button {
                        text: i18nc("@action:button Marks no entry of the metadata to be written into the saved file", "Remove All")
                        icon.name: "edit-clear-all"
                        onClicked: metadataDialog.setAll(false)
                    }
                }
            }

            section.property: "group"
            section.delegate: Kirigami.ListSectionHeader {
                required property string section
                width: metadataList.width
                text: section
            }

            delegate: RowLayout {
                id: metadataEntry

                required property int index
                required property string label
                required property string value
                required property bool editable
                required property bool kept

                width: metadataList.width
                spacing: Kirigami.Units.smallSpacing

                QQC2.CheckBox {
                    Layout.preferredWidth: Kirigami.Units.gridUnit * 13
                    Layout.leftMargin: Kirigami.Units.largeSpacing
                    text: metadataEntry.label
                    checked: metadataEntry.kept
                    // An entry the file does not have is kept by filling it in
                    enabled: metadataEntry.value !== ""
                    onToggled: metadataDraft.setProperty(metadataEntry.index, "kept", checked)
                    QQC2.ToolTip.text: i18nc("@info:tooltip", "Write this entry into the saved file")
                    QQC2.ToolTip.visible: hovered
                    QQC2.ToolTip.delay: Kirigami.Units.toolTipDelay
                }
                QQC2.TextField {
                    Layout.fillWidth: true
                    Layout.rightMargin: Kirigami.Units.largeSpacing
                    visible: metadataEntry.editable
                    text: metadataEntry.value
                    Accessible.name: metadataEntry.label
                    onTextEdited: {
                        metadataDraft.setProperty(metadataEntry.index, "value", text);
                        metadataDraft.setProperty(metadataEntry.index, "kept", text !== "");
                    }
                }
                // What cannot be changed as text, such as an exposure time, is kept as it is or not at all
                QQC2.Label {
                    Layout.fillWidth: true
                    Layout.rightMargin: Kirigami.Units.largeSpacing
                    visible: !metadataEntry.editable
                    text: metadataEntry.value
                    elide: Text.ElideRight
                    opacity: metadataEntry.kept ? 1 : 0.7
                }
            }
        }
    }

    Kirigami.PromptDialog {
        id: unsavedDialog
        title: i18nc("@title:window", "Save Changes")
        subtitle: i18nc("@info %1 is a file name", "The censored copy of “%1” has not been saved. Without saving, the changes made to it are lost.", doc.fileName)
        dialogType: Kirigami.PromptDialog.Warning
        standardButtons: Kirigami.Dialog.Cancel
        customFooterActions: [
            Kirigami.Action {
                text: i18nc("@action:button", "Discard")
                icon.name: "edit-delete-remove"
                onTriggered: {
                    unsavedDialog.close();
                    const action = root.pendingAction;
                    root.pendingAction = null;
                    if (action) {
                        action();
                    }
                }
            },
            Kirigami.Action {
                text: i18nc("@action:button", "Save As…")
                icon.name: "document-save-as"
                onTriggered: {
                    // Keeps pendingAction: it runs when the document reports it was saved
                    unsavedDialog.close();
                    root.saveAs();
                }
            }
        ]
        onRejected: root.pendingAction = null
    }

    Component {
        id: aboutPage
        Kirigami.AboutPage {
            aboutData: KCoreAddons.AboutData
        }
    }

    // Shared by the page header, the footer bar, and the empty state

    Kirigami.Action {
        id: openAction
        text: i18nc("@action:button", "Open…")
        icon.name: "document-open"
        shortcut: StandardKey.Open
        enabled: !doc.busy
        onTriggered: root.guard(() => openDialog.open())
    }
    Kirigami.Action {
        id: saveAsAction
        text: i18nc("@action:button", "Save As…")
        icon.name: "document-save-as"
        tooltip: i18nc("@info:tooltip", "Save a censored copy; the original file is not changed")
        shortcut: StandardKey.Save
        enabled: doc.loaded && !doc.busy
        displayHint: Kirigami.DisplayHint.KeepVisible
        onTriggered: root.saveAs()
    }
    Kirigami.Action {
        id: cancelSaveAction
        text: i18nc("@action:button Stops saving the file", "Cancel")
        icon.name: "dialog-cancel"
        shortcut: StandardKey.Cancel
        enabled: doc.saving && doc.busy
        onTriggered: {
            // Whatever was waiting for the file to be saved does not happen either
            root.pendingAction = null;
            doc.cancelSave();
        }
    }
    Kirigami.Action {
        id: copyAction
        text: i18nc("@action:button", "Copy")
        icon.name: "edit-copy"
        tooltip: i18nc("@info:tooltip", "Copy the censored image to the clipboard")
        shortcut: StandardKey.Copy
        enabled: doc.loaded && !doc.busy
        onTriggered: {
            doc.copyToClipboard(root.page);
            root.showPassiveNotification(i18nc("@info:status", "Copied to clipboard"));
        }
    }
    Kirigami.Action {
        id: historySeparator
        separator: true
    }
    Kirigami.Action {
        id: undoAction
        text: i18nc("@action:button", "Undo")
        icon.name: "edit-undo"
        shortcut: StandardKey.Undo
        enabled: doc.canUndo && !doc.busy
        onTriggered: doc.undo()
    }
    Kirigami.Action {
        id: redoAction
        text: i18nc("@action:button", "Redo")
        icon.name: "edit-redo"
        shortcut: StandardKey.Redo
        enabled: doc.canRedo && !doc.busy
        onTriggered: doc.redo()
    }
    Kirigami.Action {
        id: previousPageAction
        text: i18nc("@action:button", "Previous Page")
        icon.name: "go-previous"
        shortcut: StandardKey.MoveToPreviousPage
        enabled: root.page > 0
        onTriggered: root.goToPage(root.page - 1)
    }
    Kirigami.Action {
        id: nextPageAction
        text: i18nc("@action:button", "Next Page")
        icon.name: "go-next"
        shortcut: StandardKey.MoveToNextPage
        enabled: root.page < doc.pageCount - 1
        onTriggered: root.goToPage(root.page + 1)
    }
    Kirigami.Action {
        id: zoomOutAction
        text: i18nc("@action:button", "Zoom Out")
        icon.name: "zoom-out"
        shortcut: StandardKey.ZoomOut
        enabled: doc.loaded
        onTriggered: root.setZoom(viewport.zoom / 1.25)
    }
    Kirigami.Action {
        id: zoomInAction
        text: i18nc("@action:button", "Zoom In")
        icon.name: "zoom-in"
        shortcut: StandardKey.ZoomIn
        enabled: doc.loaded
        onTriggered: root.setZoom(viewport.zoom * 1.25)
    }
    Kirigami.Action {
        id: fitAction
        text: i18nc("@action:button", "Fit to Window")
        icon.name: "zoom-fit-best"
        shortcut: "Ctrl+9"
        enabled: doc.loaded
        checkable: true
        checked: root.fitToWindow
        onTriggered: root.fitToWindow = true
    }
    Kirigami.Action {
        id: actualSizeAction
        text: i18nc("@action:button", "Actual Size")
        icon.name: "zoom-original"
        shortcut: "Ctrl+0"
        enabled: doc.loaded
        onTriggered: root.setZoom(1)
    }

    component BarButton: QQC2.ToolButton {
        display: QQC2.AbstractButton.IconOnly
        QQC2.ToolTip.text: text
        QQC2.ToolTip.visible: hovered || (pressed && Kirigami.Settings.tabletMode)
        QQC2.ToolTip.delay: Kirigami.Units.toolTipDelay
    }

    pageStack.initialPage: Kirigami.Page {
        id: mainPage

        // The file name is in the window title bar. File and history commands take
        // its place at the leading end; the censoring tools sit at the trailing end.
        titleDelegate: Kirigami.ActionToolBar {
            Layout.fillWidth: true
            actions: [openAction, saveAsAction, copyAction, historySeparator, undoAction, redoAction]
        }
        padding: 0

        actions: [
            Kirigami.Action {
                id: fillAction
                text: i18nc("@action:button Tool that covers an area with a solid black bar", "Black Bar")
                icon.name: "draw-rectangle"
                tooltip: i18nc("@info:tooltip", "Drag over the image to cover an area with solid black")
                shortcut: "Ctrl+1"
                checkable: true
                checked: true
                enabled: doc.loaded
                displayHint: Kirigami.DisplayHint.KeepVisible
                QQC2.ActionGroup.group: toolGroup
            },
            Kirigami.Action {
                id: blurAction
                text: i18nc("@action:button Tool that blurs an area", "Blur")
                icon.name: "blurimage"
                tooltip: i18nc("@info:tooltip", "Drag over the image to blur an area beyond recognition")
                shortcut: "Ctrl+2"
                checkable: true
                enabled: doc.loaded
                displayHint: Kirigami.DisplayHint.KeepVisible
                QQC2.ActionGroup.group: toolGroup
            },
            Kirigami.Action {
                text: i18nc("@action:button", "Paste")
                icon.name: "edit-paste"
                tooltip: i18nc("@info:tooltip", "Open the image that is on the clipboard")
                shortcut: StandardKey.Paste
                enabled: !doc.busy
                displayHint: Kirigami.DisplayHint.AlwaysHide
                onTriggered: root.guard(() => doc.openClipboard())
            },
            Kirigami.Action {
                id: metadataAction
                text: i18nc("@action:button", "Metadata…")
                icon.name: "documentinfo"
                tooltip: i18nc("@info:tooltip", "Choose what the saved file says about itself")
                enabled: doc.loaded && !doc.busy
                displayHint: Kirigami.DisplayHint.AlwaysHide
                onTriggered: metadataDialog.open()
            },
            Kirigami.Action {
                text: i18nc("@action:button", "About Obfuskate")
                icon.name: "help-about"
                displayHint: Kirigami.DisplayHint.AlwaysHide
                onTriggered: root.pageStack.pushDialogLayer(aboutPage)
            }
        ]

        header: Kirigami.InlineMessage {
            id: errorMessage
            type: Kirigami.MessageType.Error
            position: Kirigami.InlineMessage.Position.Header
            showCloseButton: true
        }

        // The image, under the theme's view colours like any other content area
        Rectangle {
            anchors.fill: parent
            Kirigami.Theme.colorSet: Kirigami.Theme.View
            Kirigami.Theme.inherit: false
            color: Kirigami.Theme.alternateBackgroundColor
        }

        Item {
            id: viewport

            readonly property size imageSize: view.imageSize
            readonly property real fitZoom: imageSize.width > 0 && imageSize.height > 0
                ? Math.min(1, (width - 2 * margin) / imageSize.width, (height - 2 * margin) / imageSize.height)
                : 1
            readonly property real zoom: root.fitToWindow ? Math.max(0.01, fitZoom) : root.manualZoom
            readonly property real margin: Kirigami.Units.largeSpacing
            readonly property real contentWidth: imageSize.width * zoom
            readonly property real contentHeight: imageSize.height * zoom
            readonly property real maxScrollX: Math.max(0, contentWidth - width)
            readonly property real maxScrollY: Math.max(0, contentHeight - height)
            // Small images sit in the middle; large ones start at the top-left corner
            readonly property real originX: Math.max(0, (width - contentWidth) / 2) - scrollX
            readonly property real originY: Math.max(0, (height - contentHeight) / 2) - scrollY
            property real scrollX: 0
            property real scrollY: 0

            function scrollTo(x: real, y: real): void {
                scrollX = Math.max(0, Math.min(x, maxScrollX));
                scrollY = Math.max(0, Math.min(y, maxScrollY));
            }
            function toImage(x: real, y: real): point {
                return Qt.point((x - originX) / zoom, (y - originY) / zoom);
            }
            // Zooms while keeping the image point under (x, y) in place
            function zoomAround(factor: real, x: real, y: real): void {
                const anchor = toImage(x, y);
                root.setZoom(zoom * factor);
                scrollTo(anchor.x * zoom - x + Math.max(0, (width - contentWidth) / 2),
                         anchor.y * zoom - y + Math.max(0, (height - contentHeight) / 2));
            }

            anchors.fill: parent
            visible: doc.loaded && !doc.busy
            clip: true

            onMaxScrollXChanged: scrollTo(scrollX, scrollY)
            onMaxScrollYChanged: scrollTo(scrollX, scrollY)

            PageView {
                id: view
                anchors.fill: parent
                document: doc
                page: root.page
                zoom: viewport.zoom
                origin: Qt.point(viewport.originX, viewport.originY)
            }

            MouseArea {
                id: drawArea

                property point start
                property point end
                property bool drawing: false

                anchors.fill: parent
                acceptedButtons: Qt.LeftButton
                cursorShape: Qt.CrossCursor
                preventStealing: true

                Accessible.role: Accessible.Graphic
                Accessible.name: i18nc("@info accessible name of the editing area", "Image, drag to censor an area")

                onPressed: mouse => {
                    start = Qt.point(mouse.x, mouse.y);
                    end = start;
                    drawing = true;
                }
                onPositionChanged: mouse => end = Qt.point(mouse.x, mouse.y)
                onCanceled: drawing = false
                onReleased: {
                    if (!drawing) {
                        return;
                    }
                    drawing = false;
                    const a = viewport.toImage(start.x, start.y);
                    const b = viewport.toImage(end.x, end.y);
                    doc.addOperation(root.page, Qt.rect(Math.min(a.x, b.x), Math.min(a.y, b.y), Math.abs(a.x - b.x), Math.abs(a.y - b.y)), root.tool);
                }
                onWheel: wheel => {
                    const dx = wheel.pixelDelta.x !== 0 ? wheel.pixelDelta.x : wheel.angleDelta.x / 2;
                    const dy = wheel.pixelDelta.y !== 0 ? wheel.pixelDelta.y : wheel.angleDelta.y / 2;
                    if (wheel.modifiers & Qt.ControlModifier) {
                        viewport.zoomAround(Math.pow(1.25, wheel.angleDelta.y / 120), wheel.x, wheel.y);
                    } else if (wheel.modifiers & Qt.ShiftModifier) {
                        viewport.scrollTo(viewport.scrollX - dy, viewport.scrollY - dx);
                    } else {
                        viewport.scrollTo(viewport.scrollX - dx, viewport.scrollY - dy);
                    }
                }
            }

            Shortcut {
                sequences: [StandardKey.Cancel]
                enabled: drawArea.drawing
                onActivated: drawArea.drawing = false
            }

            // Outline of the area being dragged
            Rectangle {
                visible: drawArea.drawing
                x: Math.min(drawArea.start.x, drawArea.end.x)
                y: Math.min(drawArea.start.y, drawArea.end.y)
                width: Math.abs(drawArea.start.x - drawArea.end.x)
                height: Math.abs(drawArea.start.y - drawArea.end.y)
                color: Qt.alpha(Kirigami.Theme.highlightColor, 0.3)
                border.color: Kirigami.Theme.highlightColor
                border.width: 1
            }

            QQC2.ScrollBar {
                anchors {
                    top: parent.top
                    bottom: parent.bottom
                    right: parent.right
                }
                orientation: Qt.Vertical
                policy: viewport.maxScrollY > 0 ? QQC2.ScrollBar.AlwaysOn : QQC2.ScrollBar.AlwaysOff
                size: viewport.height / Math.max(1, viewport.contentHeight)
                position: viewport.scrollY / Math.max(1, viewport.contentHeight)
                onPositionChanged: {
                    if (pressed) {
                        viewport.scrollTo(viewport.scrollX, position * viewport.contentHeight);
                    }
                }
            }
            QQC2.ScrollBar {
                anchors {
                    left: parent.left
                    right: parent.right
                    bottom: parent.bottom
                }
                orientation: Qt.Horizontal
                policy: viewport.maxScrollX > 0 ? QQC2.ScrollBar.AlwaysOn : QQC2.ScrollBar.AlwaysOff
                size: viewport.width / Math.max(1, viewport.contentWidth)
                position: viewport.scrollX / Math.max(1, viewport.contentWidth)
                onPositionChanged: {
                    if (pressed) {
                        viewport.scrollTo(position * viewport.contentWidth, viewport.scrollY);
                    }
                }
            }
        }

        Kirigami.PlaceholderMessage {
            anchors.centerIn: parent
            width: parent.width - Kirigami.Units.gridUnit * 4
            visible: !doc.loaded && !doc.busy
            icon.name: "document-edit-encrypt"
            text: i18nc("@info:placeholder", "Open an image or PDF document to censor")
            explanation: i18nc("@info:placeholder", "Drop a file here or paste a screenshot, then drag over the private details to hide them")
            helpfulAction: openAction
        }

        Kirigami.LoadingPlaceholder {
            anchors.centerIn: parent
            width: parent.width - Kirigami.Units.gridUnit * 4
            visible: doc.busy
            text: doc.busyText
            determinate: doc.busyTotal > 0
            explanation: doc.busyTotal > 0 ? i18nc("@info:progress pages finished of all pages", "Page %1 of %2", doc.busyDone, doc.busyTotal) : ""
            progressBar.value: doc.busyTotal > 0 ? doc.busyDone / doc.busyTotal * 100 : 0

            // Reading the text of a long document takes a while; opening one cannot be stopped
            QQC2.Button {
                Layout.alignment: Qt.AlignHCenter
                Layout.topMargin: Kirigami.Units.largeSpacing
                action: cancelSaveAction
                visible: cancelSaveAction.enabled
            }
        }

        DropArea {
            anchors.fill: parent
            keys: ["text/uri-list"]
            onDropped: drop => {
                if (drop.hasUrls && drop.urls.length > 0 && !doc.busy) {
                    drop.accept();
                    root.openFile(drop.urls[0]);
                }
            }
        }

        footer: QQC2.ToolBar {
            position: QQC2.ToolBar.Footer
            visible: doc.loaded && !doc.busy

            contentItem: RowLayout {
                spacing: Kirigami.Units.mediumSpacing

                BarButton {
                    action: previousPageAction
                    visible: doc.pageCount > 1
                }
                QQC2.Label {
                    visible: doc.pageCount > 1
                    text: i18nc("@info:status current page of all pages", "Page %1 of %2", root.page + 1, doc.pageCount)
                }
                BarButton {
                    action: nextPageAction
                    visible: doc.pageCount > 1
                }

                Item {
                    Layout.fillWidth: true
                }

                BarButton {
                    action: fitAction
                }
                BarButton {
                    action: actualSizeAction
                }
                BarButton {
                    action: zoomOutAction
                }
                QQC2.Label {
                    // Wide enough for the largest value, so the buttons do not shift
                    Layout.minimumWidth: zoomMetrics.advanceWidth
                    horizontalAlignment: Text.AlignHCenter
                    text: i18nc("@info:status zoom level in percent", "%1%", Math.round(viewport.zoom * 100))
                    Accessible.name: i18nc("@info accessible", "Zoom %1%", Math.round(viewport.zoom * 100))

                    TextMetrics {
                        id: zoomMetrics
                        text: i18nc("@info:status zoom level in percent", "%1%", 1600)
                    }
                }
                BarButton {
                    action: zoomInAction
                }
            }
        }
    }
}

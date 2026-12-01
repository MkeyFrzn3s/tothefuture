import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts
import ToTheFuture 1.0

ApplicationWindow {
    id: win
    width: 600
    height: 1060
    minimumWidth: 420
    minimumHeight: 680
    visible: true
    title: qsTr("To the Future")
    color: "#0b0c10"

    Material.theme: Material.Dark
    Material.accent: theme.accent
    Material.roundedScale: theme.radius

    onActiveChanged: backend.setWindowActive(win.active)
    onVisibilityChanged: function(vis) {
        if (vis === Window.Hidden || vis === Window.Minimized)
            backend.setWindowActive(false)
    }

    property bool helpVisible: false
    property bool audioVisible: false
    property bool quitConfirmVisible: false
    readonly property bool typingInitials: backend.gameState === "initials"

    function formatNumber(n) {
        // Read translator.language so bindings re-evaluate on live language switch.
        void translator.language
        return Math.round(n).toLocaleString(Qt.locale(), "f", 0)
    }

    function toggleFullscreen() {
        if (win.visibility === Window.FullScreen)
            win.showNormal()
        else
            win.showFullScreen()
    }

    function requestQuit() {
        if (backend.gameActive && !quitConfirmVisible) {
            if (backend.gameState === "playing")
                backend.togglePause()
            quitConfirmVisible = true
        } else {
            Qt.quit()
        }
    }

    Shortcut {
        sequence: "?"
        context: Qt.ApplicationShortcut
        enabled: !win.typingInitials
        onActivated: {
            win.audioVisible = false
            win.helpVisible = !win.helpVisible
        }
    }
    Shortcut {
        sequence: "Q"
        context: Qt.ApplicationShortcut
        enabled: !win.typingInitials
        onActivated: win.requestQuit()
    }
    Shortcut {
        sequence: "P"
        context: Qt.ApplicationShortcut
        enabled: !win.typingInitials && backend.gameActive
        onActivated: backend.togglePause()
    }
    Shortcut {
        sequence: "Escape"
        context: Qt.ApplicationShortcut
        onActivated: {
            if (win.quitConfirmVisible) {
                win.quitConfirmVisible = false
            } else if (win.helpVisible) {
                win.helpVisible = false
            } else if (win.audioVisible) {
                win.audioVisible = false
            } else if (backend.gameActive) {
                backend.togglePause()
            }
        }
    }
    Shortcut {
        sequence: "F"
        context: Qt.ApplicationShortcut
        enabled: !win.typingInitials
        onActivated: win.toggleFullscreen()
    }
    Shortcut {
        sequence: "F11"
        context: Qt.ApplicationShortcut
        onActivated: win.toggleFullscreen()
    }
    Shortcut {
        sequence: "M"
        context: Qt.ApplicationShortcut
        enabled: !win.typingInitials
        onActivated: backend.toggleMusicMute()
    }
    Shortcut {
        sequence: "N"
        context: Qt.ApplicationShortcut
        enabled: !win.typingInitials
        onActivated: backend.toggleSfxMute()
    }
    Shortcut {
        sequence: "A"
        context: Qt.ApplicationShortcut
        enabled: !win.typingInitials
        onActivated: {
            win.helpVisible = false
            win.audioVisible = !win.audioVisible
        }
    }
    Shortcut {
        sequence: "R"
        context: Qt.ApplicationShortcut
        enabled: !win.typingInitials
        onActivated: backend.toggleRumble()
    }

    // Right-to-left languages mirror the UI chrome; the pinball table stays physically left-to-right.
    Item {
        id: root
        anchors.fill: parent
        focus: !win.typingInitials
        LayoutMirroring.enabled: Qt.application.layoutDirection === Qt.RightToLeft
        LayoutMirroring.childrenInherit: true

        function isLeftShift(event) {
            return event.key === Qt.Key_Shift && (event.nativeScanCode === 50 || event.nativeScanCode === 42)
        }
        function isRightShift(event) {
            return event.key === Qt.Key_Shift && (event.nativeScanCode === 62 || event.nativeScanCode === 54)
        }

        Keys.onPressed: function(event) {
            if (event.isAutoRepeat || win.typingInitials)
                return

            if (win.quitConfirmVisible || win.helpVisible || win.audioVisible)
                return

            if (event.key === Qt.Key_Space) {
                if (backend.gameState === "attract" || backend.gameState === "gameover") {
                    backend.startGame()
                } else if (backend.gameState === "playing") {
                    backend.setPlungerHeld(true)
                }
                event.accepted = true
            } else if (event.key === Qt.Key_Z || event.key === Qt.Key_Left || isLeftShift(event)) {
                backend.setLeftFlipper(true)
                event.accepted = true
            } else if (event.key === Qt.Key_Slash || event.key === Qt.Key_Right || isRightShift(event)) {
                backend.setRightFlipper(true)
                event.accepted = true
            } else if (event.key === Qt.Key_X) {
                backend.nudgeLeft()
                event.accepted = true
            } else if (event.key === Qt.Key_Period) {
                backend.nudgeRight()
                event.accepted = true
            } else if (event.key === Qt.Key_Up) {
                backend.nudgeUp()
                event.accepted = true
            }
        }

        Keys.onReleased: function(event) {
            if (event.isAutoRepeat || win.typingInitials)
                return

            if (event.key === Qt.Key_Space) {
                backend.setPlungerHeld(false)
                event.accepted = true
            } else if (event.key === Qt.Key_Z || event.key === Qt.Key_Left || isLeftShift(event)) {
                backend.setLeftFlipper(false)
                event.accepted = true
            } else if (event.key === Qt.Key_Slash || event.key === Qt.Key_Right || isRightShift(event)) {
                backend.setRightFlipper(false)
                event.accepted = true
            }
        }

        ColumnLayout {
            anchors.fill: parent
            anchors.margins: 8
            spacing: 8

            // Top Dot-Matrix Display (DMD) HUD
            Rectangle {
                Layout.fillWidth: true
                implicitHeight: 96
                color: "#11141c"
                radius: theme.radius
                border.color: Qt.rgba(Qt.color(theme.accent).r, Qt.color(theme.accent).g, Qt.color(theme.accent).b, 0.45)
                border.width: 1

                ColumnLayout {
                    anchors.fill: parent
                    anchors.margins: 10
                    spacing: 4

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 12

                        // Score & High Score
                        ColumnLayout {
                            spacing: 0
                            Label {
                                text: win.formatNumber(backend.score)
                                font.family: "monospace"
                                font.pixelSize: 28
                                font.bold: true
                                color: theme.accent
                            }
                            Label {
                                text: qsTr("HIGH %1").arg(win.formatNumber(backend.highScore))
                                font.family: "monospace"
                                font.pixelSize: 11
                                color: "#8e9bb4"
                            }
                        }

                        Item { Layout.fillWidth: true }

                        // Live badges (Era, Multiplier, Bonus, Ball)
                        RowLayout {
                            spacing: 6

                            Rectangle {
                                radius: Math.min(4, theme.radius)
                                color: "#1c2230"
                                border.color: backend.timeEra === "2085" ? "#38E8FF"
                                            : backend.timeEra === "1955" ? "#FF9500"
                                                                         : theme.accent
                                border.width: 1
                                implicitWidth: eraText.implicitWidth + 12
                                implicitHeight: 22
                                Label {
                                    id: eraText
                                    anchors.centerIn: parent
                                    text: backend.timeEra
                                    font.family: "monospace"
                                    font.pixelSize: 11
                                    font.bold: true
                                    color: backend.timeEra === "2085" ? "#38E8FF"
                                         : backend.timeEra === "1955" ? "#FF9500"
                                                                      : theme.accent
                                }
                            }

                            Rectangle {
                                visible: backend.playfieldMultiplier > 1
                                radius: Math.min(4, theme.radius)
                                color: theme.accent
                                implicitWidth: pfMultText.implicitWidth + 12
                                implicitHeight: 22
                                Label {
                                    id: pfMultText
                                    anchors.centerIn: parent
                                    text: qsTr("%1x TABLE").arg(backend.playfieldMultiplier)
                                    font.family: "monospace"
                                    font.pixelSize: 11
                                    font.bold: true
                                    color: theme.accentForeground
                                }
                            }

                            Rectangle {
                                radius: Math.min(4, theme.radius)
                                color: "#1c2230"
                                border.color: theme.accent
                                border.width: 1
                                implicitWidth: bonusText.implicitWidth + 12
                                implicitHeight: 22
                                Label {
                                    id: bonusText
                                    anchors.centerIn: parent
                                    text: qsTr("%1x BONUS").arg(backend.bonusMultiplier)
                                    font.family: "monospace"
                                    font.pixelSize: 11
                                    font.bold: true
                                    color: "#e5ecf8"
                                }
                            }

                            Rectangle {
                                radius: Math.min(4, theme.radius)
                                color: "#1c2230"
                                implicitWidth: ballText.implicitWidth + 12
                                implicitHeight: 22
                                Label {
                                    id: ballText
                                    anchors.centerIn: parent
                                    text: backend.extraBalls > 0
                                          ? qsTr("BALL %1/%2 (+%3)").arg(backend.ball).arg(backend.maxBalls).arg(backend.extraBalls)
                                          : qsTr("BALL %1/%2").arg(backend.ball).arg(backend.maxBalls)
                                    font.family: "monospace"
                                    font.pixelSize: 11
                                    font.bold: true
                                    color: "#ffffff"
                                }
                            }
                        }

                        // Compact utility buttons
                        RowLayout {
                            spacing: 6
                            Button {
                                id: audioBtn
                                text: "A"
                                implicitWidth: 28
                                implicitHeight: 24
                                leftPadding: 0
                                rightPadding: 0
                                topPadding: 0
                                bottomPadding: 0
                                font.family: "monospace"
                                font.pixelSize: 12
                                font.bold: true
                                contentItem: Text {
                                    text: audioBtn.text
                                    font: audioBtn.font
                                    color: audioBtn.hovered ? theme.accentForeground : "#dbe4f5"
                                    horizontalAlignment: Text.AlignHCenter
                                    verticalAlignment: Text.AlignVCenter
                                }
                                background: Rectangle {
                                    radius: Math.min(4, theme.radius)
                                    color: audioBtn.hovered ? theme.accent : "#1c2230"
                                    border.color: "#38445c"
                                    border.width: 1
                                }
                                onClicked: { win.helpVisible = false; win.audioVisible = !win.audioVisible; root.forceActiveFocus() }
                                ToolTip.visible: hovered
                                ToolTip.text: qsTr("Audio & custom tracks (A)")
                            }
                            Button {
                                id: helpBtn
                                text: "?"
                                implicitWidth: 28
                                implicitHeight: 24
                                leftPadding: 0
                                rightPadding: 0
                                topPadding: 0
                                bottomPadding: 0
                                font.family: "monospace"
                                font.pixelSize: 12
                                font.bold: true
                                contentItem: Text {
                                    text: helpBtn.text
                                    font: helpBtn.font
                                    color: helpBtn.hovered ? theme.accentForeground : "#dbe4f5"
                                    horizontalAlignment: Text.AlignHCenter
                                    verticalAlignment: Text.AlignVCenter
                                }
                                background: Rectangle {
                                    radius: Math.min(4, theme.radius)
                                    color: helpBtn.hovered ? theme.accent : "#1c2230"
                                    border.color: "#38445c"
                                    border.width: 1
                                }
                                onClicked: { win.audioVisible = false; win.helpVisible = !win.helpVisible; root.forceActiveFocus() }
                                ToolTip.visible: hovered
                                ToolTip.text: qsTr("Keyboard shortcuts (?)")
                            }
                        }
                    }

                    // Story Mission Strip
                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 10

                        Label {
                            text: backend.storyLoop > 1
                                  ? qsTr("LOOP %1 • %2").arg(backend.storyLoop).arg(backend.storyTitle)
                                  : backend.storyTitle
                            font.pixelSize: 12
                            font.bold: true
                            color: "#e8eef9"
                        }

                        Label {
                            Layout.fillWidth: true
                            elide: Text.ElideRight
                            text: backend.storyObjective
                            font.pixelSize: 12
                            color: "#9aa7c0"
                        }

                        Label {
                            text: qsTr("%1 MPH").arg(backend.speedMph)
                            font.family: "monospace"
                            font.pixelSize: 12
                            font.bold: true
                            color: backend.speedMph >= 88 ? "#FF9500" : theme.accent
                        }
                    }
                }
            }

            // Main Vertical Pinball Table
            Item {
                Layout.fillWidth: true
                Layout.fillHeight: true
                LayoutMirroring.enabled: false

                PlayfieldItem {
                    id: playfield
                    anchors.fill: parent
                    gameBackend: backend
                    accent: theme.accent
                    cornerRadius: theme.radius
                }

                // Non-blocking DMD Callout Banner during active play
                Rectangle {
                    visible: backend.bannerVisible && backend.gameState === "playing"
                    anchors.horizontalCenter: parent.horizontalCenter
                    anchors.top: parent.top
                    anchors.topMargin: 18
                    width: Math.min(parent.width - 36, Math.max(240, bannerCol.implicitWidth + 32))
                    height: bannerCol.implicitHeight + 18
                    radius: theme.radius
                    color: "#e611141c"
                    border.color: backend.tilted ? "#FF3B30" : theme.accent
                    border.width: 2

                    ColumnLayout {
                        id: bannerCol
                        anchors.centerIn: parent
                        spacing: 2
                        Label {
                            Layout.alignment: Qt.AlignHCenter
                            text: backend.bannerTitle
                            font.family: "monospace"
                            font.pixelSize: 15
                            font.bold: true
                            color: backend.tilted ? "#FF3B30" : theme.accent
                        }
                        Label {
                            Layout.alignment: Qt.AlignHCenter
                            visible: backend.bannerSubtitle.length > 0
                            text: backend.bannerSubtitle
                            font.pixelSize: 12
                            color: "#e5ecf8"
                        }
                    }
                }

                // Plunger launch hint pill when ball waits in shooter lane
                Rectangle {
                    visible: backend.gameState === "playing" && backend.ballInPlunger
                    anchors.horizontalCenter: parent.horizontalCenter
                    anchors.bottom: parent.bottom
                    anchors.bottomMargin: 16
                    width: launchHint.implicitWidth + 24
                    height: 30
                    radius: Math.min(4, theme.radius)
                    color: "#dd0f131b"
                    border.color: theme.accent
                    border.width: 1

                    Label {
                        id: launchHint
                        anchors.centerIn: parent
                        text: qsTr("Hold Space to pull plunger, release to launch")
                        font.pixelSize: 12
                        font.bold: true
                        color: theme.accent
                    }
                }

                // Attract / Title & Game Over Overlay
                Rectangle {
                    visible: backend.gameState === "attract" || backend.gameState === "gameover"
                    anchors.fill: parent
                    color: "#c8090b10"
                    radius: theme.radius

                    Rectangle {
                        anchors.centerIn: parent
                        width: Math.min(parent.width - 36, 420)
                        height: Math.min(parent.height - 36, titleCol.implicitHeight + 44)
                        color: "#141824"
                        radius: theme.radius
                        border.color: theme.accent
                        border.width: 2

                        ColumnLayout {
                            id: titleCol
                            anchors.fill: parent
                            anchors.margins: 20
                            spacing: 10

                            // Realistic Backglass Cover Artwork
                            Rectangle {
                                Layout.fillWidth: true
                                implicitHeight: 175
                                color: "#0a0c12"
                                radius: Math.min(4, theme.radius)
                                border.color: theme.accent
                                border.width: 1
                                clip: true

                                Image {
                                    anchors.fill: parent
                                    source: "qrc:/art/backglass.jpg"
                                    fillMode: Image.PreserveAspectCrop
                                    smooth: true
                                }
                            }

                            Label {
                                Layout.alignment: Qt.AlignHCenter
                                text: backend.gameState === "gameover" ? qsTr("GAME OVER") : qsTr("TO THE FUTURE")
                                font.family: "monospace"
                                font.pixelSize: 26
                                font.bold: true
                                color: theme.accent
                            }

                            Label {
                                Layout.alignment: Qt.AlignHCenter
                                Layout.fillWidth: true
                                horizontalAlignment: Text.AlignHCenter
                                wrapMode: Text.WordWrap
                                text: backend.gameState === "gameover"
                                      ? qsTr("Final Score: %1 • Loop %2").arg(win.formatNumber(backend.score)).arg(backend.storyLoop)
                                      : qsTr("Cybertruck Pinball • Reach 88 MPH & unleash 1.21 GW Clock Tower Multiball")
                                font.pixelSize: 13
                                color: "#c5d0e6"
                            }

                            Button {
                                id: startBtn
                                Layout.alignment: Qt.AlignHCenter
                                Layout.fillWidth: true
                                implicitHeight: 42
                                text: backend.gameState === "gameover"
                                      ? qsTr("Play Again (Space)")
                                      : qsTr("Start Game (Space)")
                                font.bold: true
                                font.pixelSize: 14
                                contentItem: Text {
                                    text: startBtn.text
                                    font: startBtn.font
                                    color: theme.accentForeground
                                    horizontalAlignment: Text.AlignHCenter
                                    verticalAlignment: Text.AlignVCenter
                                }
                                background: Rectangle {
                                    radius: theme.radius
                                    color: startBtn.down ? Qt.darker(theme.accent, 1.15) : theme.accent
                                }
                                onClicked: { backend.startGame(); root.forceActiveFocus() }
                            }

                            // Top High Scores Table
                            Rectangle {
                                Layout.fillWidth: true
                                implicitHeight: scoresCol.implicitHeight + 18
                                color: "#0d1018"
                                radius: Math.min(4, theme.radius)
                                border.color: "#2a3346"

                                ColumnLayout {
                                    id: scoresCol
                                    anchors.fill: parent
                                    anchors.margins: 10
                                    spacing: 4

                                    Label {
                                        Layout.alignment: Qt.AlignHCenter
                                        text: qsTr("HIGH SCORES")
                                        font.family: "monospace"
                                        font.pixelSize: 12
                                        font.bold: true
                                        color: theme.accent
                                    }

                                    Repeater {
                                        model: backend.highScores
                                        delegate: RowLayout {
                                            Layout.fillWidth: true
                                            visible: index < 7
                                            Label {
                                                text: "#" + modelData.rank
                                                font.family: "monospace"
                                                font.pixelSize: 12
                                                color: "#6d7b92"
                                                Layout.preferredWidth: 26
                                            }
                                            Label {
                                                text: modelData.initials
                                                font.family: "monospace"
                                                font.pixelSize: 13
                                                font.bold: true
                                                color: index === 0 ? theme.accent : "#e5ecf8"
                                                Layout.preferredWidth: 44
                                            }
                                            Label {
                                                text: qsTr("L%1").arg(modelData.loop)
                                                font.family: "monospace"
                                                font.pixelSize: 11
                                                color: "#7f8fa8"
                                            }
                                            Item { Layout.fillWidth: true }
                                            Label {
                                                text: win.formatNumber(modelData.score)
                                                font.family: "monospace"
                                                font.pixelSize: 13
                                                font.bold: index === 0
                                                color: index === 0 ? theme.accent : "#cfd9e8"
                                            }
                                        }
                                    }
                                }
                            }

                            Label {
                                Layout.alignment: Qt.AlignHCenter
                                Layout.fillWidth: true
                                horizontalAlignment: Text.AlignHCenter
                                wrapMode: Text.WordWrap
                                text: qsTr("Z / L-Shift: Left  •  / / R-Shift: Right + Upper  •  Space: Plunger  •  F: Fullscreen  •  ?: Help")
                                font.pixelSize: 11
                                color: "#8e9bb4"
                            }
                        }
                    }
                }

                // High Score Initials Entry Overlay
                Rectangle {
                    visible: win.typingInitials
                    anchors.fill: parent
                    color: "#d4090b10"
                    radius: theme.radius

                    onVisibleChanged: {
                        if (visible) {
                            initialsField.text = ""
                            initialsField.forceActiveFocus()
                        } else {
                            root.forceActiveFocus()
                        }
                    }

                    Rectangle {
                        anchors.centerIn: parent
                        width: Math.min(parent.width - 40, 360)
                        height: initialsCol.implicitHeight + 40
                        color: "#141824"
                        radius: theme.radius
                        border.color: theme.accent
                        border.width: 2

                        ColumnLayout {
                            id: initialsCol
                            anchors.fill: parent
                            anchors.margins: 20
                            spacing: 12

                            Label {
                                Layout.alignment: Qt.AlignHCenter
                                text: qsTr("NEW HIGH SCORE!")
                                font.family: "monospace"
                                font.pixelSize: 22
                                font.bold: true
                                color: theme.accent
                            }

                            Label {
                                Layout.alignment: Qt.AlignHCenter
                                text: win.formatNumber(backend.score)
                                font.family: "monospace"
                                font.pixelSize: 24
                                font.bold: true
                                color: "#ffffff"
                            }

                            TextField {
                                id: initialsField
                                Layout.fillWidth: true
                                placeholderText: qsTr("3-letter initials (e.g. DOC)")
                                maximumLength: 3
                                font.family: "monospace"
                                font.pixelSize: 18
                                horizontalAlignment: TextInput.AlignHCenter
                                onAccepted: backend.submitHighScore(text)
                            }

                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 8
                                Button {
                                    Layout.fillWidth: true
                                    text: qsTr("Skip")
                                    Material.roundedScale: theme.radius
                                    onClicked: backend.skipHighScore()
                                }
                                Button {
                                    Layout.fillWidth: true
                                    highlighted: true
                                    text: qsTr("Save Record")
                                    Material.roundedScale: theme.radius
                                    onClicked: backend.submitHighScore(initialsField.text)
                                }
                            }
                        }
                    }
                }

                // Pause Overlay
                Rectangle {
                    visible: backend.gameState === "paused" && !win.quitConfirmVisible
                    anchors.fill: parent
                    color: "#b8090b10"
                    radius: theme.radius

                    Rectangle {
                        anchors.centerIn: parent
                        width: Math.min(parent.width - 48, 320)
                        height: pauseCol.implicitHeight + 36
                        color: "#141824"
                        radius: theme.radius
                        border.color: theme.accent
                        border.width: 2

                        ColumnLayout {
                            id: pauseCol
                            anchors.fill: parent
                            anchors.margins: 18
                            spacing: 10

                            Label {
                                Layout.alignment: Qt.AlignHCenter
                                text: qsTr("PAUSED")
                                font.family: "monospace"
                                font.pixelSize: 22
                                font.bold: true
                                color: theme.accent
                            }
                            Button {
                                Layout.fillWidth: true
                                highlighted: true
                                Material.roundedScale: theme.radius
                                text: qsTr("Resume (P)")
                                onClicked: { backend.togglePause(); root.forceActiveFocus() }
                            }
                            Button {
                                Layout.fillWidth: true
                                Material.roundedScale: theme.radius
                                text: qsTr("Restart Game")
                                onClicked: { backend.startGame(); root.forceActiveFocus() }
                            }
                            Button {
                                Layout.fillWidth: true
                                Material.roundedScale: theme.radius
                                text: qsTr("Return to Title")
                                onClicked: { backend.returnToTitle(); root.forceActiveFocus() }
                            }
                        }
                    }
                }
            }
        }

        // Audio & Custom Drop-In Tracks Overlay (A)
        Rectangle {
            visible: win.audioVisible
            anchors.fill: parent
            color: "#cc090b10"

            Rectangle {
                anchors.centerIn: parent
                width: Math.min(parent.width - 36, 440)
                height: Math.min(parent.height - 48, audioCol.implicitHeight + 40)
                color: "#141824"
                radius: theme.radius
                border.color: theme.accent
                border.width: 2

                ColumnLayout {
                    id: audioCol
                    anchors.fill: parent
                    anchors.margins: 20
                    spacing: 10

                    Label {
                        text: qsTr("Audio & Custom Soundtrack")
                        font.pixelSize: 18
                        font.bold: true
                        color: theme.accent
                    }

                    Label {
                        Layout.fillWidth: true
                        wrapMode: Text.WordWrap
                        font.pixelSize: 12
                        color: "#c5d0e6"
                        text: qsTr("Built-in electro-jazz synth inspired by Strauss (Also sprach Zarathustra) and Wagner (Ride of the Valkyries), plus mechanical pinball SFX.")
                    }

                    Label {
                        visible: backend.audioError.length > 0
                        Layout.fillWidth: true
                        wrapMode: Text.WordWrap
                        font.pixelSize: 12
                        color: "#FF6B6B"
                        text: backend.audioError
                    }

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 8
                        Button {
                            Layout.fillWidth: true
                            Material.roundedScale: theme.radius
                            text: backend.musicMuted ? qsTr("Music: Off (M)") : qsTr("Music: On (M)")
                            onClicked: backend.toggleMusicMute()
                        }
                        Button {
                            Layout.fillWidth: true
                            Material.roundedScale: theme.radius
                            text: backend.sfxMuted ? qsTr("SFX: Off (N)") : qsTr("SFX: On (N)")
                            onClicked: backend.toggleSfxMute()
                        }
                        Button {
                            Layout.fillWidth: true
                            Material.roundedScale: theme.radius
                            text: backend.rumbleEnabled ? qsTr("Rumble: On (R)") : qsTr("Rumble: Off (R)")
                            onClicked: backend.toggleRumble()
                        }
                    }

                    Label {
                        Layout.fillWidth: true
                        wrapMode: Text.WordWrap
                        font.family: "monospace"
                        font.pixelSize: 11
                        color: backend.gamepadConnected ? "#7CE8FF" : "#8e9bb4"
                        text: backend.gamepadConnected
                              ? qsTr("Controller connected: %1").arg(backend.gamepadName)
                              : qsTr("Controller: Ready for 8BitDo / USB / Bluetooth gamepad")
                    }

                    Rectangle {
                        Layout.fillWidth: true
                        implicitHeight: dropCol.implicitHeight + 16
                        color: "#0d1018"
                        radius: Math.min(4, theme.radius)
                        border.color: "#2a3346"

                        ColumnLayout {
                            id: dropCol
                            anchors.fill: parent
                            anchors.margins: 10
                            spacing: 4

                            Label {
                                text: qsTr("Custom Audio Drop-In Folder")
                                font.pixelSize: 12
                                font.bold: true
                                color: theme.accent
                            }
                            Label {
                                Layout.fillWidth: true
                                wrapMode: Text.WrapAnywhere
                                font.family: "monospace"
                                font.pixelSize: 11
                                color: "#e5ecf8"
                                text: backend.customAudioDir
                            }
                            Label {
                                Layout.fillWidth: true
                                wrapMode: Text.WordWrap
                                font.pixelSize: 11
                                color: "#8e9bb4"
                                text: qsTr("Drop .wav, .ogg, .mp3, or .flac files named music_play, music_multiball, music_idle, or sfx_flipper / sfx_bumper / sfx_ramp / sfx_lightning.")
                            }
                            Label {
                                Layout.fillWidth: true
                                wrapMode: Text.WordWrap
                                font.family: "monospace"
                                font.pixelSize: 11
                                color: "#7CE8FF"
                                text: backend.loadedCustomAudio.length > 0
                                      ? qsTr("Loaded: %1").arg(backend.loadedCustomAudio.join(", "))
                                      : qsTr("Using built-in electro-jazz synth & SFX")
                            }
                        }
                    }

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 8
                        Button {
                            Layout.fillWidth: true
                            Material.roundedScale: theme.radius
                            text: qsTr("Create Folder & Reload")
                            onClicked: backend.ensureCustomAudioFolder()
                        }
                        Button {
                            Layout.fillWidth: true
                            highlighted: true
                            Material.roundedScale: theme.radius
                            text: qsTr("Close")
                            onClicked: { win.audioVisible = false; root.forceActiveFocus() }
                        }
                    }
                }
            }
        }

        // Keyboard Shortcuts Overlay (?)
        Rectangle {
            visible: win.helpVisible
            anchors.fill: parent
            color: "#cc090b10"

            Rectangle {
                anchors.centerIn: parent
                width: Math.min(parent.width - 36, 420)
                height: Math.min(parent.height - 48, helpCol.implicitHeight + 40)
                color: "#141824"
                radius: theme.radius
                border.color: theme.accent
                border.width: 2

                ColumnLayout {
                    id: helpCol
                    anchors.fill: parent
                    anchors.margins: 20
                    spacing: 8

                    Label {
                        text: qsTr("Keyboard Shortcuts")
                        font.pixelSize: 18
                        font.bold: true
                        color: theme.accent
                    }

                    Repeater {
                        model: [
                            { k: "Z / L-Shift / L2", d: qsTr("Left Flipper (analog strength on L2; shifts F-L-X left)") },
                            { k: "/ / R-Shift / R2", d: qsTr("Right & Upper Flipper (analog strength on R2; shifts F-L-X right)") },
                            { k: "Space / R-Stick ↓", d: qsTr("Start Game / Hold & release Plunger") },
                            { k: "X / . / Up / L-Stick", d: qsTr("Nudge table in push direction (watch Tilt!)") },
                            { k: "P / Esc / Start", d: qsTr("Pause / Resume") },
                            { k: "F / F11", d: qsTr("Toggle Fullscreen (portrait monitor)") },
                            { k: "M / N / R", d: qsTr("Mute Music / Mute SFX / Toggle Rumble") },
                            { k: "A", d: qsTr("Audio & Custom Tracks folder") },
                            { k: "?", d: qsTr("Show or hide shortcuts") },
                            { k: "Q", d: qsTr("Quit") }
                        ]
                        delegate: RowLayout {
                            Layout.fillWidth: true
                            spacing: 12
                            Label {
                                Layout.preferredWidth: 150
                                text: modelData.k
                                font.family: "monospace"
                                font.pixelSize: 12
                                font.bold: true
                                color: theme.accent
                            }
                            Label {
                                Layout.fillWidth: true
                                wrapMode: Text.WordWrap
                                text: modelData.d
                                font.pixelSize: 12
                                color: "#dbe4f5"
                            }
                        }
                    }

                    Button {
                        id: helpCloseBtn
                        Layout.alignment: Qt.AlignRight
                        Layout.topMargin: 6
                        implicitWidth: Math.max(96, helpCloseTxt.implicitWidth + 28)
                        implicitHeight: 36
                        text: qsTr("Close")
                        font.bold: true
                        contentItem: Text {
                            id: helpCloseTxt
                            text: helpCloseBtn.text
                            font: helpCloseBtn.font
                            color: theme.accentForeground
                            horizontalAlignment: Text.AlignHCenter
                            verticalAlignment: Text.AlignVCenter
                        }
                        background: Rectangle {
                            radius: theme.radius
                            color: helpCloseBtn.down ? Qt.darker(theme.accent, 1.15) : theme.accent
                        }
                        onClicked: { win.helpVisible = false; root.forceActiveFocus() }
                    }
                }
            }
        }

        // Quit Confirmation Overlay (Q during active game)
        Rectangle {
            visible: win.quitConfirmVisible
            anchors.fill: parent
            color: "#d4090b10"

            Rectangle {
                anchors.centerIn: parent
                width: Math.min(parent.width - 48, 340)
                height: quitCol.implicitHeight + 36
                color: "#141824"
                radius: theme.radius
                border.color: theme.accent
                border.width: 2

                ColumnLayout {
                    id: quitCol
                    anchors.fill: parent
                    anchors.margins: 18
                    spacing: 12

                    Label {
                        text: qsTr("Quit current game?")
                        font.pixelSize: 17
                        font.bold: true
                        color: theme.accent
                    }
                    Label {
                        Layout.fillWidth: true
                        wrapMode: Text.WordWrap
                        text: qsTr("Your current score will be lost if you quit before finishing your 3 balls.")
                        font.pixelSize: 12
                        color: "#c5d0e6"
                    }
                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 8
                        Button {
                            Layout.fillWidth: true
                            Material.roundedScale: theme.radius
                            text: qsTr("Cancel")
                            onClicked: { win.quitConfirmVisible = false; root.forceActiveFocus() }
                        }
                        Button {
                            Layout.fillWidth: true
                            highlighted: true
                            Material.roundedScale: theme.radius
                            text: qsTr("Quit")
                            onClicked: Qt.quit()
                        }
                    }
                }
            }
        }
    }
}

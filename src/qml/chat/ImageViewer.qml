pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts
import QtQuick.Templates as T
import QtMultimedia
import Zalos

Rectangle {
    id: root
    objectName: "imageViewerRoot"
    color: "#EB000000"
    focus: true

    readonly property int count: ImageViewerState.count
    readonly property bool multiSelect: ImageViewerState.selectedCount > 0
    readonly property string currentUrl: ImageViewerState.currentUrl
    readonly property bool isVideo: ImageViewerState.currentIsVideo
    readonly property bool isAnimated: ImageViewerState.currentIsAnimated
    property real zoom: 1.0
    property double lastZoomToggleAt: 0
    property bool glide: false
    property real entrance: 1.0
    property bool fullResDecode: false
    property bool sharpening: false
    property bool reloading: false
    property bool slowLoad: false
    property int lastStep: -1
    property string aheadUrl: ""
    property int restoreVisibility: -1
    property Window screenHost: null
    readonly property bool compactTools: root.width < Theme.dp(640)
    property ZPopupMenu menuItem: null
    readonly property bool quarterTurned: Math.abs(root.angle % 180) === 90
    readonly property real panLimitX: Math.max(0, ((root.quarterTurned ? photo.paintedHeight : photo.paintedWidth) * root.zoom - stage.width) / 2)
    readonly property real panLimitY: Math.max(0, ((root.quarterTurned ? photo.paintedWidth : photo.paintedHeight) * root.zoom - stage.height) / 2)
    readonly property bool mediaLoading: root.isVideo ? root.videoLoading : photo.status === Image.Loading && !root.sharpening
    readonly property ImageTextLayer textLayer: textLoader.item as ImageTextLayer
    readonly property int decodeSide: Math.max(512, Math.ceil(Math.max(root.width, root.height) * Screen.devicePixelRatio))
    property real angle: 0
    readonly property real minZoom: 0.25
    readonly property real maxZoom: 8.0
    property bool annotating: false
    property string currentDrawTool: "pen"
    property string drawHex: "#FF3B30"
    property string videoLowerUrl: ""
    property bool videoRemoteSource: false
    property string pendingSaveDest: ""
    property string pendingNote: ""
    readonly property AnnotationStrokes strokes: AnnotationStrokes {}
    readonly property int strokeCount: root.strokes.count
    readonly property PictureText pictureText: ImageViewerState.pictureText
    readonly property bool readingText: ImageViewerState.readingText && !root.isVideo
    property bool tableOpen: false
    property AnnotationStroke currentStroke: null

    readonly property string copyShortcut: ZaloClient.shortcuts.primaryText("edit.copy")
    readonly property string undoShortcut: ZaloClient.shortcuts.primaryText("edit.undo")
    readonly property string readTextShortcut: ZaloClient.shortcuts.primaryText("image.readText")
    function toggleReadingText(): void {
        ImageViewerState.readingText = !ImageViewerState.readingText;
    }
    onReadingTextChanged: {
        if (root.readingText) root.annotating = false;
        else root.tableOpen = false;
    }
    onAnnotatingChanged: {
        if (!root.annotating) return;
        ImageViewerState.readingText = false;
        root.pictureText.select(-1, -1);
    }
    function openSaveDialog(): void {
        saveDialog.currentFile = root.strokeCount > 0 && !root.isVideo
            ? ZaloClient.editedMediaSaveUrl(root.currentUrl)
            : root.isVideo ? ZaloClient.suggestedMediaSaveUrl(root.currentUrl)
                           : ZaloClient.suggestedPhotoSaveUrl(root.currentUrl);
        saveDialog.open();
    }
    function copyCurrentImage(): void {
        if (root.strokeCount > 0 && !root.isVideo) {
            annotationCanvas.exportAnnotatedImage("copy", root.currentUrl, ZaloClient.annotatedImageTempPath(), "", root.angle);
        } else {
            ZaloClient.copyImage(root.currentUrl);
        }
    }
    function printCurrentImage(): void {
        if (root.strokeCount > 0 && !root.isVideo) {
            annotationCanvas.exportAnnotatedImage("print", root.currentUrl, ZaloClient.annotatedImageTempPath(), "", root.angle);
        } else {
            ZaloClient.printMedia(root.currentUrl);
        }
    }
    function finishComposing(): void {
        if (root.strokeCount === 0) {
            ZaloClient.showNotice(I18n.t("Hãy vẽ gì đó trước khi thêm vào tin nhắn.", "Draw something before adding it to the message."));
            return;
        }
        annotationCanvas.exportAnnotatedImage("compose", root.currentUrl, ZaloClient.doodleTempPath(), "", root.angle);
    }
    property bool backgroundPopupOpen: false
    Loader {
        id: backgroundLoader
        active: root.backgroundPopupOpen
        source: active ? Qt.resolvedUrl("DrawingBackgroundPopup.qml") : ""
        onLoaded: (item as DrawingBackgroundPopup).open()
    }
    Connections {
        target: backgroundLoader.item
        ignoreUnknownSignals: true
        function onClosedRequested(): void {
            root.backgroundPopupOpen = false;
        }
    }
    Connections {
        target: ZaloClient
        function onDrawingBackgroundReady(url: string): void {
            root.backgroundPopupOpen = false;
            ImageViewerState.setComposingBackground(url);
        }
    }
    Connections {
        target: ImageViewerState
        function onComposingChanged(): void {
            if (ImageViewerState.composing) root.annotating = true;
        }
    }
    function thumbClicked(index: int, modifiers: int): void {
        if (ImageViewerState.selectionMode || (modifiers & (Qt.ControlModifier | Qt.ShiftModifier)) !== 0) {
            ImageViewerState.toggleSelected(index);
            return;
        }
        root.lastStep = index < ImageViewerState.index ? -1 : 1;
        root.showIndex(index);
    }
    function downloadSelected(): void {
        ZaloClient.saveMediaBatch(ImageViewerState.entries.saveItems(ImageViewerState.selectedIndexes), ImageViewerState.hostName);
    }
    property MediaPlayer videoPlayer: null
    property bool videoFetching: false
    property bool videoFetchError: false
    readonly property bool videoPlaying: !!videoPlayer && videoPlayer.playbackState === MediaPlayer.PlayingState
    readonly property bool videoLoading: root.videoFetching || (!!videoPlayer && (videoPlayer.mediaStatus === MediaPlayer.LoadingMedia
                                                           || videoPlayer.mediaStatus === MediaPlayer.BufferingMedia))
    readonly property bool videoFailed: (root.isVideo && !ZaloClient.multimediaAvailable)
                                        || root.videoFetchError
                                        || (!!videoPlayer && videoPlayer.error !== MediaPlayer.NoError)
    readonly property bool videoMuted: ImageViewerState.videoMuted || ImageViewerState.videoVolume <= 0.001
    readonly property real videoPosition: videoPlayer ? videoPlayer.position : 0
    readonly property real videoDuration: videoPlayer ? videoPlayer.duration : 0
    readonly property bool videoSeekable: !!videoPlayer && videoPlayer.seekable
    readonly property ZVideoView videoView: videoOut.item as ZVideoView
    readonly property bool videoHasRect: root.videoView !== null && root.videoView.hasVideoRect
    readonly property real videoRectX: root.videoHasRect ? Math.max(0, Math.min(videoOut.width, root.videoView.contentX)) : 0
    readonly property real videoRectY: root.videoHasRect ? Math.max(0, Math.min(videoOut.height, root.videoView.contentY)) : 0
    readonly property real videoRectW: root.videoHasRect ? Math.max(0, Math.min(videoOut.width - root.videoRectX, root.videoView.contentWidth)) : 0
    readonly property real videoRectH: root.videoHasRect ? Math.max(0, Math.min(videoOut.height - root.videoRectY, root.videoView.contentHeight)) : 0

    function panTo(x: real, y: real): void {
        photo.x = Math.max(-root.panLimitX, Math.min(root.panLimitX, x));
        photo.y = Math.max(-root.panLimitY, Math.min(root.panLimitY, y));
    }
    function keepInView(): void {
        if (Math.abs(photo.x) > root.panLimitX || Math.abs(photo.y) > root.panLimitY) root.panTo(photo.x, photo.y);
    }
    onPanLimitXChanged: root.keepInView()
    onPanLimitYChanged: root.keepInView()
    function fitView(gliding: bool): void {
        root.glide = gliding;
        root.zoom = 1.0;
        root.angle = 0;
        root.panTo(0, 0);
    }
    function resetView(): void {
        annotationCanvas.cancelPendingExports();
        root.fitView(false);
        root.currentStroke = null;
        root.strokes.clear();
        annotating = false;
    }
    function showIndex(index: int): void {
        root.stopVideo();
        root.sharpening = false;
        ImageViewerState.index = index;
        root.resetView();
    }
    function go(delta: int): void {
        if (count < 2) return;
        root.lastStep = delta;
        root.showIndex((ImageViewerState.index + delta + count) % count);
    }
    function zoomAt(value: real, x: real, y: real, gliding: bool): void {
        if (root.isVideo) return;
        const next = Math.max(root.minZoom, Math.min(root.maxZoom, value));
        const ratio = next / photo.scale;
        const dx = x - stage.width / 2;
        const dy = y - stage.height / 2;
        const toX = dx - (dx - photo.x) * ratio;
        const toY = dy - (dy - photo.y) * ratio;
        root.glide = gliding;
        if (next > 1.0 && !root.fullResDecode) {
            root.sharpening = stillPhoto.status === Image.Ready;
            root.fullResDecode = true;
        }
        root.zoom = next;
        if (next <= 1.0) root.panTo(0, 0);
        else root.panTo(toX, toY);
    }
    function zoomBy(factor: real): void {
        root.zoomAt(root.zoom * factor, stage.width / 2, stage.height / 2, true);
    }
    function wheelZoom(deltaY: real, x: real, y: real): void {
        if (deltaY === 0) return;
        root.zoomAt(root.zoom * Math.pow(1.25, deltaY / 120), x, y, false);
    }
    function toggleZoomAt(x: real, y: real): void {
        const now = TextUtils.nowMs();
        if (now - root.lastZoomToggleAt < 350) return;
        root.lastZoomToggleAt = now;
        if (Math.abs(root.zoom - 1.0) < 0.001) root.zoomAt(2.5, x, y, true);
        else root.fitView(true);
    }
    function doubleTapAt(x: real, y: real): void {
        if (root.textLayer === null || !root.textLayer.isOverWord(stage, x, y)) root.toggleZoomAt(x, y);
    }
    function rotateBy(degrees: int): void {
        root.glide = true;
        root.angle += degrees;
    }
    function lookAhead(): void {
        if (root.count < 2 || root.isVideo || photo.status !== Image.Ready) return;
        const next = ImageViewerState.entries.at((ImageViewerState.index + root.lastStep + root.count) % root.count) as ImageViewerEntry;
        root.aheadUrl = !next.isVideo && TextUtils.startsWith(next.url, "file:") ? next.url : "";
    }
    function armSpinner(): void {
        root.slowLoad = false;
        if (root.mediaLoading) spinnerTimer.restart();
        else spinnerTimer.stop();
    }
    onMediaLoadingChanged: root.armSpinner()
    function openMenu(at: Item, x: real, y: real): void {
        if (root.menuItem === null) root.menuItem = pictureMenuComponent.createObject(root) as ZPopupMenu;
        PopupPlacement.placeMenuAtItem(root.menuItem, at, T.Overlay.overlay, x, y);
        root.menuItem.open();
    }
    function toggleFullScreen(): void {
        if (root.restoreVisibility >= 0) {
            root.leaveFullScreen();
            return;
        }
        root.screenHost = root.Window.window as Window;
        if (root.screenHost === null) return;
        root.restoreVisibility = root.screenHost.visibility;
        root.screenHost.showFullScreen();
    }
    function leaveFullScreen(): void {
        if (root.restoreVisibility < 0) return;
        if (root.screenHost !== null) {
            if (root.restoreVisibility === Window.Maximized) root.screenHost.showMaximized();
            else root.screenHost.showNormal();
        }
        root.restoreVisibility = -1;
    }
    function timeText(ts: real): string {
        if (!ts) return "";
        return TextUtils.formatLocalTime(ts, "HH:mm dd/MM/yyyy");
    }
    function formatDuration(ms: real): string {
        if (!ms || ms < 0) return "00:00";
        const totalSec = Math.floor(ms / 1000);
        const m = Math.floor(totalSec / 60);
        const s = totalSec % 60;
        return (m < 10 ? "0" : "") + m + ":" + (s < 10 ? "0" : "") + s;
    }
    function applyPendingResume(player: MediaPlayer): void {
        if (!player || !player.seekable) return;
        if (ImageViewerState.resumeVideoUrl !== root.currentUrl || ImageViewerState.resumeVideoPosition <= 0) return;
        player.position = ImageViewerState.resumeVideoPosition;
        ImageViewerState.clearPendingVideoResume();
    }
    function toggleVideoPlayback(): void {
        if (!root.isVideo || !videoPlayer) return;
        if (videoPlayer.playbackState === MediaPlayer.PlayingState) videoPlayer.pause();
        else videoPlayer.play();
    }
    function retryCurrentMedia(): void {
        if (root.currentUrl === "") return;
        if (root.isVideo) {
            root.releaseVideo();
            root.loadVideo(root.currentUrl);
            return;
        }
        root.reloading = true;
        root.reloading = false;
    }
    function stopVideo(): void { if (videoPlayer) videoPlayer.stop(); }
    function releaseVideo(): void {
        videoFetching = false;
        videoFetchError = false;
        if (!videoPlayer) return;
        videoPlayer.stop();
        videoPlayer.source = "";
    }
    function loadVideo(sourceUrl: string): void {
        if (!ZaloClient.multimediaAvailable) return;
        root.videoLowerUrl = TextUtils.fold(sourceUrl);
        root.videoRemoteSource = TextUtils.startsWith(root.videoLowerUrl, "http://");
        const isHttps = TextUtils.startsWith(root.videoLowerUrl, "https://");
        root.videoRemoteSource = root.videoRemoteSource || isHttps;
        videoFetchError = false;
        if (root.videoRemoteSource) {
            videoFetching = true;
            ZaloClient.prepareVideoPlayback(sourceUrl);
            return;
        }
        videoFetching = false;
        if (!videoPlayer) videoPlayer = videoPlayerComponent.createObject(root) as MediaPlayer;
        if (!videoPlayer) return;
        videoPlayer.source = sourceUrl;
        videoPlayer.play();
    }

    onCurrentUrlChanged: {
        annotationCanvas.cancelPendingExports();
        root.stopVideo();
        root.fullResDecode = false;
        root.sharpening = false;
        root.tableOpen = false;
        if (root.pictureText.source !== root.currentUrl) root.pictureText.clear();
        aheadTimer.restart();
        root.armSpinner();
        if (ImageViewerState.resumeVideoUrl !== "" && ImageViewerState.resumeVideoUrl !== root.currentUrl) {
            ImageViewerState.clearPendingVideoResume();
        }
        if (root.isVideo && root.currentUrl !== "") {
            root.loadVideo(root.currentUrl);
        } else if (videoPlayer) {
            releaseVideo();
            videoPlayer.destroy();
            videoPlayer = null;
        }
    }

    Component.onCompleted: {
        forceActiveFocus();
        if (root.isVideo && root.currentUrl) loadVideo(root.currentUrl);
        aheadTimer.restart();
        root.armSpinner();
    }
    Component.onDestruction: {
        releaseVideo();
        root.leaveFullScreen();
        root.pictureText.clear();
    }
    Keys.onEscapePressed: {
        if (root.restoreVisibility >= 0) {
            root.leaveFullScreen();
            return;
        }
        if (root.textLayer !== null && root.textLayer.hasSelection) {
            root.pictureText.select(-1, -1);
            return;
        }
        if (root.readingText) {
            ImageViewerState.readingText = false;
            return;
        }
        root.stopVideo();
        ImageViewerState.close();
    }
    Keys.onLeftPressed: go(-1)
    Keys.onRightPressed: go(1)
    Keys.onPressed: function(event: KeyEvent): void {
        if (event.key === Qt.Key_Space && root.isVideo) { root.toggleVideoPlayback(); event.accepted = true; }
        else if (event.key === Qt.Key_M && root.isVideo) { ImageViewerState.toggleVideoMute(); event.accepted = true; }
        else if (event.key === Qt.Key_Up && root.isVideo) { ImageViewerState.setVideoVolume(ImageViewerState.videoVolume + 0.1); event.accepted = true; }
        else if (event.key === Qt.Key_Down && root.isVideo) { ImageViewerState.setVideoVolume(ImageViewerState.videoVolume - 0.1); event.accepted = true; }
        else if (event.key === Qt.Key_Plus || event.key === Qt.Key_Equal) { zoomBy(1.25); event.accepted = true; }
        else if (event.key === Qt.Key_Minus) { zoomBy(0.8); event.accepted = true; }
        else if (event.key === Qt.Key_0) { root.fitView(true); event.accepted = true; }
        else if (event.key === Qt.Key_R && !root.isVideo) { root.rotateBy((event.modifiers & Qt.ShiftModifier) ? -90 : 90); event.accepted = true; }
        else if (event.key === Qt.Key_F && !(event.modifiers & Qt.ControlModifier) && (root.isVideo || root.restoreVisibility >= 0)) { root.toggleFullScreen(); event.accepted = true; }
        else if ((event.modifiers & Qt.ControlModifier) && event.key === Qt.Key_A && root.textLayer !== null && root.textLayer.hasText) {
            root.textLayer.selectAll();
            event.accepted = true;
        }
        else if ((event.modifiers & Qt.ControlModifier) && event.key === Qt.Key_C && !root.isVideo) {
            if (root.textLayer !== null && root.textLayer.hasSelection) root.textLayer.copy(false);
            else root.copyCurrentImage();
            event.accepted = true;
        }
        else if ((event.modifiers & Qt.ControlModifier) && event.key === Qt.Key_P && !root.isVideo) { root.printCurrentImage(); event.accepted = true; }
        else if ((event.modifiers & Qt.ControlModifier) && event.key === Qt.Key_S) { root.openSaveDialog(); event.accepted = true; }
        else if ((event.modifiers & Qt.ControlModifier) && event.key === Qt.Key_Z && root.annotating) {
            if (root.strokeCount > 0) {
                root.strokes.removeLast();
            }
            event.accepted = true;
        }
    }

    Shortcut {
        sequences: ZaloClient.shortcuts.keySequences("image.readText")
        enabled: !root.isVideo && root.pictureText.supported
        onActivated: root.toggleReadingText()
    }

    Component {
        id: pictureMenuComponent
        ZPopupMenu {
            id: pictureMenu
            objectName: "imageViewerMenu"
            parent: T.Overlay.overlay
            modal: true
            dim: false
            focus: true
            contentItem: ColumnLayout {
                spacing: Theme.dp(2)
                ZMenuRow {
                    objectName: "viewerMenuCopySelection"
                    visible: root.textLayer !== null && root.textLayer.hasSelection
                    icon: "copy"
                    label: I18n.t("Chép chữ đã chọn", "Copy selected text")
                    shortcut: root.copyShortcut
                    onTriggered: { pictureMenu.close(); root.textLayer.copy(false); }
                }
                ZMenuRow {
                    objectName: "viewerMenuCopyText"
                    visible: root.textLayer !== null && root.textLayer.hasText
                    icon: "format_text"
                    label: I18n.t("Chép tất cả chữ", "Copy all text")
                    onTriggered: { pictureMenu.close(); root.textLayer.copy(true); }
                }
                ZMenuDivider { visible: root.textLayer !== null && root.textLayer.hasText }
                ZMenuRow {
                    objectName: "viewerMenuCopyPicture"
                    visible: !root.isVideo
                    icon: "image"
                    label: I18n.t("Sao chép ảnh", "Copy picture")
                    shortcut: root.textLayer !== null && root.textLayer.hasSelection ? "" : root.copyShortcut
                    onTriggered: { pictureMenu.close(); root.copyCurrentImage(); }
                }
                ZMenuRow {
                    objectName: "viewerMenuSave"
                    icon: "download"
                    label: root.isVideo ? I18n.t("Lưu video", "Save video") : I18n.t("Lưu ảnh", "Save picture")
                    shortcut: "Ctrl+S"
                    onTriggered: { pictureMenu.close(); root.openSaveDialog(); }
                }
                ZMenuRow {
                    objectName: "viewerMenuRotate"
                    visible: !root.isVideo
                    icon: "rotate"
                    label: I18n.t("Xoay", "Rotate")
                    shortcut: "R"
                    onTriggered: { pictureMenu.close(); root.rotateBy(90); }
                }
                ZMenuRow {
                    objectName: "viewerMenuAnnotate"
                    visible: !root.isVideo
                    icon: "edit"
                    label: root.annotating ? I18n.t("Ẩn thanh công cụ vẽ", "Hide drawing tools") : I18n.t("Vẽ & Ghi chú", "Annotate")
                    onTriggered: { pictureMenu.close(); root.annotating = !root.annotating; }
                }
            }
        }
    }

    NumberAnimation on opacity { from: 0; to: 1; duration: 120 }
    NumberAnimation on entrance { from: 0.97; to: 1; duration: 120; easing.type: Easing.OutCubic }

    Timer {
        id: aheadTimer
        interval: 60
        onTriggered: root.lookAhead()
    }
    Timer {
        id: spinnerTimer
        interval: 300
        onTriggered: root.slowLoad = true
    }
    Image {
        objectName: "imageViewerAhead"
        visible: false
        source: root.aheadUrl
        asynchronous: true
        fillMode: Image.PreserveAspectFit
        autoTransform: true
        sourceSize.width: root.decodeSide
        sourceSize.height: root.decodeSide
    }

    Component {
        id: videoPlayerComponent
        MediaPlayer {
            id: createdPlayer
            audioOutput: AudioOutput {
                muted: ImageViewerState.videoMuted || ImageViewerState.videoVolume <= 0.001
                volume: ImageViewerState.videoVolume * ImageViewerState.videoVolume
            }
            videoOutput: videoOut.item ? (videoOut.item as ZVideoView).output : null
            onSeekableChanged: root.applyPendingResume(createdPlayer)
            onMediaStatusChanged: root.applyPendingResume(createdPlayer)
        }
    }

    Connections {
        target: ZaloClient
        function onVideoPlaybackReady(originalUrl: string, localFileUrl: string, error: string): void {
            if (!root.isVideo || originalUrl !== root.currentUrl) return;
            root.videoFetching = false;
            if (error !== "" || localFileUrl === "") {
                root.videoFetchError = true;
                return;
            }
            root.videoFetchError = false;
            if (!root.videoPlayer) root.videoPlayer = videoPlayerComponent.createObject(root) as MediaPlayer;
            if (!root.videoPlayer) return;
            root.videoPlayer.source = localFileUrl;
            root.videoPlayer.play();
        }
    }

    MouseArea {
        anchors.fill: root
        hoverEnabled: true
        acceptedButtons: Qt.AllButtons
        onWheel: function(wheel: WheelEvent): void { wheel.accepted = true; }
        onClicked: function(mouse: MouseEvent): void {
            if (mouse.button !== Qt.LeftButton) return;
            if (root.textLayer !== null && root.textLayer.hasSelection) {
                root.pictureText.select(-1, -1);
                return;
            }
            root.stopVideo();
            ImageViewerState.close();
        }
    }

    Item {
        id: stage
        anchors.top: topBar.bottom
        anchors.bottom: videoControls.visible ? videoControls.top : (strip.visible ? strip.top : root.bottom)
        anchors.left: root.left
        anchors.right: root.right
        anchors.margins: 16
        anchors.topMargin: root.readingText ? Theme.dp(62) : 16
        clip: true

        Item {
            id: photo
            objectName: "imageViewerPhoto"
            visible: !root.isVideo
            width: stage.width
            height: stage.height
            readonly property string animSourceText: TextUtils.urlText(animPhoto.source)
            readonly property bool animReady: animSourceText !== "" && animPhoto.status === Image.Ready
            readonly property bool placeheld: thumbPhoto.visible && thumbPhoto.status === Image.Ready
            readonly property real paintedWidth: animReady ? animPhoto.paintedWidth
                                                 : placeheld ? thumbPhoto.paintedWidth : stillPhoto.paintedWidth
            readonly property real paintedHeight: animReady ? animPhoto.paintedHeight
                                                  : placeheld ? thumbPhoto.paintedHeight : stillPhoto.paintedHeight
            readonly property int status: animReady ? Image.Ready
                                          : (animSourceText !== "" && animPhoto.status === Image.Loading) ? Image.Loading
                                          : stillPhoto.status
            readonly property bool ready: status === Image.Ready || root.sharpening
            scale: root.zoom
            rotation: root.angle
            transform: Scale {
                origin.x: photo.width / 2
                origin.y: photo.height / 2
                xScale: root.entrance
                yScale: root.entrance
            }
            Behavior on x { enabled: root.glide; NumberAnimation { duration: 120; easing.type: Easing.OutCubic } }
            Behavior on y { enabled: root.glide; NumberAnimation { duration: 120; easing.type: Easing.OutCubic } }
            Behavior on scale { enabled: root.glide; NumberAnimation { duration: 120; easing.type: Easing.OutCubic } }
            Behavior on rotation { enabled: root.glide; NumberAnimation { duration: 160; easing.type: Easing.OutCubic } }

            Image {
                id: thumbPhoto
                objectName: "imageViewerPlaceholder"
                anchors.fill: parent
                visible: !root.isVideo && stillPhoto.status === Image.Loading && !photo.animReady && !root.sharpening
                         && ImageViewerState.currentThumb !== "" && ImageViewerState.currentThumb !== root.currentUrl
                source: visible ? MediaSource.toSource(ImageViewerState.currentThumb) : ""
                asynchronous: !TextUtils.startsWith(ImageViewerState.currentThumb, "file:")
                cache: false
                fillMode: Image.PreserveAspectFit
                autoTransform: true
                smooth: true
            }

            Image {
                id: stillPhoto
                objectName: "imageViewerStill"
                anchors.fill: parent
                visible: !photo.animReady
                source: !root.isVideo && !root.reloading ? MediaSource.toSource(root.currentUrl) : ""
                asynchronous: true
                retainWhileLoading: root.sharpening
                fillMode: Image.PreserveAspectFit
                autoTransform: true
                smooth: true
                mipmap: true
                sourceSize.width: root.fullResDecode ? 0 : root.decodeSide
                sourceSize.height: root.fullResDecode ? 0 : root.decodeSide
                onStatusChanged: {
                    if (stillPhoto.status !== Image.Loading) root.sharpening = false;
                    aheadTimer.restart();
                }
            }

            AnimatedImage {
                id: animPhoto
                anchors.fill: parent
                source: (!root.isVideo && !root.reloading && root.isAnimated && root.currentUrl !== "") ? root.currentUrl : ""
                cache: false
                smooth: true
                fillMode: Image.PreserveAspectFit
                playing: status === Image.Ready && root.visible && !root.annotating && UiWindow.showing
                visible: status === Image.Ready
            }

            MouseArea {
                id: menuArea
                anchors.centerIn: parent
                width: photo.paintedWidth
                height: photo.paintedHeight
                acceptedButtons: Qt.RightButton
                onClicked: function(mouse: MouseEvent): void { root.openMenu(menuArea, mouse.x, mouse.y); }
            }
            MouseArea {
                id: pictureArea
                anchors.centerIn: parent
                width: photo.paintedWidth
                height: photo.paintedHeight
                acceptedButtons: Qt.LeftButton
                enabled: !root.annotating
                cursorShape: root.zoom > 1.0 ? (dragHandler.active ? Qt.ClosedHandCursor : Qt.OpenHandCursor) : Qt.ArrowCursor
                onClicked: root.pictureText.select(-1, -1)
                onDoubleClicked: function(mouse: MouseEvent): void {
                    const p = pictureArea.mapToItem(stage, mouse.x, mouse.y);
                    root.toggleZoomAt(p.x, p.y);
                }
            }
            DragHandler {
                id: dragHandler
                enabled: !root.isVideo && root.zoom > 1.0 && !root.annotating
                target: photo
                xAxis.minimum: -root.panLimitX
                xAxis.maximum: root.panLimitX
                yAxis.minimum: -root.panLimitY
                yAxis.maximum: root.panLimitY
                onActiveChanged: if (dragHandler.active) root.glide = false
            }

            AnnotationCanvasItem {
                id: annotationCanvas
                objectName: "imageViewerAnnotationCanvas"
                anchors.centerIn: photo
                width: photo.paintedWidth
                height: photo.paintedHeight
                visible: (root.annotating || root.strokeCount > 0) && !root.isVideo && photo.ready
                z: 2
                strokes: root.strokes
                activeStroke: root.currentStroke
                onExportFinished: function(action: string, filePath: string, destinationUrl: string, ok: bool): void {
                    if (action === "copy") {
                        if (ok) ZaloClient.copyImage("file://" + filePath);
                        else ZaloClient.showNotice(I18n.t("Không sao chép được ảnh.", "Couldn't copy the picture."));
                    } else if (action === "print") {
                        if (ok) ZaloClient.printMedia("file://" + filePath);
                        else ZaloClient.showNotice(I18n.t("Không tải được hình ảnh để in.", "Couldn't load picture for printing."));
                    } else if (action === "save") {
                        if (ok) ZaloClient.savePhotoTo("file://" + filePath, destinationUrl);
                        else ZaloClient.savePhotoTo(root.currentUrl, destinationUrl);
                    } else if (action === "compose") {
                        if (ok) {
                            ImageViewerState.drawingReady(filePath);
                            ImageViewerState.close();
                        } else {
                            ZaloClient.showNotice(I18n.t("Không lưu được hình vẽ. Hãy thử lại.", "Couldn't save the drawing. Try again."));
                        }
                    }
                }

                MouseArea {
                    id: drawMouse
                    anchors.fill: annotationCanvas
                    enabled: root.annotating && !root.isVideo
                    cursorShape: Qt.CrossCursor
                    preventStealing: true
                    onPressed: function(mouse: MouseEvent): void {
                        if (root.currentDrawTool === "pen") {
                            root.currentStroke = root.strokes.startStroke("pen", root.drawHex, mouse.x, mouse.y);
                        } else if (root.currentDrawTool === "rect") {
                            root.currentStroke = root.strokes.startStroke("rect", root.drawHex, mouse.x, mouse.y);
                            if (root.currentStroke) root.currentStroke.dragRect(mouse.x, mouse.y);
                        } else if (root.currentDrawTool === "arrow") {
                            root.currentStroke = root.strokes.startStroke("arrow", root.drawHex, mouse.x, mouse.y);
                        } else if (root.currentDrawTool === "text") {
                            textInputDialog.targetX = mouse.x;
                            textInputDialog.targetY = mouse.y;
                            textInputDialog.open();
                        }
                    }
                    onPositionChanged: function(mouse: MouseEvent): void {
                        if (!root.currentStroke) return;
                        if (root.currentDrawTool === "pen") {
                            root.currentStroke.addPoint(mouse.x, mouse.y);
                        } else if (root.currentDrawTool === "rect") {
                            root.currentStroke.dragRect(mouse.x, mouse.y);
                        } else if (root.currentDrawTool === "arrow") {
                            root.currentStroke.dragArrow(mouse.x, mouse.y);
                        }
                    }
                    onReleased: function(mouse: MouseEvent): void {
                        if (root.currentStroke) {
                            root.strokes.append(root.currentStroke);
                            root.currentStroke = null;
                        }
                    }
                    onCanceled: root.currentStroke = null
                }
            }
        }

        Image {
            visible: root.isVideo && !root.videoHasRect && !root.videoFailed && ImageViewerState.currentThumb !== ""
            anchors.fill: parent
            source: visible ? MediaSource.toSource(ImageViewerState.currentThumb) : ""
            asynchronous: true
            cache: false
            fillMode: Image.PreserveAspectFit
            smooth: true
        }

        Loader {
            id: videoOut
            visible: root.isVideo
            anchors.fill: parent
            active: root.isVideo && ZaloClient.multimediaAvailable
            source: active ? "../common/ZVideoView.qml" : ""
        }

        Item {
            id: videoHitArea
            objectName: "imageViewerVideoHitArea"
            visible: root.isVideo && ZaloClient.multimediaAvailable && root.videoHasRect && !root.videoFailed
            x: videoOut.x + root.videoRectX
            y: videoOut.y + root.videoRectY
            width: root.videoRectW
            height: root.videoRectH

            MouseArea {
                id: videoHitMouse
                objectName: "imageViewerVideoMouse"
                anchors.fill: parent
                acceptedButtons: Qt.LeftButton | Qt.RightButton
                cursorShape: Qt.PointingHandCursor
                onClicked: function(mouse: MouseEvent): void {
                    if (mouse.button === Qt.RightButton) root.openMenu(videoHitMouse, mouse.x, mouse.y);
                    else root.toggleVideoPlayback();
                }
                onDoubleClicked: function(mouse: MouseEvent): void {
                    if (mouse.button !== Qt.LeftButton) return;
                    root.toggleVideoPlayback();
                    root.toggleFullScreen();
                }
            }

            Rectangle {
                visible: !root.videoPlaying && !root.videoLoading
                anchors.centerIn: parent
                width: Theme.dp(64)
                height: Theme.dp(64)
                radius: width / 2
                color: "#99000000"
                ZIcon { anchors.centerIn: parent; name: "play"; size: 32; color: "#FFFFFF" }
            }
        }

        WheelHandler {
            enabled: !root.isVideo
            target: null
            acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
            onWheel: function(event: WheelEvent): void { root.wheelZoom(event.angleDelta.y, event.x, event.y); }
        }

        PinchHandler {
            id: zoomPinch
            acceptedDevices: PointerDevice.TouchScreen
            enabled: !root.isVideo && !root.annotating
            target: null
            property real startZoom: 1.0
            onActiveChanged: {
                if (zoomPinch.active) zoomPinch.startZoom = root.zoom;
            }
            onScaleChanged: {
                if (zoomPinch.active)
                    root.zoomAt(zoomPinch.startZoom * zoomPinch.scale, zoomPinch.centroid.position.x, zoomPinch.centroid.position.y, false);
            }
        }

        TapHandler {
            acceptedDevices: PointerDevice.TouchScreen
            enabled: !root.isVideo && !root.annotating
            onDoubleTapped: function(eventPoint: eventPoint): void { root.doubleTapAt(eventPoint.position.x, eventPoint.position.y); }
        }

        DragHandler {
            id: swipeDrag
            acceptedDevices: PointerDevice.TouchScreen
            enabled: !root.isVideo && !root.annotating && root.zoom <= 1.0 && root.count > 1
            target: null
            yAxis.enabled: false
            property real travel: 0
            onTranslationChanged: {
                if (swipeDrag.active) swipeDrag.travel = swipeDrag.translation.x;
            }
            onActiveChanged: {
                if (swipeDrag.active) return;
                if (Math.abs(swipeDrag.travel) > Theme.dp(80)) root.go(swipeDrag.travel < 0 ? 1 : -1);
                swipeDrag.travel = 0;
            }
        }

        ZBusyIndicator {
            anchors.centerIn: parent
            objectName: "imageViewerSpinner"
            visible: root.mediaLoading && (root.isVideo || root.slowLoad)
            running: visible && (Window.window ? (Window.window.visible && Window.window.visibility !== Window.Minimized) : true)
        }
        ColumnLayout {
            anchors.centerIn: parent
            visible: (!root.isVideo && photo.status === Image.Error) || (root.isVideo && root.videoFailed)
            spacing: 10
            ZText {
                Layout.alignment: Qt.AlignHCenter
                text: root.isVideo ? (ZaloClient.multimediaAvailable
                                      ? I18n.t("Không phát được video trực tiếp trong ứng dụng", "Couldn't play the video in-app")
                                      : I18n.t("Máy này chưa phát được video", "Video playback isn't available on this computer"))
                                   : I18n.t("Không tải được ảnh", "Couldn't load the picture")
                color: "#CFD3D8"
                font.pixelSize: Theme.fontBodyLarge
            }
            ZButton {
                objectName: "imageViewerRetryButton"
                visible: (!root.isVideo || ZaloClient.multimediaAvailable) && root.currentUrl !== ""
                variant: "primary"
                Layout.alignment: Qt.AlignHCenter
                text: I18n.t("Thử lại", "Retry")
                onClicked: root.retryCurrentMedia()
            }
        }

        ListModel {
            id: navStepModel
            ListElement { step: -1; icon: "chevron_left"; atLeft: true }
            ListElement { step: 1; icon: "chevron_right"; atLeft: false }
        }
        Repeater {
            model: navStepModel
            Rectangle {
                id: navBtn
                required property int step
                required property string icon
                required property bool atLeft
                visible: root.count > 1
                width: Theme.dp(44)
                height: Theme.dp(44)
                radius: width / 2
                anchors.verticalCenter: stage.verticalCenter
                x: navBtn.atLeft ? 0 : stage.width - width
                color: navMouse.containsMouse ? "#47FFFFFF" : "#24FFFFFF"
                ZIcon { anchors.centerIn: parent; name: navBtn.icon; size: 24; color: "#FFFFFF" }
                MouseArea {
                    id: navMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: root.go(navBtn.step)
                }
            }
        }
    }

    Loader {
        id: textLoader
        anchors.fill: stage
        active: !root.isVideo && root.pictureText.supported && !root.annotating && photo.status !== Image.Error
        sourceComponent: ImageTextLayer {
            reader: root.pictureText
            picture: photo
            paintedWidth: photo.paintedWidth
            paintedHeight: photo.paintedHeight
            ready: photo.ready
            zoomed: root.zoom > 1.0
            panning: dragHandler.active
            mode: root.readingText
            silent: !root.isAnimated && !ImageViewerState.composing
            url: root.currentUrl
            onTableRequested: root.tableOpen = true
        }
    }

    Rectangle {
        id: videoControls
        visible: root.isVideo
        anchors.bottom: strip.visible ? strip.top : root.bottom
        anchors.bottomMargin: strip.visible ? Theme.dp(8) : Theme.dp(16)
        anchors.horizontalCenter: root.horizontalCenter
        width: Math.min(root.width - Theme.dp(48), Theme.dp(720))
        height: Theme.dp(44)
        radius: height / 2
        color: "#A6000000"
        MouseArea { anchors.fill: parent }

        RowLayout {
            anchors.fill: parent
            anchors.leftMargin: Theme.dp(12)
            anchors.rightMargin: Theme.dp(14)
            spacing: Theme.dp(10)

            Rectangle {
                Layout.preferredWidth: Theme.dp(32)
                Layout.preferredHeight: Theme.dp(32)
                radius: width / 2
                color: playBtnMouse.containsMouse ? "#2EFFFFFF" : ThemeManager.hoverClearColor
                ZIcon {
                    anchors.centerIn: parent
                    name: root.videoPlaying ? "pause" : "play"
                    size: 18
                    color: "#FFFFFF"
                }
                MouseArea {
                    id: playBtnMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: root.toggleVideoPlayback()
                }
            }

            ZText {
                text: root.formatDuration(root.videoPosition) + " / " + root.formatDuration(root.videoDuration)
                color: "#E5E7EB"
                font.pixelSize: Theme.fontSmall
            }

            ZSlider {
                id: seekSlider
                Layout.fillWidth: true
                from: 0
                to: Math.max(1, root.videoDuration)
                value: pressed ? value : root.videoPosition
                onMoved: {
                    if (root.videoSeekable) root.videoPlayer.position = value;
                }
                background: Rectangle {
                    id: seekTrack
                    x: seekSlider.leftPadding
                    y: seekSlider.topPadding + seekSlider.availableHeight / 2 - height / 2
                    implicitWidth: Theme.dp(200)
                    implicitHeight: Theme.dp(4)
                    width: seekSlider.availableWidth
                    height: implicitHeight
                    radius: height / 2
                    color: "#40FFFFFF"
                    Rectangle {
                        width: seekSlider.visualPosition * seekTrack.width
                        height: seekTrack.height
                        color: Theme.zaloBlue
                        radius: height / 2
                    }
                }
                handle: Rectangle {
                    x: seekSlider.leftPadding + seekSlider.visualPosition * (seekSlider.availableWidth - width)
                    y: seekSlider.topPadding + seekSlider.availableHeight / 2 - height / 2
                    implicitWidth: Theme.dp(12)
                    implicitHeight: Theme.dp(12)
                    radius: width / 2
                    color: "#FFFFFF"
                }
            }

            Rectangle {
                Layout.preferredWidth: Theme.dp(32)
                Layout.preferredHeight: Theme.dp(32)
                radius: Theme.dp(16)
                color: muteBtnMouse.containsMouse ? "#2EFFFFFF" : ThemeManager.hoverClearColor
                ZIcon {
                    anchors.centerIn: parent
                    name: root.videoMuted ? "volume_off" : "volume"
                    size: 18
                    color: "#FFFFFF"
                }
                MouseArea {
                    id: muteBtnMouse
                    objectName: "imageViewerMuteButton"
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: ImageViewerState.toggleVideoMute()
                    ZTip {
                        shown: muteBtnMouse.containsMouse
                        openDelay: 400
                        text: root.videoMuted ? I18n.t("Bật tiếng (M)", "Unmute (M)")
                                              : I18n.t("Tắt tiếng (M)", "Mute (M)")
                    }
                }
            }

            ZSlider {
                id: volumeSlider
                objectName: "imageViewerVolumeSlider"
                Layout.preferredWidth: Theme.dp(88)
                from: 0.0
                to: 1.0
                stepSize: 0.05
                value: root.videoMuted ? 0.0 : ImageViewerState.videoVolume
                onMoved: ImageViewerState.setVideoVolume(value)
                background: Rectangle {
                    id: volTrack
                    x: volumeSlider.leftPadding
                    y: volumeSlider.topPadding + volumeSlider.availableHeight / 2 - height / 2
                    implicitWidth: Theme.dp(88)
                    implicitHeight: Theme.dp(4)
                    width: volumeSlider.availableWidth
                    height: implicitHeight
                    radius: height / 2
                    color: "#40FFFFFF"
                    Rectangle {
                        width: volumeSlider.visualPosition * volTrack.width
                        height: volTrack.height
                        color: Theme.zaloBlue
                        radius: height / 2
                    }
                }
                handle: Rectangle {
                    x: volumeSlider.leftPadding + volumeSlider.visualPosition * (volumeSlider.availableWidth - width)
                    y: volumeSlider.topPadding + volumeSlider.availableHeight / 2 - height / 2
                    implicitWidth: Theme.dp(12)
                    implicitHeight: Theme.dp(12)
                    radius: width / 2
                    color: "#FFFFFF"
                }
            }
        }
    }

    Rectangle {
        id: topBar
        anchors.top: root.top
        anchors.left: root.left
        anchors.right: root.right
        height: Theme.dp(56)
        color: "#59000000"
        MouseArea { anchors.fill: parent }

        RowLayout {
            anchors.fill: parent
            anchors.leftMargin: Theme.dp(20)
            anchors.rightMargin: Theme.dp(12)
            spacing: Theme.dp(6)

            ColumnLayout {
                spacing: 0
                Layout.fillWidth: true
                Layout.minimumWidth: Theme.dp(60)
                ZText {
                    text: ImageViewerState.currentIsMine ? I18n.t("Bạn", "You") : ImageViewerState.currentSenderName
                    color: "#FFFFFF"
                    font.pixelSize: Theme.fontBodyLarge
                    font.weight: Font.DemiBold
                    elide: Text.ElideRight
                    Layout.fillWidth: true
                }
                ZText {
                    text: root.timeText(ImageViewerState.currentTs)
                    color: "#AEB4BC"
                    font.pixelSize: Theme.fontSmall
                    elide: Text.ElideRight
                    Layout.fillWidth: true
                }
            }

            ZText {
                visible: root.count > 1
                text: (ImageViewerState.index + 1) + " / " + root.count
                color: "#CFD3D8"
                Layout.rightMargin: Theme.dp(12)
            }

            component ToolSeparator: Item {
                objectName: "imageViewerToolSeparator"
                width: Theme.dp(9)
                height: Theme.dp(36)
                Rectangle { anchors.centerIn: parent; width: 1; height: Theme.dp(18); color: "#33FFFFFF" }
            }

            component ToolButtonIcon: Rectangle {
                id: tb
                property string icon: ""
                property string tip: ""
                property string label: ""
                property bool active: false
                signal clicked()
                implicitHeight: Theme.dp(36)
                implicitWidth: label !== "" ? labelText.implicitWidth + Theme.dp(20) : Theme.dp(36)
                width: implicitWidth
                height: implicitHeight
                Layout.preferredHeight: implicitHeight
                Layout.preferredWidth: implicitWidth
                radius: height / 2
                color: active ? Theme.zaloBlue : (tbMouse.containsMouse ? "#2EFFFFFF" : ThemeManager.hoverClearColor)
                ZIcon { visible: tb.icon !== ""; anchors.centerIn: parent; name: tb.icon; size: 20; color: "#FFFFFF" }
                ZText {
                    id: labelText
                    visible: tb.label !== ""
                    anchors.centerIn: parent
                    text: tb.label
                    color: "#FFFFFF"
                }
                MouseArea {
                    id: tbMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: tb.clicked()
                    ZTip {
                        shown: tbMouse.containsMouse && tb.tip !== ""
                        openDelay: 400
                        text: tb.tip
                    }
                }
            }

            Flickable {
                id: toolsFlick
                objectName: "imageViewerToolsFlick"
                visible: !root.multiSelect
                Layout.fillWidth: true
                Layout.preferredWidth: toolsStrip.implicitWidth
                Layout.minimumWidth: 0
                Layout.preferredHeight: Theme.dp(36)
                Layout.maximumWidth: toolsStrip.implicitWidth
                clip: true
                contentWidth: toolsStrip.implicitWidth
                contentHeight: Theme.dp(36)
                flickableDirection: Flickable.HorizontalFlick
                boundsBehavior: Flickable.StopAtBounds
                interactive: contentWidth > width

                Row {
                    id: toolsStrip
                    objectName: "imageViewerToolsStrip"
                    height: Theme.dp(36)
                    spacing: Theme.dp(4)

                    ToolButtonIcon { visible: !root.isVideo && !root.compactTools; icon: "zoom_out"; tip: I18n.t("Thu nhỏ (−)", "Zoom out (−)"); onClicked: root.zoomBy(0.8) }
                    ToolButtonIcon { visible: !root.isVideo && !root.compactTools; label: Math.round(root.zoom * 100) + "%"; tip: I18n.t("Vừa khung (0)", "Fit (0)"); onClicked: root.fitView(true) }
                    ToolButtonIcon { visible: !root.isVideo && !root.compactTools; icon: "zoom_in"; tip: I18n.t("Phóng to (+)", "Zoom in (+)"); onClicked: root.zoomBy(1.25) }
                    ToolButtonIcon { visible: !root.isVideo && !root.compactTools; icon: "rotate"; tip: I18n.t("Xoay (R)", "Rotate (R)"); onClicked: root.rotateBy(90) }
                    ToolSeparator { visible: !root.isVideo && !root.compactTools }
                    ToolButtonIcon {
                        visible: !root.isVideo
                        icon: "edit"
                        active: root.annotating
                        tip: root.annotating ? I18n.t("Ẩn thanh công cụ vẽ", "Hide drawing tools") : I18n.t("Vẽ & Ghi chú", "Annotate")
                        onClicked: root.annotating = !root.annotating
                    }
                    ToolButtonIcon {
                        objectName: "imageViewerReadTextButton"
                        visible: !root.isVideo && root.pictureText.supported
                        active: root.readingText
                        icon: "scan_text"
                        tip: I18n.t("Chọn và chép chữ, bảng trong ảnh (" + root.readTextShortcut + ")", "Select and copy text and tables in the picture (" + root.readTextShortcut + ")")
                        onClicked: root.toggleReadingText()
                    }
                    ToolButtonIcon {
                        visible: !root.isVideo
                        icon: "copy"
                        tip: root.strokeCount > 0 ? I18n.t("Sao chép ảnh kèm ghi chú (" + root.copyShortcut + ")", "Copy picture with notes (" + root.copyShortcut + ")") : I18n.t("Sao chép ảnh (" + root.copyShortcut + ")", "Copy picture (" + root.copyShortcut + ")")
                        onClicked: root.copyCurrentImage()
                    }
                    ToolSeparator { visible: !root.isVideo && !root.compactTools }
                    ToolButtonIcon {
                        visible: !root.isVideo && !root.compactTools
                        icon: "print"
                        tip: I18n.t("In ảnh (Ctrl+P)", "Print picture (Ctrl+P)")
                        onClicked: root.printCurrentImage()
                    }
                    ToolButtonIcon {
                        visible: ImageViewerState.composing
                        icon: "image"
                        tip: I18n.t("Đổi nền bản vẽ: chọn màu hoặc ảnh từ máy", "Change the drawing background: a colour or a picture from this computer")
                        onClicked: root.backgroundPopupOpen = true
                    }
                    ToolButtonIcon {
                        visible: ImageViewerState.composing
                        active: true
                        label: I18n.t("Thêm vào tin nhắn", "Add to message")
                        tip: I18n.t("Gửi bản vẽ kèm tin nhắn đang soạn", "Attach this drawing to the message you are writing")
                        onClicked: root.finishComposing()
                    }
                    ToolButtonIcon {
                        visible: root.count > 1
                        icon: "check"
                        active: ImageViewerState.selectionMode
                        tip: I18n.t("Chọn nhiều ảnh và video", "Select several pictures and videos")
                        onClicked: ImageViewerState.setSelectionMode(!ImageViewerState.selectionMode)
                    }
                    ToolButtonIcon {
                        icon: "download"
                        tip: root.isVideo ? I18n.t("Lưu video (Ctrl+S)", "Save video (Ctrl+S)")
                                          : I18n.t("Lưu ảnh (Ctrl+S)", "Save picture (Ctrl+S)")
                        onClicked: root.openSaveDialog()
                    }
                }
            }
            Flickable {
                id: multiFlick
                objectName: "imageViewerMultiFlick"
                visible: root.multiSelect
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                Layout.preferredWidth: multiTools.implicitWidth
                Layout.preferredHeight: Theme.dp(36)
                Layout.maximumWidth: multiTools.implicitWidth
                clip: true
                contentWidth: multiTools.implicitWidth
                contentHeight: Theme.dp(36)
                flickableDirection: Flickable.HorizontalFlick
                boundsBehavior: Flickable.StopAtBounds
                interactive: contentWidth > width

                Row {
                    id: multiTools
                    height: Theme.dp(36)
                    spacing: Theme.dp(4)

                    ZText {
                        width: implicitWidth
                        height: Theme.dp(36)
                        verticalAlignment: Text.AlignVCenter
                        text: I18n.t("Đã chọn " + ImageViewerState.selectedCount, "Selected " + ImageViewerState.selectedCount)
                        color: "#FFFFFF"
                        leftPadding: Theme.dp(6)
                        rightPadding: Theme.dp(6)
                    }
                    ToolButtonIcon {
                        objectName: "selectAllAction"
                        label: I18n.t("Chọn tất cả", "Select all")
                        tip: I18n.t("Chọn tất cả ảnh và video", "Select all pictures and videos")
                        onClicked: ImageViewerState.selectAll()
                    }
                    ToolButtonIcon {
                        objectName: "downloadSelectedAction"
                        label: I18n.t("Tải xuống (" + ImageViewerState.selectedCount + ")", "Download (" + ImageViewerState.selectedCount + ")")
                        tip: I18n.t("Tải các mục đã chọn về máy", "Download the selected items")
                        onClicked: root.downloadSelected()
                    }
                    ToolButtonIcon {
                        objectName: "clearSelectionAction"
                        label: I18n.t("Bỏ chọn", "Clear")
                        tip: I18n.t("Bỏ chọn tất cả", "Clear the selection")
                        onClicked: ImageViewerState.clearSelection()
                    }
                    ToolButtonIcon {
                        objectName: "doneSelectionAction"
                        active: true
                        label: I18n.t("Xong", "Done")
                        tip: I18n.t("Thoát chế độ chọn", "Leave selection mode")
                        onClicked: ImageViewerState.setSelectionMode(false)
                    }
                }
            }
            ToolButtonIcon { icon: "close"; tip: I18n.t("Đóng (Esc)", "Close (Esc)"); onClicked: { root.stopVideo(); ImageViewerState.close(); } }
        }
    }

    ListView {
        id: strip
        reuseItems: true
        visible: root.count > 1
        anchors.bottom: root.bottom
        anchors.bottomMargin: Theme.dp(12)
        anchors.horizontalCenter: root.horizontalCenter
        width: Math.min(root.width - Theme.dp(48), root.count * Theme.dp(64))
        height: Theme.dp(56)
        orientation: ListView.Horizontal
        spacing: Theme.dp(8)
        clip: true
        model: ImageViewerState.items
        currentIndex: ImageViewerState.index
        highlightMoveDuration: 150
        onCurrentIndexChanged: positionViewAtIndex(currentIndex, ListView.Contain)
        delegate: Rectangle {
            id: thumbTile
            required property ImageViewerEntry modelData
            required property int index
            width: Theme.dp(56)
            height: Theme.dp(56)
            radius: Theme.corner(6)
            color: "transparent"
            border.width: thumbTile.index === ImageViewerState.index ? 2 : 0
            border.color: "#FFFFFF"
            opacity: thumbTile.index === ImageViewerState.index ? 1.0 : 0.55
            Image {
                anchors.fill: parent
                anchors.margins: 2
                source: MediaSource.toSource(thumbTile.modelData.thumb !== "" ? thumbTile.modelData.thumb : thumbTile.modelData.url)
                fillMode: Image.PreserveAspectCrop
                asynchronous: true
                sourceSize.width: 112
                sourceSize.height: 112
            }
            Rectangle {
                visible: thumbTile.modelData.isVideo
                anchors.centerIn: parent
                width: Theme.dp(22)
                height: Theme.dp(22)
                radius: width / 2
                color: "#99000000"
                ZIcon { anchors.centerIn: parent; name: "play"; size: 12; color: "#FFFFFF" }
            }
            Rectangle {
                visible: ImageViewerState.isSelected(thumbTile.index)
                anchors.top: thumbTile.top
                anchors.right: thumbTile.right
                anchors.margins: Theme.dp(3)
                width: Theme.dp(18)
                height: Theme.dp(18)
                radius: width / 2
                color: Theme.zaloBlue
                ZIcon { anchors.centerIn: parent; name: "check"; size: 12; color: "#FFFFFF" }
            }
            MouseArea {
                anchors.fill: parent
                cursorShape: Qt.PointingHandCursor
                onClicked: function(mouse: MouseEvent): void { root.thumbClicked(thumbTile.index, mouse.modifiers); }
            }
        }
    }


    ZFilePicker {
        id: saveDialog
        title: root.isVideo ? I18n.t("Lưu video", "Save video") : I18n.t("Lưu ảnh", "Save picture")
        fileMode: ZFilePicker.SaveFile
        nameFilters: root.isVideo
            ? [I18n.t("Video (*.mp4 *.mov *.webm *.mkv *.m4v *.avi)", "Videos (*.mp4 *.mov *.webm *.mkv *.m4v *.avi)"),
               I18n.t("Tất cả tệp (*)", "All files (*)")]
            : [I18n.t("Hình ảnh (*.jpg *.jpeg *.png *.webp *.gif)", "Images (*.jpg *.jpeg *.png *.webp *.gif)"),
               I18n.t("Tất cả tệp (*)", "All files (*)")]
        onAccepted: {
            const destUrl = TextUtils.urlText(saveDialog.selectedFile);
            if (root.strokeCount > 0 && !root.isVideo) {
                root.pendingSaveDest = destUrl;
                const tempPath = ZaloClient.annotatedImageTempPath();
                annotationCanvas.exportAnnotatedImage("save", root.currentUrl, tempPath, root.pendingSaveDest, root.angle);
            } else if (!root.isVideo) {
                ZaloClient.savePhotoTo(root.currentUrl, destUrl);
            } else {
                ZaloClient.saveMediaTo(root.currentUrl, destUrl);
            }
        }
    }

    Rectangle {
        id: annotationBar
        anchors.top: topBar.bottom
        anchors.topMargin: Theme.dp(12)
        anchors.horizontalCenter: root.horizontalCenter
        z: 10
        visible: root.annotating && !root.isVideo
        height: Theme.dp(44)
        width: Math.min(root.width - Theme.dp(24), annotateRow.implicitWidth + Theme.dp(28))
        radius: height / 2
        clip: true
        color: "#E0141414"
        border.color: "#26FFFFFF"
        border.width: 1
        MouseArea { anchors.fill: parent }

        Flickable {
            id: annotateFlick
            anchors.fill: parent
            anchors.leftMargin: Theme.dp(14)
            anchors.rightMargin: Theme.dp(14)
            contentWidth: annotateRow.implicitWidth
            contentHeight: height
            clip: true
            flickableDirection: Flickable.HorizontalFlick
            boundsBehavior: Flickable.StopAtBounds
            interactive: contentWidth > width

            Row {
                id: annotateRow
                objectName: "imageViewerAnnotateRow"
                y: Math.round((annotateFlick.height - height) / 2)
                height: Theme.dp(32)
                spacing: Theme.dp(8)

                component AnnotateToolBtn: Rectangle {
                    id: atb
                    property string tool: ""
                    property string icon: ""
                    property string tip: ""
                    y: Math.round((annotateRow.height - height) / 2)
                    width: Theme.dp(32)
                    height: Theme.dp(32)
                    radius: width / 2
                    color: root.currentDrawTool === atb.tool ? Theme.zaloBlue : (atbMouse.containsMouse ? "#26FFFFFF" : ThemeManager.hoverClearColor)
                    ZIcon { anchors.centerIn: parent; name: atb.icon; size: 18; color: "#FFFFFF" }
                    MouseArea {
                        id: atbMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: root.currentDrawTool = atb.tool
                        ZTip {
                            shown: atbMouse.containsMouse && atb.tip !== ""
                            openDelay: 300
                            text: atb.tip
                        }
                    }
                }

                AnnotateToolBtn { tool: "pen"; icon: "edit"; tip: I18n.t("Bút vẽ tự do", "Freehand pen") }
                AnnotateToolBtn { tool: "rect"; icon: "window_maximize"; tip: I18n.t("Vẽ khung chữ nhật", "Rectangle frame") }
                AnnotateToolBtn { tool: "arrow"; icon: "call_made"; tip: I18n.t("Vẽ mũi tên", "Arrow") }
                AnnotateToolBtn { tool: "text"; icon: "format_text"; tip: I18n.t("Chèn chữ", "Text note") }

                Rectangle { y: Math.round((annotateRow.height - height) / 2); width: 1; height: Theme.dp(24); color: "#33FFFFFF" }

                ListModel {
                    id: swatchModel
                    ListElement { hex: "#FF3B30" }
                    ListElement { hex: "#FFCC00" }
                    ListElement { hex: "#34C759" }
                    ListElement { hex: "#007AFF" }
                    ListElement { hex: "#FFFFFF" }
                }

                Repeater {
                    model: swatchModel
                    delegate: Rectangle {
                        id: swatchBtn
                        required property string hex
                        y: Math.round((annotateRow.height - height) / 2)
                        width: Theme.dp(22)
                        height: Theme.dp(22)
                        radius: width / 2
                        color: swatchBtn.hex
                        border.color: swatchBtn.hex === root.drawHex ? "#FFFFFF" : "#4C000000"
                        border.width: swatchBtn.hex === root.drawHex ? 2 : 1
                        scale: swatchBtn.hex === root.drawHex ? 1.15 : 1.0
                        MouseArea {
                            anchors.fill: parent
                            cursorShape: Qt.PointingHandCursor
                            onClicked: root.drawHex = swatchBtn.hex
                        }
                    }
                }

                Rectangle { y: Math.round((annotateRow.height - height) / 2); width: 1; height: Theme.dp(24); color: "#33FFFFFF" }

                Rectangle {
                    y: Math.round((annotateRow.height - height) / 2)
                    width: Theme.dp(32)
                    height: Theme.dp(32)
                    radius: width / 2
                    color: undoMouse.containsMouse ? "#26FFFFFF" : ThemeManager.hoverClearColor
                    ZIcon { anchors.centerIn: parent; name: "undo"; size: 18; color: root.strokeCount > 0 ? "#FFFFFF" : "#777777" }
                    MouseArea {
                        id: undoMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        enabled: root.strokeCount > 0
                        cursorShape: enabled ? Qt.PointingHandCursor : Qt.ArrowCursor
                        onClicked: root.strokes.removeLast()
                        ZTip {
                            shown: undoMouse.containsMouse
                            openDelay: 300
                            text: I18n.t("Hoàn tác (" + root.undoShortcut + ")", "Undo (" + root.undoShortcut + ")")
                        }
                    }
                }

                Rectangle {
                    y: Math.round((annotateRow.height - height) / 2)
                    width: Theme.dp(32)
                    height: Theme.dp(32)
                    radius: width / 2
                    color: clearMouse.containsMouse ? "#26FFFFFF" : ThemeManager.hoverClearColor
                    ZIcon { anchors.centerIn: parent; name: "trash"; size: 18; color: root.strokeCount > 0 ? "#FFFFFF" : "#777777" }
                    MouseArea {
                        id: clearMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        enabled: root.strokeCount > 0
                        cursorShape: enabled ? Qt.PointingHandCursor : Qt.ArrowCursor
                        onClicked: {
                            root.currentStroke = null;
                            root.strokes.clear();
                        }
                        ZTip {
                            shown: clearMouse.containsMouse
                            openDelay: 300
                            text: I18n.t("Xóa toàn bộ nét vẽ", "Clear all drawings")
                        }
                    }
                }
            }
        }
    }

    ZConfirmDialog {
        id: textInputDialog
        property real targetX: 0
        property real targetY: 0
        maxWidth: 300
        title: I18n.t("Nhập ghi chú", "Enter note")
        okText: I18n.t("Thêm", "Add")
        onOpened: annotationField.forceActiveFocus()
        ZTextField {
            id: annotationField
            Layout.fillWidth: true
            placeholderText: I18n.t("Nội dung ghi chú...", "Note text...")
            onAccepted: textInputDialog.accept()
        }
        onAccepted: {
            root.pendingNote = TextUtils.trimmed(annotationField.text);
            if (!TextUtils.isBlank(root.pendingNote)) {
                const hex = root.drawHex;
                const posX = textInputDialog.targetX;
                const posY = textInputDialog.targetY;
                const strokes = root.strokes;
                strokes.appendText(hex, root.pendingNote, posX, posY);
            }
            annotationField.text = "";
        }
        onRejected: annotationField.text = ""
    }

    Loader {
        active: root.tableOpen
        sourceComponent: ImageTableSheet {
            reader: root.pictureText
            onClosed: root.tableOpen = false
        }
        onLoaded: (item as ImageTableSheet).open()
    }
}

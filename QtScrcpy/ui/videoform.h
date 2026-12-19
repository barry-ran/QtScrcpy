#ifndef VIDEOFORM_H
#define VIDEOFORM_H

#include <QPointer>
#include <QTimer>
#include <QWidget>

class QVariantAnimation;
class QToolButton;

#include "../QtScrcpyCore/include/QtScrcpyCore.h"

namespace Ui
{
    class videoForm;
}

class ToolForm;
class FileHandler;
class QYUVOpenGLWidget;
class QLabel;
class QComboBox;
class QPushButton;
class QShortcut;
class KeyMapEditor;
class MetalVideoWidget;
class VideoForm : public QWidget, public qsc::DeviceObserver
{
    Q_OBJECT
public:
    explicit VideoForm(bool framelessWindow = false, bool skin = true, bool showToolBar = true, int decodeMode = 0, QWidget *parent = 0);
    ~VideoForm();

    void staysOnTop(bool top = true);
    void updateShowSize(const QSize &newSize);
    void updateRender(int width, int height, uint8_t* dataY, uint8_t* dataU, uint8_t* dataV, int linesizeY, int linesizeU, int linesizeV);
    void setSerial(const QString& serial);
    QRect getGrabCursorRect();
    const QSize &frameSize();
    void resizeSquare();
    void removeBlackRect();
    void showFPS(bool show);
    void switchFullScreen();
    bool isHost();
    void closeAfterDisconnect();
    void restoreWindowGeometry(QRect geometry);
    bool prepareGroupedKeyMapInput();
    void suspendKeyMapInput();

signals:
    void manualCloseRequested();

private:
    void onFrame(int width, int height, uint8_t* dataY, uint8_t* dataU, uint8_t* dataV,
                 int linesizeY, int linesizeU, int linesizeV) override;
    // VideoToolbox Metal 路径帧回调（仅 macOS arm64）
    void onFrameMetal(void* cvPixelBuffer, int width, int height) override;
    void updateFPS(quint32 fps) override;
    void onVideoSessionChanged(const QSize &size, bool clientResized) override;
    void grabCursor(bool grab) override;

    void updateStyleSheet(bool vertical);
    QMargins getMargins(bool vertical);
    void initUI();

    void showToolForm(bool show = true, bool adjustWindowSize = true);
    void moveCenter();
    void installShortcut();
    void forwardKeyInput(QKeyEvent *event);
    void initKeyMapUi();
    void toggleKeyMapEditor();
    bool leaveKeyMapEditor();
    bool confirmDiscardKeyMap();
    void refreshKeyMapChoices();
    bool loadKeyMap(const QString &name, bool remember, QString *error);
    bool useKeyMap(const QString &name, const QByteArray &script, bool remember);
    void saveKeyMap();
    void syncKeyMapGeometry();
    void layoutKeyMapPanel(bool animate = false, bool preparing = false);
    void revealKeyMapPanel(bool opening);
    void setKeyMapPanelSide(bool left);
    void finishClosingKeyMapEditor();
    void activatePendingKeyMap(bool forwarded = false);
    void syncKeyMapOrientation();
    bool keyMapEditorOpen() const;
    QRect getScreenRect();
    // 窗口越界回收：显示器插拔后，若窗口落在任何屏幕的可用区域之外，
    // 将其移回主屏居中，避免成为看不见的"幽灵窗口"。
    void ensureOnScreen();
    // 是否与任一屏幕的可用区域有交集（含边界相交判定）
    bool isRectOnAnyScreen(const QRect &rect) const;

protected:
    void mousePressEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseDoubleClickEvent(QMouseEvent *event) override;
    void wheelEvent(QWheelEvent *event) override;
    bool event(QEvent *event) override;
    bool focusNextPrevChild(bool next) override;
#ifdef Q_OS_WIN32
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
    using NativeEventResult = qintptr;
#else
    using NativeEventResult = long;
#endif
    bool nativeEvent(const QByteArray &eventType, void *message, NativeEventResult *result) override;
#endif
    void keyPressEvent(QKeyEvent *event) override;
    void keyReleaseEvent(QKeyEvent *event) override;

    void paintEvent(QPaintEvent *) override;
    void showEvent(QShowEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;
    void closeEvent(QCloseEvent *event) override;
    void changeEvent(QEvent *event) override;
    bool eventFilter(QObject *watched, QEvent *event) override;

    void dragEnterEvent(QDragEnterEvent *event) override;
    void dragMoveEvent(QDragMoveEvent *event) override;
    void dragLeaveEvent(QDragLeaveEvent *event) override;
    void dropEvent(QDropEvent *event) override;

private:
    QSize aspectWindowSize(const QSize &size, bool widthDriven) const;
    void fitRestoredWindow();
    // 获取当前视频渲染 widget（OpenGL 或 Metal 容器）
    QWidget* videoWidget() const;
    // 是否使用 Metal 渲染路径
    bool isMetalMode() const;
#ifdef Q_OS_WIN32
    void updateWindowsMouseCapture();
    void releaseWindowsMouseCapture();
    void flushRelativeMouse();
    bool hasRelativeMouseCapture() const;

    QTimer m_relativeMouseTimer;
    QPointF m_relativeMouseDelta;
    WId m_rawMouseWindow = 0;
    bool m_nativeSizing = false;
    bool m_relativeMouse = false;
#endif
    bool m_mouseLookGrabbed = false;

    // ui
    Ui::videoForm *ui;
    QPointer<ToolForm> m_toolForm;
    QWidget *m_toolBarContainer = nullptr;
    bool m_toolBarVisible = false;
    QPointer<QWidget> m_loadingWidget;
    QPointer<QYUVOpenGLWidget> m_videoWidget;

    // Metal 渲染路径（仅 macOS arm64）
    QPointer<MetalVideoWidget> m_metalWidget;

    QPointer<QLabel> m_fpsLabel;

    //inside member
    QSize m_frameSize;
    QSize m_normalSize;
    bool m_wasMaximizedBeforeFullScreen = false;
    bool isFullScreen() const;
#ifdef Q_OS_WIN32
    bool setMaximizedFullScreen(bool enabled);
    bool m_nativeMaximizedFullScreen = false;
    qintptr m_maximizedWindowStyle = 0;
    QRect m_maximizedWindowFrame;
#endif
    QPoint m_dragPosition;
    Qt::MouseButtons m_ignoredMarginButtons;
    float m_widthHeightRatio = 0.5f;
    bool m_skin = true;
    QPoint m_fullScreenBeforePos;
    QString m_serial;
    int m_decodeMode = 0;
    bool m_metalFirstFrame = true;  // Metal 首次帧标记
    bool m_flexDisplay = false;
    bool m_preventAutoResize = false;
    QTimer m_flexResizeTimer;
    QSize m_pendingDisplaySize;

    QWidget *m_keyMapPane = nullptr;
    QWidget *m_keyMapButtonGroup = nullptr;
    QWidget *m_keyMapSideSlot = nullptr;
    QRect m_keyMapBeforeSideDock;
    QRect m_keyMapExpandedGeometry;
    QWidget *m_keyMapTransition = nullptr;
    QPushButton *m_keyMapButton = nullptr;
    QPushButton *m_keyMapTyping = nullptr;
    QToolButton *m_keyMapSideButton = nullptr;
    QShortcut *m_keyMapShortcut = nullptr;
    QComboBox *m_keyMapChoice = nullptr;
    QPushButton *m_keyMapSave = nullptr;
    KeyMapEditor *m_keyMapEditor = nullptr;
    QString m_keyMapName;
    QByteArray m_loadedKeyMap;
    bool m_newKeyMap = false;
    bool m_controlSwitch = false;
    bool m_controlSwitchPressed = false;
    bool m_resumeKeyMap = false;
    bool m_activateKeyMap = false;
    bool m_hasVideoFrame = false;
    bool m_deviceDisconnected = false;
    bool m_keyMapOnLeft = false;
    bool m_keyMapClosing = false;
    QVariantAnimation *m_keyMapReveal = nullptr;
    qreal m_keyMapRevealProgress = 0;
    bool m_keyMapLabelsOnly = false;
    bool m_keyMapOrientationAllowed = true;
    QSize m_frameSizeBeforeEditor;

    //Whether to display the toolbar when connecting a device.
    bool show_toolbar = true;
};

#endif // VIDEOFORM_H

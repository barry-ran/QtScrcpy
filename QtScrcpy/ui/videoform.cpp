// #include <QDesktopWidget>
#include <QCoreApplication>
#include <QFileInfo>
#include <QLabel>
#include <QMessageBox>
#include <QMimeData>
#include <QMouseEvent>
#include <QPainter>
#include <QScreen>
#include <QScrollArea>
#include <QScrollBar>
#include <QShortcut>
#include <QStyle>
#include <QStyleOption>
#include <QTimer>
#include <QWindow>
#include <QtMath>
#include <QtWidgets/QHBoxLayout>

#if defined(Q_OS_WIN32)
#include <Windows.h>
#if QT_VERSION < QT_VERSION_CHECK(6, 0, 0)
#include <QtPlatformHeaders/QWindowsWindowFunctions>
#endif
#endif

#include "config.h"
#include "iconhelper.h"
#include "qyuvopenglwidget.h"
#include "toolform.h"
#include "mousetap/mousetap.h"
#include "ui_videoform.h"
#include "videoform.h"
#include "../groupcontroller/groupcontroller.h"

#ifdef Q_OS_MACOS
#include "metalvideowindow.h"
#endif

#ifdef Q_OS_WIN32
namespace {
QPointer<VideoForm> windowsMouseOwner;
QPointer<VideoForm> windowsClipOwner;
constexpr int relativeMouseIntervalMs = 4;
}
#endif

VideoForm::VideoForm(bool framelessWindow, bool skin, bool showToolbar, int decodeMode, QWidget *parent) : QWidget(parent), ui(new Ui::videoForm), m_skin(skin), m_decodeMode(decodeMode)
{
    ui->setupUi(this);
#ifdef Q_OS_WIN32
    m_relativeMouseTimer.setSingleShot(true);
    m_relativeMouseTimer.setTimerType(Qt::PreciseTimer);
    m_relativeMouseTimer.setInterval(relativeMouseIntervalMs);
    connect(&m_relativeMouseTimer, &QTimer::timeout, this, &VideoForm::flushRelativeMouse);
#endif
    m_flexResizeTimer.setSingleShot(true);
    m_flexResizeTimer.setInterval(300);
    connect(&m_flexResizeTimer, &QTimer::timeout, this, [this]() {
        auto device = qsc::IDeviceManage::getInstance().getDevice(m_serial);
        if (device && device->isFlexDisplay() && !m_pendingDisplaySize.isEmpty()) {
            device->resizeDisplay(m_pendingDisplaySize);
        }
    });
    initUI();
    this->show_toolbar = showToolbar;
    if (showToolbar) {
        // Add the toolbar before the first device-size calculation so its width
        // is reserved beside the full, uncropped phone image.
        showToolForm(true, false);
    }
    installShortcut();
    updateShowSize(size());
    bool vertical = size().height() > size().width();
    if (m_skin) {
        updateStyleSheet(vertical);
    }
    if (framelessWindow) {
        setWindowFlags(windowFlags() | Qt::FramelessWindowHint);
    }

    // 监听显示器增删：副屏被拔掉时，位于该屏幕上的窗口会变成"幽灵窗口"
    // （坐标仍在已断开的屏幕区域）。这里在屏幕配置变化后做一次越界检查，
    // 必要时把窗口移回主屏。延迟执行是为了等 Qt/系统完成屏幕布局更新。
    //
    // Windows 上 screenRemoved 的触发时机与屏幕布局更新并不完全同步，
    // 因此做多次延迟重试，确保在布局稳定后仍能完成回收。
    connect(qApp, &QGuiApplication::screenAdded, this, [this]() {
        QTimer::singleShot(300, this, [this]() { ensureOnScreen(); });
        QTimer::singleShot(1000, this, [this]() { ensureOnScreen(); });
    });
    connect(qApp, &QGuiApplication::screenRemoved, this, [this]() {
        QTimer::singleShot(300, this, [this]() { ensureOnScreen(); });
        QTimer::singleShot(1000, this, [this]() { ensureOnScreen(); });
        QTimer::singleShot(2000, this, [this]() { ensureOnScreen(); });
    });
}

VideoForm::~VideoForm()
{
#ifdef Q_OS_WIN32
    releaseWindowsMouseCapture();
#endif
    delete ui;
}

bool VideoForm::isMetalMode() const
{
#ifdef Q_OS_MACOS
    return !m_metalWidget.isNull();
#else
    return false;
#endif
}

QWidget* VideoForm::videoWidget() const
{
#ifdef Q_OS_MACOS
    if (isMetalMode()) {
        return m_metalWidget.data();
    }
#endif
    return m_videoWidget.data();
}

void VideoForm::initUI()
{
    if (m_skin) {
        QPixmap phone;
        if (phone.load(":/res/phone.png")) {
            m_widthHeightRatio = 1.0f * phone.width() / phone.height();
        }

#ifndef Q_OS_MACOS
        // mac下去掉标题栏影响showfullscreen
        // 去掉标题栏
        setWindowFlags(windowFlags() | Qt::FramelessWindowHint);
        // 根据图片构造异形窗口
        setAttribute(Qt::WA_TranslucentBackground);
#endif
    }

#ifdef Q_OS_MACOS
    // Apple Silicon: 使用 VideoToolbox + Metal 渲染
    if (m_decodeMode == 1) {
        m_metalWidget = new MetalVideoWidget();
        ui->keepRatioWidget->setWidget(m_metalWidget);

        // FPS label 作为 Metal widget 的子控件
        m_fpsLabel = new QLabel(m_metalWidget);
    } else
#endif
    {
        // OpenGL 路径（原有逻辑）
        m_videoWidget = new QYUVOpenGLWidget();
        m_videoWidget->hide();
        ui->keepRatioWidget->setWidget(m_videoWidget);

        // FPS label 作为 OpenGL widget 的子控件
        m_fpsLabel = new QLabel(m_videoWidget);
    }

    ui->keepRatioWidget->setWidthHeightRatio(m_widthHeightRatio);

    QFont ft;
    ft.setPointSize(15);
    ft.setWeight(QFont::Light);
    ft.setBold(true);
    m_fpsLabel->setFont(ft);
    m_fpsLabel->move(5, 15);
    m_fpsLabel->setMinimumWidth(100);
    m_fpsLabel->setStyleSheet(R"(QLabel {color: #00FF00;})");

    setMouseTracking(true);
    if (m_videoWidget) {
        m_videoWidget->setMouseTracking(true);
    }
    ui->keepRatioWidget->setMouseTracking(true);
}

QRect VideoForm::getGrabCursorRect()
{
    QRect rc;
    QWidget *vw = videoWidget();
#if defined(Q_OS_WIN32)
    POINT origin = {};
    const auto nativeWindow = reinterpret_cast<HWND>(internalWinId());
    if (!vw || !nativeWindow || !ClientToScreen(nativeWindow, &origin)) {
        return rc;
    }
    // The origin is already in native screen coordinates. Scale only the
    // child geometry, so monitors can have different scale factors and origins.
    const qreal ratio = vw->devicePixelRatioF();
    const QPoint topLeft = QPoint(origin.x, origin.y) + vw->mapTo(this, QPoint()) * ratio;
    const QSize size = vw->size() * ratio;
    rc = QRect(topLeft, size);
    if (size.width() > 20 && size.height() > 20) {
        rc.adjust(10, 10, -10, -10);
    }
#elif defined(Q_OS_MACOS)
    rc = vw->geometry();
    rc.setTopLeft(ui->keepRatioWidget->mapToGlobal(rc.topLeft()));
    rc.setBottomRight(ui->keepRatioWidget->mapToGlobal(rc.bottomRight()));

    rc.setX(rc.x() + 10);
    rc.setY(rc.y() + 10);
    rc.setWidth(rc.width() - 20);
    rc.setHeight(rc.height() - 20);
#elif defined(Q_OS_LINUX)
    rc = QRect(ui->keepRatioWidget->mapToGlobal(vw->pos()), vw->size());
    // high dpi support -- taken from the WIN32 section and untested
    rc.setTopLeft(rc.topLeft() * vw->devicePixelRatioF());
    rc.setBottomRight(rc.bottomRight() * vw->devicePixelRatioF());

    rc.setX(rc.x() + 10);
    rc.setY(rc.y() + 10);
    rc.setWidth(rc.width() - 20);
    rc.setHeight(rc.height() - 20);
#endif
    return rc;
}

const QSize &VideoForm::frameSize()
{
    return m_frameSize;
}

void VideoForm::resizeSquare()
{
    QRect screenRect = getScreenRect();
    if (screenRect.isEmpty()) {
        qWarning() << "getScreenRect is empty";
        return;
    }
    resize(screenRect.height(), screenRect.height());
}

void VideoForm::removeBlackRect()
{
    QSize videoSize = ui->keepRatioWidget->goodSize();
    if (!videoSize.isEmpty()) {

        resize(videoSize);
    }
}

void VideoForm::showFPS(bool show)
{
    if (!m_fpsLabel) {
        return;
    }
    m_fpsLabel->setVisible(show);
}

void VideoForm::updateRender(int width, int height, uint8_t* dataY, uint8_t* dataU, uint8_t* dataV, int linesizeY, int linesizeU, int linesizeV)
{
    if (isMetalMode()) {
        // Metal 路径不通过此方法渲染，使用 onFrameMetal
        return;
    }

    if (!m_videoWidget) {
        return;
    }

    if (m_videoWidget->isHidden()) {
        if (m_loadingWidget) {
            m_loadingWidget->close();
        }
        m_videoWidget->show();
    }

    if (!m_flexDisplay) {
        updateShowSize(QSize(width, height));
    } else {
        if (keyMapEditorOpen() && m_frameSize != QSize(width, height) && height > 0) {
            ui->keepRatioWidget->setWidthHeightRatio(float(width) / height);
        }
        if (m_frameSize != QSize(width, height)) {
            m_frameSize = QSize(width, height);
            syncKeyMapOrientation();
        }
    }
    m_videoWidget->setFrameSize(QSize(width, height));
    m_videoWidget->updateTextures(dataY, dataU, dataV, linesizeY, linesizeU, linesizeV);
    if (!m_hasVideoFrame) {
        m_hasVideoFrame = true;
        syncKeyMapGeometry();
        activatePendingKeyMap();
    }
}

void VideoForm::setSerial(const QString &serial)
{
    m_serial = serial;
    auto device = qsc::IDeviceManage::getInstance().getDevice(m_serial);
    m_flexDisplay = device && device->isFlexDisplay();
    if (m_flexDisplay) {
        ui->keepRatioWidget->setWidthHeightRatio(-1.0f);
    }
    if (m_toolForm) {
        m_toolForm->setSerial(m_serial);
    }
    setWindowOpacity(Config::getInstance().videoWindowOpacity(m_serial) / 100.0);
    initKeyMapUi();
}

void VideoForm::showToolForm(bool show, bool adjustWindowSize)
{
    const bool visibilityChanged = m_toolBarVisible != show;
    const QSize videoSize = ui->keepRatioWidget->goodSize();
    if (!m_toolForm) {
        m_toolForm = new ToolForm(this);
        m_toolForm->setSerial(m_serial);
        auto *scroll = new QScrollArea(this);
        scroll->setFocusPolicy(Qt::NoFocus);
        scroll->horizontalScrollBar()->setFocusPolicy(Qt::NoFocus);
        scroll->verticalScrollBar()->setFocusPolicy(Qt::NoFocus);
        scroll->setFrameShape(QFrame::NoFrame);
        scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        scroll->setWidgetResizable(true);
        scroll->setWidget(m_toolForm);
        scroll->setFixedWidth(m_toolForm->minimumSizeHint().width() + scroll->verticalScrollBar()->sizeHint().width());
        m_toolBarContainer = scroll;
        ui->displayLayout->addWidget(scroll);
        scroll->installEventFilter(this);
        for (auto *child : scroll->findChildren<QWidget *>()) {
            child->installEventFilter(this);
        }
    }
    const int toolBarWidth = m_toolBarContainer->width();
    m_toolBarContainer->setVisible(show);
    m_toolBarVisible = show;

    if (visibilityChanged && adjustWindowSize && !isFullScreen() && !keyMapEditorOpen() && !videoSize.isEmpty()) {
        const QRect screenRect = getScreenRect();
        const QMargins margins = layout()->contentsMargins();
        int displayWidth = videoSize.width();
        int displayHeight = videoSize.height();
        const int reservedWidth = show ? toolBarWidth : 0;
        const int maxDisplayWidth = screenRect.width() - margins.left() - margins.right() - reservedWidth;
        if (maxDisplayWidth > 0 && displayWidth > maxDisplayWidth) {
            const qreal scale = qreal(maxDisplayWidth) / displayWidth;
            displayWidth = maxDisplayWidth;
            displayHeight = qMax(1, qRound(displayHeight * scale));
        }

        const int requiredWidth = displayWidth + margins.left() + margins.right() + reservedWidth;
        const int requiredHeight = displayHeight + margins.top() + margins.bottom();
        int targetWidth = show ? qMax(width() + toolBarWidth, requiredWidth)
                               : qMax(width() - toolBarWidth, requiredWidth);
        int targetHeight = qMax(height(), requiredHeight);
        if (!screenRect.isEmpty()) {
            targetWidth = qMin(targetWidth, screenRect.width());
            targetHeight = qMin(targetHeight, screenRect.height());
        }
        resize(targetWidth, targetHeight);

        if (!screenRect.isEmpty()) {
            QPoint target = pos();
            target.setX(qBound(screenRect.left(), target.x(), screenRect.right() + 1 - width()));
            target.setY(qBound(screenRect.top(), target.y(), screenRect.bottom() + 1 - height()));
            move(target);
        }
    }

    syncKeyMapGeometry();
}

void VideoForm::moveCenter()
{
    QRect screenRect = getScreenRect();
    if (screenRect.isEmpty()) {
        qWarning() << "getScreenRect is empty";
        return;
    }
    // 窗口居中
    move(screenRect.center() - QRect(0, 0, size().width(), size().height()).center());
}

bool VideoForm::isRectOnAnyScreen(const QRect &rect) const
{
    const QList<QScreen *> screens = QGuiApplication::screens();
    for (QScreen *screen : screens) {
        if (!screen) {
            continue;
        }
        // 用 intersects 而非 contains：窗口只要有一部分可见就认为在屏内，
        // 允许用户把窗口放在屏幕边缘（部分露出）的情况。
        if (screen->availableGeometry().intersects(rect)) {
            return true;
        }
    }
    return false;
}

void VideoForm::ensureOnScreen()
{
    // 全屏状态下由系统接管，不必干预
    if (isFullScreen()) {
        return;
    }

    // 使用 frameGeometry 而非 geometry：前者包含窗口边框，
    // 更能反映窗口真实占用的屏幕区域。
    const QRect curRect = frameGeometry();
    if (isRectOnAnyScreen(curRect)) {
        return;
    }

    // 当前窗口已完全落在所有屏幕之外（典型场景：副屏被拔掉后
    // 窗口坐标仍停留在已断开的屏幕区域）。移回主屏并居中。
    //
    // 注意：此处不能直接调用 moveCenter()。因为 getScreenRect() 会优先
    // 取窗口当前所属的 QScreen，而窗口此时正位于已失效的屏幕区域，
    // 可能得到错误的目标位置。因此这里显式取主屏的可用区域来计算。
    qWarning() << "window is off-screen, moving back to primary screen. rect =" << curRect;

    QScreen *primary = QGuiApplication::primaryScreen();
    if (!primary) {
        qWarning() << "no primary screen available, skip off-screen recovery";
        return;
    }

    const QRect avail = primary->availableGeometry();
    if (avail.isEmpty()) {
        return;
    }

    const QPoint target = avail.center() - QRect(0, 0, size().width(), size().height()).center();
    move(target);
    qWarning() << "window recovered to" << target;
}

void VideoForm::installShortcut()
{
    QShortcut *shortcut = nullptr;

    // switchFullScreen
    shortcut = new QShortcut(QKeySequence("Ctrl+f"), this);
    shortcut->setAutoRepeat(false);
    connect(shortcut, &QShortcut::activated, this, [this]() {
        auto device = qsc::IDeviceManage::getInstance().getDevice(m_serial);
        if (!device) {
            return;
        }
        switchFullScreen();
    });

    // resizeSquare
    shortcut = new QShortcut(QKeySequence("Ctrl+g"), this);
    shortcut->setAutoRepeat(false);
    connect(shortcut, &QShortcut::activated, this, [this]() { resizeSquare(); });

    // removeBlackRect
    shortcut = new QShortcut(QKeySequence("Ctrl+w"), this);
    shortcut->setAutoRepeat(false);
    connect(shortcut, &QShortcut::activated, this, [this]() { removeBlackRect(); });

    // postGoHome
    shortcut = new QShortcut(QKeySequence("Ctrl+h"), this);
    shortcut->setAutoRepeat(false);
    connect(shortcut, &QShortcut::activated, this, [this]() {
        auto device = qsc::IDeviceManage::getInstance().getDevice(m_serial);
        if (!device) {
            return;
        }
        device->postGoHome();
    });

    // postGoBack
    shortcut = new QShortcut(QKeySequence("Ctrl+b"), this);
    shortcut->setAutoRepeat(false);
    connect(shortcut, &QShortcut::activated, this, [this]() {
        auto device = qsc::IDeviceManage::getInstance().getDevice(m_serial);
        if (!device) {
            return;
        }
        device->postGoBack();
    });

    // postAppSwitch
    shortcut = new QShortcut(QKeySequence("Ctrl+s"), this);
    shortcut->setAutoRepeat(false);
    connect(shortcut, &QShortcut::activated, this, [this]() {
        auto device = qsc::IDeviceManage::getInstance().getDevice(m_serial);
        if (!device) {
            return;
        }
        emit device->postAppSwitch();
    });

    // postGoMenu
    shortcut = new QShortcut(QKeySequence("Ctrl+m"), this);
    shortcut->setAutoRepeat(false);
    connect(shortcut, &QShortcut::activated, this, [this]() {
        auto device = qsc::IDeviceManage::getInstance().getDevice(m_serial);
        if (!device) {
            return;
        }
        device->postGoMenu();
    });

    // postVolumeUp
    shortcut = new QShortcut(QKeySequence("Ctrl+up"), this);
    connect(shortcut, &QShortcut::activated, this, [this]() {
        auto device = qsc::IDeviceManage::getInstance().getDevice(m_serial);
        if (!device) {
            return;
        }
        emit device->postVolumeUp();
    });

    // postVolumeDown
    shortcut = new QShortcut(QKeySequence("Ctrl+down"), this);
    connect(shortcut, &QShortcut::activated, this, [this]() {
        auto device = qsc::IDeviceManage::getInstance().getDevice(m_serial);
        if (!device) {
            return;
        }
        emit device->postVolumeDown();
    });

    // postPower
    shortcut = new QShortcut(QKeySequence("Ctrl+p"), this);
    shortcut->setAutoRepeat(false);
    connect(shortcut, &QShortcut::activated, this, [this]() {
        auto device = qsc::IDeviceManage::getInstance().getDevice(m_serial);
        if (!device) {
            return;
        }
        emit device->postPower();
    });

    shortcut = new QShortcut(QKeySequence("Ctrl+o"), this);
    shortcut->setAutoRepeat(false);
    connect(shortcut, &QShortcut::activated, this, [this]() {
        auto device = qsc::IDeviceManage::getInstance().getDevice(m_serial);
        if (!device) {
            return;
        }
        emit device->setDisplayPower(false);
    });

    // expandNotificationPanel
    shortcut = new QShortcut(QKeySequence("Ctrl+n"), this);
    shortcut->setAutoRepeat(false);
    connect(shortcut, &QShortcut::activated, this, [this]() {
        auto device = qsc::IDeviceManage::getInstance().getDevice(m_serial);
        if (!device) {
            return;
        }
        emit device->expandNotificationPanel();
    });

    shortcut = new QShortcut(QKeySequence("Ctrl+Alt+n"), this);
    shortcut->setAutoRepeat(false);
    connect(shortcut, &QShortcut::activated, this, [this]() {
        auto device = qsc::IDeviceManage::getInstance().getDevice(m_serial);
        if (device) {
            device->expandSettingsPanel();
        }
    });

    shortcut = new QShortcut(QKeySequence("Ctrl+r"), this);
    shortcut->setAutoRepeat(false);
    connect(shortcut, &QShortcut::activated, this, [this]() {
        auto device = qsc::IDeviceManage::getInstance().getDevice(m_serial);
        if (device) {
            device->rotateDevice();
        }
    });

    // collapsePanel
    shortcut = new QShortcut(QKeySequence("Ctrl+Shift+n"), this);
    shortcut->setAutoRepeat(false);
    connect(shortcut, &QShortcut::activated, this, [this]() {
        auto device = qsc::IDeviceManage::getInstance().getDevice(m_serial);
        if (!device) {
            return;
        }
        emit device->collapsePanel();
    });

    // copy
    shortcut = new QShortcut(QKeySequence("Ctrl+c"), this);
    shortcut->setAutoRepeat(false);
    connect(shortcut, &QShortcut::activated, this, [this]() {
        auto device = qsc::IDeviceManage::getInstance().getDevice(m_serial);
        if (!device) {
            return;
        }
        emit device->postCopy();
    });

    // cut
    shortcut = new QShortcut(QKeySequence("Ctrl+x"), this);
    shortcut->setAutoRepeat(false);
    connect(shortcut, &QShortcut::activated, this, [this]() {
        auto device = qsc::IDeviceManage::getInstance().getDevice(m_serial);
        if (!device) {
            return;
        }
        emit device->postCut();
    });

    // clipboardPaste
    shortcut = new QShortcut(QKeySequence("Ctrl+v"), this);
    shortcut->setAutoRepeat(false);
    connect(shortcut, &QShortcut::activated, this, [this]() {
        auto device = qsc::IDeviceManage::getInstance().getDevice(m_serial);
        if (!device) {
            return;
        }
        emit device->setDeviceClipboard();
    });

    // setDeviceClipboard
    shortcut = new QShortcut(QKeySequence("Ctrl+Shift+v"), this);
    shortcut->setAutoRepeat(false);
    connect(shortcut, &QShortcut::activated, this, [this]() {
        auto device = qsc::IDeviceManage::getInstance().getDevice(m_serial);
        if (!device) {
            return;
        }
        emit device->clipboardPaste();
    });
}

QRect VideoForm::getScreenRect()
{
    QRect screenRect;
    QScreen *screen = QGuiApplication::primaryScreen();
    QWidget *win = window();
    if (win) {
        QWindow *winHandle = win->windowHandle();
        if (winHandle) {
            screen = winHandle->screen();
        }
    }

    if (screen) {
        screenRect = screen->availableGeometry();
    }
    return screenRect;
}

void VideoForm::updateStyleSheet(bool vertical)
{
    if (vertical) {
        setStyleSheet(R"(
                 #videoForm {
                     border-image: url(:/image/videoform/phone-v.png) 150px 65px 85px 65px;
                     border-width: 150px 65px 85px 65px;
                 }
                 )");
    } else {
        setStyleSheet(R"(
                 #videoForm {
                     border-image: url(:/image/videoform/phone-h.png) 65px 85px 65px 150px;
                     border-width: 65px 85px 65px 150px;
                 }
                 )");
    }
    layout()->setContentsMargins(getMargins(vertical));
}

QMargins VideoForm::getMargins(bool vertical)
{
    QMargins margins;
    if (vertical) {
        margins = QMargins(10, 68, 12, 62);
    } else {
        margins = QMargins(68, 12, 62, 10);
    }
    return margins;
}

void VideoForm::updateShowSize(const QSize &newSize)
{
    if (newSize.isEmpty()) {
        return;
    }
    if (keyMapEditorOpen()) {
        if (m_frameSize != newSize) {
            m_frameSize = newSize;
            syncKeyMapOrientation();
            m_widthHeightRatio = float(newSize.width()) / newSize.height();
            ui->keepRatioWidget->setWidthHeightRatio(m_widthHeightRatio);
        }
        return;
    }
    if (m_frameSize != newSize) {
        m_frameSize = newSize;
        syncKeyMapOrientation();

        m_widthHeightRatio = 1.0f * newSize.width() / newSize.height();
        ui->keepRatioWidget->setWidthHeightRatio(m_widthHeightRatio);

        bool vertical = m_widthHeightRatio < 1.0f ? true : false;
        if (isMaximized()) {
            if (m_skin) {
                updateStyleSheet(vertical);
            }
            syncKeyMapGeometry();
            return;
        }
        QSize showSize = newSize;
        QRect screenRect = getScreenRect();
        if (screenRect.isEmpty()) {
            qWarning() << "getScreenRect is empty";
            return;
        }
        const QMargins margins = m_skin ? getMargins(vertical) : layout()->contentsMargins();
        const int toolBarWidth = m_toolBarVisible && m_toolBarContainer ? m_toolBarContainer->width() : 0;
        if (vertical) {
            const int maxHeight = qMax(1, screenRect.height() - 200 - margins.top() - margins.bottom());
            const int maxWidth = qMax(1, screenRect.width() - toolBarWidth - margins.left() - margins.right());
            showSize.setHeight(qMin(newSize.height(), qMin(maxHeight, int(maxWidth / m_widthHeightRatio))));
            showSize.setWidth(qMax(1, int(showSize.height() * m_widthHeightRatio)));
        } else {
            const int maxWidth = qMax(1, screenRect.width() / 2 - toolBarWidth - margins.left() - margins.right());
            showSize.setWidth(qMin(newSize.width(), maxWidth));
            showSize.setHeight(qMax(1, int(showSize.width() / m_widthHeightRatio)));
        }

        if (isFullScreen() && qsc::IDeviceManage::getInstance().getDevice(m_serial)) {
            switchFullScreen();
        }

        if (m_skin) {
            QMargins m = getMargins(vertical);
            showSize.setWidth(showSize.width() + m.left() + m.right());
            showSize.setHeight(showSize.height() + m.top() + m.bottom());
        }
        if (m_toolBarVisible && m_toolBarContainer) {
            showSize.setWidth(showSize.width() + m_toolBarContainer->width());
        }

        if (!isMaximized() && showSize != size()) {
            resize(showSize);
            if (m_skin) {
                updateStyleSheet(vertical);
            }
            moveCenter();
        }
    }
}

void VideoForm::onVideoSessionChanged(const QSize &size, bool clientResized)
{
    if (m_flexDisplay) {
        m_frameSize = size;
        syncKeyMapOrientation();
        m_preventAutoResize = clientResized;
        const float ratio = !size.isEmpty() && keyMapEditorOpen() ? float(size.width()) / size.height() : -1.0f;
        ui->keepRatioWidget->setWidthHeightRatio(ratio);
        return;
    }
    // clientResized is only meaningful for flex display. Normal display
    // rotations must retain the longstanding auto-resize behavior.
    m_preventAutoResize = false;
    updateShowSize(size);
}

bool VideoForm::isFullScreen() const
{
#ifdef Q_OS_WIN32
    if (m_nativeMaximizedFullScreen) return true;
#endif
    return QWidget::isFullScreen();
}

#ifdef Q_OS_WIN32
bool VideoForm::setMaximizedFullScreen(bool enabled)
{
    const auto window = reinterpret_cast<HWND>(winId());
    constexpr UINT flags = SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED;
    if (!enabled) {
        if (!m_nativeMaximizedFullScreen) return false;
        m_nativeMaximizedFullScreen = false;
        const QRect frame = m_maximizedWindowFrame;
        SetWindowLongPtr(window, GWL_STYLE, m_maximizedWindowStyle);
        SetWindowPos(window, nullptr, frame.x(), frame.y(), frame.width(), frame.height(), flags);
        return true;
    }

    RECT frame{};
    MONITORINFO monitor{};
    monitor.cbSize = sizeof(monitor);
    if (!GetWindowRect(window, &frame)
        || !GetMonitorInfo(MonitorFromWindow(window, MONITOR_DEFAULTTONEAREST), &monitor)) {
        return false;
    }
    m_maximizedWindowFrame = QRect(frame.left, frame.top, frame.right - frame.left, frame.bottom - frame.top);
    m_maximizedWindowStyle = GetWindowLongPtr(window, GWL_STYLE);
    // Keep WS_MAXIMIZE and the Qt window state throughout the borderless transition.
    m_nativeMaximizedFullScreen = true;
    SetWindowLongPtr(window, GWL_STYLE, m_maximizedWindowStyle & ~(WS_CAPTION | WS_THICKFRAME));
    const RECT &bounds = monitor.rcMonitor;
    if (!SetWindowPos(window, nullptr, bounds.left, bounds.top, bounds.right - bounds.left,
                      bounds.bottom - bounds.top, flags)) {
        setMaximizedFullScreen(false);
        return false;
    }
    return true;
}
#endif

void VideoForm::switchFullScreen()
{
    if (isFullScreen()) {
        if (m_wasMaximizedBeforeFullScreen) {
            ui->keepRatioWidget->setFitInside(true);
#ifdef Q_OS_WIN32
            if (!setMaximizedFullScreen(false))
#endif
                setWindowState((windowState() & ~Qt::WindowFullScreen) | Qt::WindowMaximized);
        }
        // 横屏全屏铺满全屏，恢复时，恢复保持宽高比
        if (m_widthHeightRatio > 1.0f) {
            ui->keepRatioWidget->setWidthHeightRatio(m_widthHeightRatio);
        }

        if (!m_wasMaximizedBeforeFullScreen) {
            showNormal();
            resize(m_normalSize);
            move(m_fullScreenBeforePos);
        }
        syncKeyMapGeometry();

#ifdef Q_OS_MACOS
        //setWindowFlags(windowFlags() | Qt::FramelessWindowHint);
        //show();
#endif
        if (m_skin) {
            updateStyleSheet(m_frameSize.height() > m_frameSize.width());
        }
        showToolForm(this->show_toolbar, false);
#ifdef Q_OS_WIN32
        ::SetThreadExecutionState(ES_CONTINUOUS);
#endif
    } else {
        // 横屏全屏铺满全屏，不保持宽高比
        if (m_widthHeightRatio > 1.0f) {
            ui->keepRatioWidget->setWidthHeightRatio(-1.0f);
        }

        // record current size before fullscreen, it will be used to rollback size after exit fullscreen.
        m_wasMaximizedBeforeFullScreen = isMaximized();
        m_normalSize = size();

        m_fullScreenBeforePos = pos();
        // 这种临时增加标题栏再全屏的方案会导致收不到mousemove事件，导致setmousetrack失效
        // mac fullscreen must show title bar
#ifdef Q_OS_MACOS
        //setWindowFlags(windowFlags() & ~Qt::FramelessWindowHint);
#endif
        showToolForm(false, false);
        if (m_skin) {
            layout()->setContentsMargins(0, 0, 0, 0);
        }
#if defined(Q_OS_WIN32) && QT_VERSION < QT_VERSION_CHECK(6, 0, 0)
        // Keep OpenGL fullscreen composited when Windows displays a system overlay.
        QWindowsWindowFunctions::setHasBorderInFullScreen(windowHandle(), true);
#endif
        bool nativeFullScreen = false;
#ifdef Q_OS_WIN32
        if (m_wasMaximizedBeforeFullScreen) {
            ui->keepRatioWidget->setFitInside(false);
            nativeFullScreen = setMaximizedFullScreen(true);
        }
#endif
        if (!nativeFullScreen && m_wasMaximizedBeforeFullScreen) {
            setWindowState(windowState() | Qt::WindowFullScreen);
        } else if (!nativeFullScreen) {
            showFullScreen();
        }
#if defined(Q_OS_WIN32) && QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
        const auto hwnd = reinterpret_cast<HWND>(winId());
        if (!nativeFullScreen) {
            SetWindowLongPtr(hwnd, GWL_STYLE, GetWindowLongPtr(hwnd, GWL_STYLE) | WS_BORDER);
            SetWindowPos(hwnd, nullptr, 0, 0, 0, 0,
                         SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
        }
#endif

        // 全屏状态禁止电脑休眠、息屏
#ifdef Q_OS_WIN32
        ::SetThreadExecutionState(ES_CONTINUOUS | ES_SYSTEM_REQUIRED | ES_DISPLAY_REQUIRED);
#endif
    }
}

bool VideoForm::isHost()
{
    if (!m_toolForm) {
        return false;
    }
    return m_toolForm->isHost();
}

void VideoForm::updateFPS(quint32 fps)
{
    if (!m_fpsLabel) {
        return;
    }
    m_fpsLabel->setText(QString("FPS:%1").arg(fps));
}

void VideoForm::grabCursor(bool grab)
{
    m_mouseLookGrabbed = grab;
    syncKeyMapGeometry();
#ifdef Q_OS_WIN32
    updateWindowsMouseCapture();
#else
    QRect rc = getGrabCursorRect();
    MouseTap::getInstance()->enableMouseEventTap(rc, grab);
#endif
}

#ifdef Q_OS_WIN32
void VideoForm::updateWindowsMouseCapture()
{
    const WId window = internalWinId();
    if (!m_mouseLookGrabbed || !window || !isVisible() || !isActiveWindow() || keyMapEditorOpen()) {
        releaseWindowsMouseCapture();
        return;
    }

    const QRect bounds = getGrabCursorRect();
    if (!bounds.isEmpty()) {
        MouseTap::getInstance()->enableMouseEventTap(bounds, true);
        windowsClipOwner = this;
    } else if (windowsClipOwner == this) {
        MouseTap::getInstance()->enableMouseEventTap({}, false);
        windowsClipOwner.clear();
    }

    if (windowsMouseOwner == this && m_rawMouseWindow == window) {
        return;
    }
    // One registration per mouse device class in the process. Keep standard
    // mouse messages enabled for button, wheel and absolute-input handling.
    const RAWINPUTDEVICE mouse{0x01, 0x02, 0, reinterpret_cast<HWND>(window)};
    if (RegisterRawInputDevices(&mouse, 1, sizeof(mouse))) {
        const auto previous = windowsMouseOwner;
        windowsMouseOwner = this;
        if (previous && previous != this) {
            previous->releaseWindowsMouseCapture();
        }
        m_rawMouseWindow = window;
    } else if (windowsMouseOwner == this) {
        const RAWINPUTDEVICE removeMouse{0x01, 0x02, RIDEV_REMOVE, nullptr};
        RegisterRawInputDevices(&removeMouse, 1, sizeof(removeMouse));
        windowsMouseOwner.clear();
        m_rawMouseWindow = 0;
        m_relativeMouse = false;
        m_relativeMouseTimer.stop();
        m_relativeMouseDelta = {};
    }
}

void VideoForm::releaseWindowsMouseCapture()
{
    if (windowsMouseOwner == this) {
        const RAWINPUTDEVICE mouse{0x01, 0x02, RIDEV_REMOVE, nullptr};
        RegisterRawInputDevices(&mouse, 1, sizeof(mouse));
        windowsMouseOwner.clear();
    }
    if (windowsClipOwner == this) {
        MouseTap::getInstance()->enableMouseEventTap({}, false);
        windowsClipOwner.clear();
    }
    m_rawMouseWindow = 0;
    m_relativeMouse = false;
    m_relativeMouseTimer.stop();
    m_relativeMouseDelta = {};
}

bool VideoForm::hasRelativeMouseCapture() const
{
    return windowsMouseOwner == this && m_relativeMouse && isVisible() && isActiveWindow()
        && GetForegroundWindow() == reinterpret_cast<HWND>(m_rawMouseWindow) && !keyMapEditorOpen();
}

void VideoForm::flushRelativeMouse()
{
    const QPointF delta = m_relativeMouseDelta;
    m_relativeMouseDelta = {};
    QWidget *vw = videoWidget();
    if (delta.isNull() || !hasRelativeMouseCapture() || !vw || !vw->isVisible()) {
        return;
    }
    if (const auto device = qsc::IDeviceManage::getInstance().getDevice(m_serial)) {
        device->mouseLookDelta(delta, m_frameSize, vw->size());
    }
}

bool VideoForm::nativeEvent(const QByteArray &eventType, void *message, NativeEventResult *result)
{
    auto *msg = static_cast<MSG *>(message);
    if (msg && (msg->message == WM_ENTERSIZEMOVE || msg->message == WM_EXITSIZEMOVE)) {
        if (msg->message == WM_EXITSIZEMOVE && !m_nativeSizing) {
            QTimer::singleShot(0, this, &VideoForm::fitRestoredWindow);
        }
        m_nativeSizing = false;
    }
    if (msg && msg->message == WM_SIZING && msg->lParam && !m_flexDisplay
        && !keyMapEditorOpen() && !isMaximized() && !isFullScreen() && m_widthHeightRatio > 0) {
        RECT outer{}, client{};
        if (GetWindowRect(msg->hwnd, &outer) && GetClientRect(msg->hwnd, &client)) {
            auto &proposed = *reinterpret_cast<RECT *>(msg->lParam);
            const int frameWidth = (outer.right - outer.left) - client.right;
            const int frameHeight = (outer.bottom - outer.top) - client.bottom;
            const int width = proposed.right - proposed.left;
            const int height = proposed.bottom - proposed.top;
            const auto edge = msg->wParam;
            const bool left = edge == WMSZ_LEFT || edge == WMSZ_TOPLEFT || edge == WMSZ_BOTTOMLEFT;
            const bool top = edge == WMSZ_TOP || edge == WMSZ_TOPLEFT || edge == WMSZ_TOPRIGHT;
            const bool horizontalSide = edge == WMSZ_LEFT || edge == WMSZ_RIGHT;
            const bool verticalSide = edge == WMSZ_TOP || edge == WMSZ_BOTTOM;
            const bool widthDriven = horizontalSide || (!verticalSide && m_widthHeightRatio >= 1.0f);
            m_nativeSizing = true;
            const qreal scale = devicePixelRatioF();
            const QSize logical(qRound((width - frameWidth) / scale), qRound((height - frameHeight) / scale));
            const QSize fitted = aspectWindowSize(logical, widthDriven);
            const int fittedWidth = qRound(fitted.width() * scale) + frameWidth;
            const int fittedHeight = qRound(fitted.height() * scale) + frameHeight;
            if (verticalSide) {
                proposed.left += (width - fittedWidth) / 2;
            } else if (left) {
                proposed.left = proposed.right - fittedWidth;
            }
            if (horizontalSide) {
                proposed.top += (height - fittedHeight) / 2;
            } else if (top) {
                proposed.top = proposed.bottom - fittedHeight;
            }
            proposed.right = proposed.left + fittedWidth;
            proposed.bottom = proposed.top + fittedHeight;
            if (result) {
                *result = TRUE;
            }
            return true;
        }
    }
    if (!msg || msg->message != WM_INPUT || windowsMouseOwner != this
        || msg->hwnd != reinterpret_cast<HWND>(m_rawMouseWindow)) {
        return QWidget::nativeEvent(eventType, message, result);
    }

    const auto inputCode = GET_RAWINPUT_CODE_WPARAM(msg->wParam);
    if (inputCode == RIM_INPUT && m_mouseLookGrabbed && isVisible() && isActiveWindow()
        && msg->hwnd == GetForegroundWindow() && !keyMapEditorOpen()) {
        RAWINPUT packet = {};
        UINT size = sizeof(packet);
        const auto read = GetRawInputData(reinterpret_cast<HRAWINPUT>(msg->lParam), RID_INPUT,
                                          &packet, &size, sizeof(RAWINPUTHEADER));
        if (read == sizeof(packet) && packet.header.dwType == RIM_TYPEMOUSE) {
            const auto &mouse = packet.data.mouse;
            if (mouse.usFlags & MOUSE_MOVE_ABSOLUTE) {
                m_relativeMouseTimer.stop();
                flushRelativeMouse();
                m_relativeMouse = false;
            } else if (mouse.lLastX || mouse.lLastY) {
                m_relativeMouse = true;
                m_relativeMouseDelta += QPointF(mouse.lLastX, mouse.lLastY);
                if (!m_relativeMouseTimer.isActive()) {
                    m_relativeMouseTimer.start();
                }
            }
        }
    }

    // Foreground WM_INPUT requires default Win32 cleanup even when handled.
    if (inputCode == RIM_INPUT) {
        DefWindowProcW(msg->hwnd, msg->message, msg->wParam, msg->lParam);
    }
    if (result) {
        *result = 0;
    }
    return true;
}
#endif

void VideoForm::onFrame(int width, int height, uint8_t *dataY, uint8_t *dataU, uint8_t *dataV, int linesizeY, int linesizeU, int linesizeV)
{
    updateRender(width, height, dataY, dataU, dataV, linesizeY, linesizeU, linesizeV);
}

void VideoForm::onFrameMetal(void *cvPixelBuffer, int width, int height)
{
#ifdef Q_OS_MACOS
    if (!m_metalWidget || !cvPixelBuffer) {
        return;
    }

    if (m_metalFirstFrame) {
        m_metalFirstFrame = false;
        if (m_loadingWidget) {
            m_loadingWidget->close();
        }
        ui->keepRatioWidget->updateGeometry();
    }

    updateShowSize(QSize(width, height));
    m_metalWidget->renderFrame((CVPixelBufferRef)cvPixelBuffer, width, height);
    if (!m_hasVideoFrame) {
        m_hasVideoFrame = true;
        syncKeyMapGeometry();
        activatePendingKeyMap();
    }
#else
    Q_UNUSED(cvPixelBuffer);
    Q_UNUSED(width);
    Q_UNUSED(height);
#endif
}

void VideoForm::staysOnTop(bool top)
{
    bool needShow = false;
    if (isVisible()) {
        needShow = true;
    }
    setWindowFlag(Qt::WindowStaysOnTopHint, top);

    if (needShow) {
        show();
    }
}

void VideoForm::mousePressEvent(QMouseEvent *event)
{
    m_controlSwitchPressed = false;
    if (keyMapEditorOpen()) {
        event->accept();
        return;
    }
#ifdef Q_OS_WIN32
    flushRelativeMouse();
#endif
    QWidget *vw = videoWidget();
    const bool overVideo = vw && vw->rect().contains(vw->mapFrom(this, event->pos()));
    m_ignoredMarginButtons &= ~Qt::MouseButtons(event->button());
    if (!overVideo && (isMaximized() || isFullScreen())) {
        m_ignoredMarginButtons |= event->button();
        event->accept();
        return;
    }
    if (overVideo) {
        setFocus(Qt::MouseFocusReason);
    }

    auto device = qsc::IDeviceManage::getInstance().getDevice(m_serial);
    if (event->button() == Qt::MiddleButton) {
        if (device && !device->isCurrentCustomKeymap()) {
            device->postGoHome();
            return;
        }
    }

    if (event->button() == Qt::RightButton) {
        if (device && !device->isCurrentCustomKeymap()) {
            device->postGoBack();
            return;
        }
    }

#if (QT_VERSION < QT_VERSION_CHECK(6, 0, 0))
        QPointF localPos = event->localPos();
        QPointF globalPos = event->globalPos();
#else
        QPointF localPos = event->position();
        QPointF globalPos = event->globalPosition();
#endif

    if (overVideo) {
        if (!device) {
            return;
        }
        QPointF mappedPos = vw->mapFrom(this, localPos.toPoint());
        QMouseEvent newEvent(event->type(), mappedPos, globalPos, event->button(), event->buttons(), event->modifiers());
        emit device->mouseEvent(&newEvent, m_frameSize, vw->size());

        // debug keymap pos
        if (event->button() == Qt::LeftButton) {
            qreal x = localPos.x() / vw->size().width();
            qreal y = localPos.y() / vw->size().height();
            QString posTip = QString(R"("pos": {"x": %1, "y": %2})").arg(x).arg(y);
            qInfo() << posTip.toStdString().c_str();
        }
    } else {
        if (event->button() == Qt::LeftButton) {
            m_dragPosition = globalPos.toPoint() - frameGeometry().topLeft();
            event->accept();
        }
    }
}

void VideoForm::mouseReleaseEvent(QMouseEvent *event)
{
    if (m_ignoredMarginButtons.testFlag(event->button())) {
        m_ignoredMarginButtons &= ~Qt::MouseButtons(event->button());
        event->accept();
        return;
    }
    if (keyMapEditorOpen()) {
        event->accept();
        return;
    }
#ifdef Q_OS_WIN32
    flushRelativeMouse();
#endif
    auto device = qsc::IDeviceManage::getInstance().getDevice(m_serial);
    if (m_dragPosition.isNull()) {
        if (!device) {
            return;
        }
#if (QT_VERSION < QT_VERSION_CHECK(6, 0, 0))
        QPointF localPos = event->localPos();
        QPointF globalPos = event->globalPos();
#else
        QPointF localPos = event->position();
        QPointF globalPos = event->globalPosition();
#endif
        QWidget *vw = videoWidget();
        if (!vw) {
            return;
        }

        // local check
        QPointF local = vw->mapFrom(this, localPos.toPoint());
        if (local.x() < 0) {
            local.setX(0);
        }
        if (local.x() > vw->width()) {
            local.setX(vw->width());
        }
        if (local.y() < 0) {
            local.setY(0);
        }
        if (local.y() > vw->height()) {
            local.setY(vw->height());
        }
        QMouseEvent newEvent(event->type(), local, globalPos, event->button(), event->buttons(), event->modifiers());
        emit device->mouseEvent(&newEvent, m_frameSize, vw->size());
    } else {
        m_dragPosition = QPoint(0, 0);
    }
}

void VideoForm::mouseMoveEvent(QMouseEvent *event)
{
    if (keyMapEditorOpen()) {
        event->accept();
        return;
    }
    if (m_ignoredMarginButtons & event->buttons()) {
        event->accept();
        return;
    }
#ifdef Q_OS_WIN32
    if (hasRelativeMouseCapture()) {
        event->accept();
        return;
    }
#endif
#if (QT_VERSION < QT_VERSION_CHECK(6, 0, 0))
        QPointF localPos = event->localPos();
        QPointF globalPos = event->globalPos();
#else
        QPointF localPos = event->position();
        QPointF globalPos = event->globalPosition();
#endif
    auto device = qsc::IDeviceManage::getInstance().getDevice(m_serial);
    QWidget *vw = videoWidget();
    if (vw && vw->rect().contains(vw->mapFrom(this, event->pos()))) {
        if (!device) {
            return;
        }
        QPointF mappedPos = vw->mapFrom(this, localPos.toPoint());
        QMouseEvent newEvent(event->type(), mappedPos, globalPos, event->button(), event->buttons(), event->modifiers());
        if (isActiveWindow()) {
            device->setCustomKeymapCursorActive(true);
        }
        emit device->mouseEvent(&newEvent, m_frameSize, vw->size());
    } else if (!m_dragPosition.isNull()) {
        if (!isMaximized() && !isFullScreen() && (event->buttons() & Qt::LeftButton)) {
            move(globalPos.toPoint() - m_dragPosition);
            event->accept();
        }
    }
}

void VideoForm::mouseDoubleClickEvent(QMouseEvent *event)
{
    if (keyMapEditorOpen()) {
        event->accept();
        return;
    }
    auto device = qsc::IDeviceManage::getInstance().getDevice(m_serial);
    QWidget *vw = videoWidget();
    const bool overVideo = vw && vw->rect().contains(vw->mapFrom(this, event->pos()));
    if (!overVideo) {
        if (isMaximized() || isFullScreen()) {
            m_ignoredMarginButtons |= event->button();
            event->accept();
            return;
        }
        if (event->button() == Qt::LeftButton && vw) {
            removeBlackRect();
        }
    }

    if (event->button() == Qt::RightButton && device && !device->isCurrentCustomKeymap()) {
        emit device->postBackOrScreenOn(event->type() == QEvent::MouseButtonPress);
    }

    if (overVideo) {
        if (!device) {
            return;
        }
#if (QT_VERSION < QT_VERSION_CHECK(6, 0, 0))
        QPointF localPos = event->localPos();
        QPointF globalPos = event->globalPos();
#else
        QPointF localPos = event->position();
        QPointF globalPos = event->globalPosition();
#endif
        QPointF mappedPos = vw->mapFrom(this, localPos.toPoint());
        QMouseEvent newEvent(event->type(), mappedPos, globalPos, event->button(), event->buttons(), event->modifiers());
        emit device->mouseEvent(&newEvent, m_frameSize, vw->size());
    }
}

void VideoForm::wheelEvent(QWheelEvent *event)
{
    if (keyMapEditorOpen()) {
        event->accept();
        return;
    }
    auto device = qsc::IDeviceManage::getInstance().getDevice(m_serial);
    QWidget *vw = videoWidget();
    if (!vw) {
        return;
    }
#if QT_VERSION >= QT_VERSION_CHECK(5, 15, 0)
    if (vw->rect().contains(vw->mapFrom(this, event->position().toPoint()))) {
        if (!device) {
            return;
        }
        QPointF pos = vw->mapFrom(this, event->position().toPoint());
        QWheelEvent wheelEvent(
            pos, event->globalPosition(), event->pixelDelta(), event->angleDelta(), event->buttons(), event->modifiers(), event->phase(), event->inverted());
#else
    if (vw->rect().contains(vw->mapFrom(this, event->pos()))) {
        if (!device) {
            return;
        }
        QPointF pos = vw->mapFrom(this, event->pos());

        QWheelEvent wheelEvent(
            pos, event->globalPosF(), event->pixelDelta(), event->angleDelta(), event->delta(), event->orientation(),
            event->buttons(), event->modifiers(), event->phase(), event->source(), event->inverted());
#endif
        emit device->wheelEvent(&wheelEvent, m_frameSize, vw->size());
    }
}

bool VideoForm::event(QEvent *event)
{
    if (m_controlSwitchPressed && event->type() == QEvent::ShortcutOverride
        && static_cast<QKeyEvent *>(event)->key() != Qt::Key_Control
        && !static_cast<QKeyEvent *>(event)->isAutoRepeat()) {
        m_controlSwitchPressed = false;
    }
    const bool handled = QWidget::event(event);
#ifdef Q_OS_WIN32
    if (m_mouseLookGrabbed
        && (event->type() == QEvent::Move || event->type() == QEvent::Resize || event->type() == QEvent::WinIdChange
            || event->type() == QEvent::Show || event->type() == QEvent::Hide || event->type() == QEvent::ActivationChange
            || event->type() == QEvent::WindowStateChange)) {
        updateWindowsMouseCapture();
    }
#endif
    return handled;
}

void VideoForm::keyPressEvent(QKeyEvent *event)
{
    if (event->key() == Qt::Key_VolumeDown || event->key() == Qt::Key_VolumeUp
        || event->key() == Qt::Key_VolumeMute || event->key() == Qt::Key_MonBrightnessUp
        || event->key() == Qt::Key_MonBrightnessDown) {
        event->ignore();
        return;
    }
    if (keyMapEditorOpen()) {
        event->accept();
        return;
    }
    if (m_controlSwitch && event->key() == Qt::Key_Control) {
        if (!event->isAutoRepeat()) {
            const auto otherModifiers = Qt::AltModifier | Qt::MetaModifier;
            m_controlSwitchPressed = !(event->modifiers() & otherModifiers);
        }
        event->accept();
        return;
    }
    if (!event->isAutoRepeat()) m_controlSwitchPressed = false;
    if (Qt::Key_Escape == event->key() && !event->isAutoRepeat() && isFullScreen()) {
        switchFullScreen();
    }
    forwardKeyInput(event);
}

bool VideoForm::focusNextPrevChild(bool next)
{
    // QWidget otherwise handles Tab as focus traversal before keyPressEvent.
    return keyMapEditorOpen() && QWidget::focusNextPrevChild(next);
}

void VideoForm::keyReleaseEvent(QKeyEvent *event)
{
    if (event->key() == Qt::Key_VolumeDown || event->key() == Qt::Key_VolumeUp
        || event->key() == Qt::Key_VolumeMute || event->key() == Qt::Key_MonBrightnessUp
        || event->key() == Qt::Key_MonBrightnessDown) {
        event->ignore();
        return;
    }
    if (keyMapEditorOpen()) {
        event->accept();
        return;
    }
    if (m_controlSwitch && event->key() == Qt::Key_Control) {
        if (!event->isAutoRepeat() && m_controlSwitchPressed) {
            m_controlSwitchPressed = false;
            // Dispatch on release so Ctrl shortcuts can cancel the pending switch.
            QKeyEvent switchPress(QEvent::KeyPress, Qt::Key_Control, Qt::ControlModifier);
            forwardKeyInput(&switchPress);
        }
        event->accept();
        return;
    }
    forwardKeyInput(event);
}

void VideoForm::forwardKeyInput(QKeyEvent *event)
{
    auto device = qsc::IDeviceManage::getInstance().getDevice(m_serial);
    if (!device) {
        return;
    }
#ifdef Q_OS_WIN32
    flushRelativeMouse();
#endif
    if (isActiveWindow()) {
        device->setCustomKeymapCursorActive(true);
    }
    QWidget *vw = videoWidget();
    const QSize widgetSize = vw ? vw->size() : m_frameSize;
    emit device->keyEvent(event, m_frameSize, widgetSize);
}

void VideoForm::paintEvent(QPaintEvent *paint)
{
    Q_UNUSED(paint)
    QStyleOption opt;
#if (QT_VERSION < QT_VERSION_CHECK(6, 0, 0))
    opt.init(this);
#else
    opt.initFrom(this);
#endif
    QPainter p(this);
    style()->drawPrimitive(QStyle::PE_Widget, &opt, &p, this);
}

void VideoForm::showEvent(QShowEvent *event)
{
    Q_UNUSED(event)
    // 窗口每次显示时先做一次越界检查，处理"上次退出时窗口位于副屏、
    // 本次启动副屏已不存在"导致窗口出现在屏幕外的情况。
    //
    // Dialog::onDeviceConnected 会先 setGeometry(savedRect) 再 show()，
    // 因此这里能捕获到从配置中恢复出来的屏外坐标。
    ensureOnScreen();
    // 窗口显示后 Qt 仍可能根据尺寸/边框策略再做一次位置调整，
    // 故稍后复查一次，确保最终位置落在屏内。
    QTimer::singleShot(300, this, [this]() { ensureOnScreen(); });
    if (!isFullScreen() && this->show_toolbar) {
        QTimer::singleShot(500, this, [this](){
            showToolForm(this->show_toolbar, false);
        });
    }
}

void VideoForm::resizeEvent(QResizeEvent *event)
{
    Q_UNUSED(event)
    syncKeyMapGeometry();
    if (keyMapEditorOpen()) {
        return;
    }
    if (m_flexDisplay) {
        m_pendingDisplaySize = ui->keepRatioWidget->size();
        if (!m_pendingDisplaySize.isEmpty()) {
            m_flexResizeTimer.start();
        }
        return;
    }
    if (isMaximized() || isFullScreen()) {
        return;
    }

    if (m_widthHeightRatio <= 0.0f) {
        return;
    }
#ifdef Q_OS_WIN32
    if (m_nativeSizing) {
        return;
    }
#endif
    const QSize current = size();
    const QSize fitted = aspectWindowSize(current, m_widthHeightRatio >= 1.0f);
    // Some window managers round the framed size by a logical pixel.
    if (qAbs(current.width() - fitted.width()) > 1
        || qAbs(current.height() - fitted.height()) > 1) {
        QTimer::singleShot(0, this, [this, current]() {
#ifdef Q_OS_WIN32
            if (m_nativeSizing) {
                return;
            }
#endif
            if (size() == current) {
                fitRestoredWindow();
            }
        });
    }
}

QSize VideoForm::aspectWindowSize(const QSize &size, bool widthDriven) const
{
    const QMargins margins = layout()->contentsMargins();
    const int toolbarWidth = m_toolBarVisible && m_toolBarContainer ? m_toolBarContainer->width() : 0;
    const int extraWidth = margins.left() + margins.right() + toolbarWidth;
    const int extraHeight = margins.top() + margins.bottom();
    const QSize minimum = minimumSize().expandedTo(minimumSizeHint());
    const int minWidth = qMax(1, minimum.width() - extraWidth);
    const int minHeight = qMax(1, minimum.height() - extraHeight);
    if (widthDriven) {
        const int width = qMax(size.width() - extraWidth, qMax(minWidth, qCeil(minHeight * m_widthHeightRatio)));
        return QSize(width + extraWidth, qMax(1, qRound(width / m_widthHeightRatio)) + extraHeight);
    }
    const int height = qMax(size.height() - extraHeight, qMax(minHeight, qCeil(minWidth / m_widthHeightRatio)));
    return QSize(qMax(1, qRound(height * m_widthHeightRatio)) + extraWidth, height + extraHeight);
}

void VideoForm::closeEvent(QCloseEvent *event)
{
    if (keyMapEditorOpen() && !m_deviceDisconnected && !confirmDiscardKeyMap()) {
        event->ignore();
        return;
    }
    auto device = qsc::IDeviceManage::getInstance().getDevice(m_serial);
    if (!device) {
        return;
    }
    const bool maximized = isFullScreen() ? m_wasMaximizedBeforeFullScreen
                                         : windowState().testFlag(Qt::WindowMaximized);
    const QRect restored = normalGeometry();
    QRect saved = restored.isValid() ? restored : geometry();
    Config::getInstance().setRect(device->getSerial(), saved, maximized);
    if (!m_deviceDisconnected) {
        emit manualCloseRequested();
        device->disconnectDevice();
    }
}

void VideoForm::closeAfterDisconnect()
{
    m_deviceDisconnected = true;
    close();
}

void VideoForm::restoreWindowGeometry(QRect geometry)
{
    if (!m_flexDisplay && m_widthHeightRatio > 0.0f) {
        const QSize available = getScreenRect().size();
        const QSize bounded = available.isEmpty() ? geometry.size() : geometry.size().boundedTo(available);
        QSize fitted = aspectWindowSize(bounded, m_widthHeightRatio >= 1.0f);
        if (fitted.width() > bounded.width() || fitted.height() > bounded.height()) {
            fitted = aspectWindowSize(bounded, m_widthHeightRatio < 1.0f);
        }
        geometry.setSize(fitted);
    }

    if (geometry != this->geometry()) {
        setGeometry(geometry);
    }
}

void VideoForm::fitRestoredWindow()
{
    if (m_flexDisplay || m_widthHeightRatio <= 0.0f || keyMapEditorOpen()
        || isFullScreen() || isMaximized() || isMinimized()) {
        return;
    }

    QRect restored = geometry();
    const QMargins margins = layout()->contentsMargins();
    const int toolbarWidth = m_toolBarVisible && m_toolBarContainer ? m_toolBarContainer->width() : 0;
    const QSize decorations(margins.left() + margins.right() + toolbarWidth,
                            margins.top() + margins.bottom());
    QSize video = restored.size() - decorations;
    // The system restores the old rectangle even when the phone rotated while
    // maximized. Transfer its long dimension to the current video orientation.
    if (video.width() != video.height() && (video.width() > video.height()) != (m_widthHeightRatio >= 1.0f)) {
        video.transpose();
        restored.setSize(video + decorations);
    }
    restoreWindowGeometry(restored);
}

void VideoForm::changeEvent(QEvent *event)
{
    QWidget::changeEvent(event);
    if (event->type() == QEvent::WindowStateChange) {
        m_dragPosition = {};
        ui->keepRatioWidget->setFitInside(isMaximized() && !isFullScreen());
        syncKeyMapGeometry();
        const auto oldState = static_cast<QWindowStateChangeEvent *>(event)->oldState();
        if (!isMaximized() && !isFullScreen() && (oldState & (Qt::WindowMaximized | Qt::WindowFullScreen))) {
            QTimer::singleShot(0, this, &VideoForm::fitRestoredWindow);
        }
    }
    if (event->type() != QEvent::ActivationChange) {
        return;
    }
    const bool active = isActiveWindow();
    if (auto device = qsc::IDeviceManage::getInstance().getDevice(m_serial)) {
        device->setCustomKeymapCursorActive(active);
    }
    if (!m_hasVideoFrame || !m_keyMapPane) {
        return;
    }
    if (active) {
        activatePendingKeyMap();
    } else {
        m_controlSwitchPressed = false;
        if (!keyMapEditorOpen()) {
            suspendKeyMapInput();
            if (isHost()) {
                GroupController::instance().suspendFollowerKeyMaps(m_serial);
            }
        }
    }
}

bool VideoForm::eventFilter(QObject *watched, QEvent *event)
{
    const auto type = event->type();
    if (m_toolBarContainer && (type == QEvent::ShortcutOverride || type == QEvent::KeyPress || type == QEvent::KeyRelease)) {
        auto *widget = qobject_cast<QWidget *>(watched);
        auto *key = static_cast<QKeyEvent *>(event);
        if (widget && widget->window() == this && key->key() == Qt::Key_Space
            && (widget == m_toolBarContainer || m_toolBarContainer->isAncestorOf(widget))) {
            if (type == QEvent::KeyPress) keyPressEvent(key);
            if (type == QEvent::KeyRelease) keyReleaseEvent(key);
            key->accept();
            return true;
        }
    }
    if (watched == videoWidget() && (event->type() == QEvent::Resize || event->type() == QEvent::Move)) {
        syncKeyMapGeometry();
    }
    return QWidget::eventFilter(watched, event);
}

void VideoForm::dragEnterEvent(QDragEnterEvent *event)
{
    if (!keyMapEditorOpen()) {
        event->acceptProposedAction();
    }
}

void VideoForm::dragMoveEvent(QDragMoveEvent *event)
{
    Q_UNUSED(event)
}

void VideoForm::dragLeaveEvent(QDragLeaveEvent *event)
{
    Q_UNUSED(event)
}

void VideoForm::dropEvent(QDropEvent *event)
{
    if (keyMapEditorOpen()) {
        event->ignore();
        return;
    }
    auto device = qsc::IDeviceManage::getInstance().getDevice(m_serial);
    if (!device) {
        return;
    }
    const QMimeData *qm = event->mimeData();
    QList<QUrl> urls = qm->urls();

    for (const QUrl &url : urls) {
        QString file = url.toLocalFile();
        QFileInfo fileInfo(file);

        if (!fileInfo.exists()) {
            QMessageBox::warning(this, "QtScrcpy", tr("file does not exist"), QMessageBox::Ok);
            continue;
        }

        if (fileInfo.isFile() && fileInfo.suffix() == "apk") {
            emit device->installApkRequest(file);
            continue;
        }
        emit device->pushFileRequest(file, Config::getInstance().getPushFilePath() + fileInfo.fileName());
    }
}

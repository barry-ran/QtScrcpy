#include "barcodeconfigdialog.h"
#include "ui_barcodeconfigdialog.h"

#include <QCursor>
#include <QLabel>
#include <QMessageBox>
#include <QMouseEvent>
#include <QKeyEvent>
#include <QPainter>
#include <QPushButton>
#include <QScreen>
#include <QStyle>
#include <QTimer>
#include <QVBoxLayout>
#include <QHBoxLayout>

BarcodeConfigDialog::BarcodeConfigDialog(const BarcodeConfig &config, QWidget *parent,
                                         const QPixmap &previewFrame, BarcodeFrameProvider frameProvider)
    : QDialog(parent), ui(new Ui::BarcodeConfigDialog), m_frameProvider(frameProvider),
      m_region(config.region()), m_useRegion(config.useRegion), m_previewFrame(previewFrame)
{
    ui->setupUi(this);
    ui->enabledCheck->setChecked(config.enabled);
    ui->modeBox->setCurrentIndex(qBound(0, config.scanMode, 2));
    ui->soundCheck->setChecked(config.soundEnabled);
    ui->onTopCheck->setChecked(config.windowOnTop);
    ui->formatBox->setCurrentIndex(qBound(0, config.formatMode, 2));
    ui->useRegionCheck->setChecked(config.useRegion);
    ui->appendEnterCheck->setChecked(config.appendEnter);
    ui->restoreFocusCheck->setChecked(config.restoreFocus);
    ui->intervalSpin->setValue(config.repeatIntervalMs);
    ui->confirmSpin->setValue(qBound(1, config.confirmCount, 10));
    updateRegionText();
    updateControls();
}

BarcodeConfigDialog::~BarcodeConfigDialog()
{
    delete ui;
}

BarcodeConfig BarcodeConfigDialog::config() const
{
    BarcodeConfig cfg;
    cfg.enabled = ui->enabledCheck->isChecked();
    cfg.scanMode = ui->modeBox->currentIndex();
    cfg.soundEnabled = ui->soundCheck->isChecked();
    cfg.windowOnTop = ui->onTopCheck->isChecked();
    cfg.formatMode = ui->formatBox->currentIndex();
    cfg.useRegion = ui->useRegionCheck->isChecked();
    cfg.setRegion(m_region);
    cfg.appendEnter = ui->appendEnterCheck->isChecked();
    cfg.restoreFocus = ui->restoreFocusCheck->isChecked();
    cfg.repeatIntervalMs = ui->intervalSpin->value();
    cfg.confirmCount = ui->confirmSpin->value();
    return cfg;
}

void BarcodeConfigDialog::updateControls()
{
    bool on = ui->enabledCheck->isChecked();
    ui->modeBox->setEnabled(on);
    ui->soundCheck->setEnabled(on);
    ui->onTopCheck->setEnabled(on);
    ui->formatBox->setEnabled(on);
    ui->useRegionCheck->setEnabled(on);
    ui->selectRegionBtn->setEnabled(on && ui->useRegionCheck->isChecked());
    ui->refreshFrameBtn->setEnabled(on && ui->useRegionCheck->isChecked());
    ui->clearRegionBtn->setEnabled(on && ui->useRegionCheck->isChecked());
    ui->centerRegionBtn->setEnabled(on && ui->useRegionCheck->isChecked());
    ui->appendEnterCheck->setEnabled(on);
    ui->restoreFocusCheck->setEnabled(on);
    ui->intervalSpin->setEnabled(on);
    ui->confirmSpin->setEnabled(on);
}

void BarcodeConfigDialog::updateRegionText()
{
    ui->regionLabel->setText(QString("%1%, %2%  %3% x %4%")
                                 .arg(m_region.x() * 100, 0, 'f', 1)
                                 .arg(m_region.y() * 100, 0, 'f', 1)
                                 .arg(m_region.width() * 100, 0, 'f', 1)
                                 .arg(m_region.height() * 100, 0, 'f', 1));
}

void BarcodeConfigDialog::on_enabledCheck_toggled(bool)
{
    updateControls();
}

void BarcodeConfigDialog::on_useRegionCheck_toggled(bool)
{
    updateControls();
}

void BarcodeConfigDialog::on_clearRegionBtn_clicked()
{
    m_region = QRectF(0.0, 0.0, 1.0, 1.0);
    m_useRegion = false;
    updateRegionText();
}

void BarcodeConfigDialog::on_centerRegionBtn_clicked()
{
    // 保持区域宽高不变，把区域中心移动到画面正中 (0.5, 0.5)
    m_region = m_region.normalized();
    m_region.moveCenter(QPointF(0.5, 0.5));
    updateRegionText();
}

void BarcodeConfigDialog::updatePreview()
{
    if (m_frameProvider) {
        QPixmap fresh = m_frameProvider();
        if (!fresh.isNull()) {
            m_previewFrame = fresh;
        }
    }
}

void BarcodeConfigDialog::on_refreshFrameBtn_clicked()
{
    updatePreview();
    if (m_previewFrame.isNull()) {
        QMessageBox::information(this, QStringLiteral("提示"), QStringLiteral("请先连接手机摄像头并等待画面显示后再获取画面"));
        return;
    }
    if (m_regionDialog) {
        m_regionDialog->setFrame(m_previewFrame);
        m_regionDialog->raise();
        m_regionDialog->activateWindow();
    }
    QMessageBox::information(this, QStringLiteral("提示"), QStringLiteral("已获取最新摄像头画面"));
}

void BarcodeConfigDialog::on_selectRegionBtn_clicked()
{
    // 打开框选窗口前先获取最新手机摄像头画面
    updatePreview();
    if (m_previewFrame.isNull()) {
        QMessageBox::information(this, QStringLiteral("提示"), QStringLiteral("请先连接手机摄像头并等待画面显示后再框选识别区域"));
        return;
    }

    if (!m_regionDialog) {
        m_regionDialog = new BarcodeRegionDialog(m_previewFrame, m_region, this, m_frameProvider);
        m_regionDialog->setAttribute(Qt::WA_DeleteOnClose);
        connect(m_regionDialog, &BarcodeRegionDialog::regionSelected, this, [this](const QRectF &rc) {
            m_region = rc.normalized();
            m_useRegion = true;
            updateRegionText();
        });
    } else {
        m_regionDialog->setFrame(m_previewFrame);
    }
    m_regionDialog->show();
    m_regionDialog->raise();
    m_regionDialog->activateWindow();
}

BarcodeRegionDialog::BarcodeRegionDialog(const QPixmap &frame, const QRectF &region, QWidget *parent,
                                         BarcodeFrameProvider frameProvider)
    : QDialog(parent), m_frameProvider(frameProvider), m_frame(frame), m_region(region), m_initialRegion(region)
{
    setWindowTitle(QStringLiteral("框选条码识别区域"));
    setWindowFlags(windowFlags() | Qt::WindowMaximizeButtonHint);
    setModal(false);

    auto *layout = qobject_cast<QVBoxLayout *>(this->layout());
    if (!layout) {
        layout = new QVBoxLayout(this);
    }
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    layout->addStretch(1);

    auto *bar = new QWidget(this);
    bar->setFixedHeight(44);
    // 深色操作栏设计令牌：底栏 #252525 / 次级按钮 #333+边框 #5a5a5a / 主按钮 #0078d4 / 提示文字 #a6a6a6
    bar->setStyleSheet(
        "QWidget#barcodeRegionBar { background-color: #252525; }"
        "QLabel { color: #a6a6a6; }"
        "QPushButton { background-color: #333333; color: #ffffff; border: 1px solid #5a5a5a;"
        "  border-radius: 4px; padding: 5px 16px; }"
        "QPushButton:hover { background-color: #404040; border-color: #0078d4; }"
        "QPushButton:pressed { background-color: #2b2b2b; border-color: #0078d4; }"
        "QPushButton#primaryBtn { background-color: #0078d4; border: 1px solid #0078d4; font-weight: 600; }"
        "QPushButton#primaryBtn:hover { background-color: #1084d8; }"
        "QPushButton#primaryBtn:pressed { background-color: #0068b8; }");
    bar->setObjectName("barcodeRegionBar");
    auto *btnLayout = new QHBoxLayout(bar);
    btnLayout->setContentsMargins(8, 6, 8, 6);

    auto *tipLabel = new QLabel(QStringLiteral("拖动框内移动，拖四角/四边缩放，框外拖拽重新框选"), bar);
    btnLayout->addWidget(tipLabel);
    btnLayout->addStretch();

    m_refreshBtn = new QPushButton(QStringLiteral("重新获取画面"), bar);
    m_refreshBtn->setToolTip(QStringLiteral("重新获取手机摄像头当前画面"));
    btnLayout->addWidget(m_refreshBtn);
    auto *fullBtn = new QPushButton(QStringLiteral("全画面"), bar);
    btnLayout->addWidget(fullBtn);
    auto *centerBtn = new QPushButton(QStringLiteral("居中"), bar);
    centerBtn->setToolTip(QStringLiteral("保持区域大小不变，将区域移动到画面正中"));
    btnLayout->addWidget(centerBtn);
    connect(centerBtn, &QPushButton::clicked, this, [this]() {
        m_region = m_region.normalized();
        m_region.moveCenter(QPointF(0.5, 0.5));
        emit regionSelected(m_region);
        update();
    });
    auto *okBtn = new QPushButton(QStringLiteral("确定"), bar);
    okBtn->setObjectName("primaryBtn");  // 主按钮：主题蓝实底，与次级按钮形成层级
    btnLayout->addWidget(okBtn);
    auto *cancelBtn = new QPushButton(QStringLiteral("取消"), bar);
    btnLayout->addWidget(cancelBtn);
    layout->addWidget(bar);

    // 框选画面右上角悬浮的「重新获取画面」按钮（不占画面区域）
    m_overlayRefreshBtn = new QPushButton(QStringLiteral("重新获取画面"), this);
    m_overlayRefreshBtn->setToolTip(QStringLiteral("重新获取手机摄像头当前画面"));
    m_overlayRefreshBtn->raise();
    m_overlayRefreshBtn->setStyleSheet(
        "QPushButton { background-color: #0078d4; color: white; border-radius: 4px; padding: 6px 12px; }"
        "QPushButton:hover { background-color: #1084d8; }");
    m_overlayRefreshBtn->adjustSize();

    auto refreshFrame = [this]() {
        if (!m_frameProvider) {
            return;
        }
        QPixmap fresh = m_frameProvider();
        if (!fresh.isNull()) {
            setFrame(fresh);
        }
    };
    connect(m_refreshBtn, &QPushButton::clicked, this, refreshFrame);
    connect(m_overlayRefreshBtn, &QPushButton::clicked, this, refreshFrame);

    // 打开框选窗口后自动低频刷新摄像头画面，无需反复手动点击
    if (m_frameProvider) {
        m_liveTimer = new QTimer(this);
        m_liveTimer->setInterval(400);
        connect(m_liveTimer, &QTimer::timeout, this, refreshFrame);
        m_liveTimer->start();
    }

    connect(fullBtn, &QPushButton::clicked, this, [this]() {
        m_region = QRectF(0.0, 0.0, 1.0, 1.0);
        emit regionSelected(m_region);
        update();
    });
    connect(okBtn, &QPushButton::clicked, this, &QDialog::accept);
    connect(cancelBtn, &QPushButton::clicked, this, [this]() {
        m_region = m_initialRegion;
        emit regionSelected(m_region);
        close();
    });

    if (!m_frame.isNull()) {
        resize(m_frame.size().boundedTo(QSize(1600, 1000)));
    } else {
        resize(960, 640);
    }
    if (QScreen *screen = QGuiApplication::primaryScreen()) {
        QRect avail = screen->availableGeometry();
        move(avail.center() - rect().center());
    }
    if (m_overlayRefreshBtn) {
        m_overlayRefreshBtn->move(width() - m_overlayRefreshBtn->width() - 12, 12);
    }
}

void BarcodeRegionDialog::setFrame(const QPixmap &frame)
{
    if (frame.isNull()) {
        return;
    }
    m_frame = frame;
    update();
}

void BarcodeRegionDialog::setRegion(const QRectF &region)
{
    m_initialRegion = region;
    m_region = region;
    update();
}

void BarcodeRegionDialog::resizeEvent(QResizeEvent *event)
{
    QDialog::resizeEvent(event);
    if (m_overlayRefreshBtn) {
        m_overlayRefreshBtn->move(width() - m_overlayRefreshBtn->width() - 12, 12);
    }
    update();
}

BarcodeRegionDialog::~BarcodeRegionDialog() {}

QRect BarcodeRegionDialog::contentRect() const
{
    return QRect(0, 0, width(), qMax(1, height() - 44));
}

QRect BarcodeRegionDialog::normalizedToWidget(const QRectF &rc) const
{
    QRect area = contentRect();
    return QRect(qRound(rc.x() * area.width()) + area.x(),
                 qRound(rc.y() * area.height()) + area.y(),
                 qRound(rc.width() * area.width()),
                 qRound(rc.height() * area.height()));
}

QRectF BarcodeRegionDialog::widgetToNormalized(const QRect &rc) const
{
    QRect area = contentRect();
    if (area.width() <= 0 || area.height() <= 0) {
        return QRectF(0.0, 0.0, 1.0, 1.0);
    }
    QRect clipped = rc.normalized().intersected(area);
    return QRectF(double(clipped.x() - area.x()) / area.width(),
                  double(clipped.y() - area.y()) / area.height(),
                  double(clipped.width()) / area.width(),
                  double(clipped.height()) / area.height());
}

QVector<QRect> BarcodeRegionDialog::handleRects(const QRect &rc) const
{
    const int h = 10;
    const int x1 = rc.left() - h / 2, x2 = rc.right() - h / 2, xm = rc.center().x() - h / 2;
    const int y1 = rc.top() - h / 2, y2 = rc.bottom() - h / 2, ym = rc.center().y() - h / 2;
    return {
        QRect(x1, y1, h, h), QRect(x2, y1, h, h),
        QRect(x1, y2, h, h), QRect(x2, y2, h, h),
        QRect(xm, y1, h, h), QRect(xm, y2, h, h),
        QRect(x1, ym, h, h), QRect(x2, ym, h, h),
    };
}

BarcodeRegionDialog::DragMode BarcodeRegionDialog::hitTest(const QPoint &pos, const QRect &rc) const
{
    QVector<QRect> handles = handleRects(rc);
    static const DragMode modes[] = {
        ResizeTL, ResizeTR, ResizeBL, ResizeBR,
        ResizeTop, ResizeBottom, ResizeLeft, ResizeRight,
    };
    for (int i = 0; i < handles.size(); ++i) {
        if (handles[i].contains(pos)) {
            return modes[i];
        }
    }
    // 边线附近（含少量容差）直接使用左右/上下箭头，无需精确命中小白点
    const int edge = 8;
    if (pos.y() >= rc.top() - edge && pos.y() <= rc.bottom() + edge) {
        if (qAbs(pos.x() - rc.left()) <= edge) return ResizeLeft;
        if (qAbs(pos.x() - rc.right()) <= edge) return ResizeRight;
    }
    if (pos.x() >= rc.left() - edge && pos.x() <= rc.right() + edge) {
        if (qAbs(pos.y() - rc.top()) <= edge) return ResizeTop;
        if (qAbs(pos.y() - rc.bottom()) <= edge) return ResizeBottom;
    }
    if (rc.contains(pos)) {
        return MoveRegion;
    }
    return NoDrag;
}

QRect BarcodeRegionDialog::applyDrag(const QRect &origin, DragMode mode, const QPoint &delta) const
{
    QRect rc = origin;
    QRect area = contentRect();
    int minSize = 16;
    switch (mode) {
    case MoveRegion:
        rc.translate(delta);
        break;
    case ResizeTL: rc.setTopLeft(rc.topLeft() + delta); break;
    case ResizeTR: rc.setTopRight(rc.topRight() + delta); break;
    case ResizeBL: rc.setBottomLeft(rc.bottomLeft() + delta); break;
    case ResizeBR: rc.setBottomRight(rc.bottomRight() + delta); break;
    case ResizeTop: rc.setTop(rc.top() + delta.y()); break;
    case ResizeBottom: rc.setBottom(rc.bottom() + delta.y()); break;
    case ResizeLeft: rc.setLeft(rc.left() + delta.x()); break;
    case ResizeRight: rc.setRight(rc.right() + delta.x()); break;
    default:
        return origin;
    }
    if (rc.width() < minSize) {
        if (mode == ResizeTL || mode == ResizeBL || mode == ResizeLeft) rc.setLeft(rc.right() - minSize);
        else rc.setRight(rc.left() + minSize);
    }
    if (rc.height() < minSize) {
        if (mode == ResizeTL || mode == ResizeTR || mode == ResizeTop) rc.setTop(rc.bottom() - minSize);
        else rc.setBottom(rc.top() + minSize);
    }
    return rc.intersected(area);
}

void BarcodeRegionDialog::updateCursor()
{
    QRect rc = normalizedToWidget(m_region);
    switch (hitTest(mapFromGlobal(QCursor::pos()), rc)) {
    case ResizeTL:
    case ResizeBR:
        setCursor(Qt::SizeFDiagCursor);
        break;
    case ResizeTR:
    case ResizeBL:
        setCursor(Qt::SizeBDiagCursor);
        break;
    case ResizeTop:
    case ResizeBottom:
        setCursor(Qt::SizeVerCursor);
        break;
    case ResizeLeft:
    case ResizeRight:
        setCursor(Qt::SizeHorCursor);
        break;
    case MoveRegion:
        setCursor(Qt::SizeAllCursor);
        break;
    default:
        setCursor(Qt::CrossCursor);
        break;
    }
}

void BarcodeRegionDialog::mousePressEvent(QMouseEvent *event)
{
    if (event->button() == Qt::LeftButton) {
        m_startPos = event->pos();
        m_curPos = m_startPos;
        m_dragOriginRect = normalizedToWidget(m_region);
        m_dragMode = hitTest(event->pos(), m_dragOriginRect);
        if (m_dragMode == NoDrag) {
            m_dragMode = DrawNew;
        }
        update();
    } else if (event->button() == Qt::RightButton) {
        m_region = QRectF(0.0, 0.0, 1.0, 1.0);
        emit regionSelected(m_region);
        update();
    }
}

void BarcodeRegionDialog::keyPressEvent(QKeyEvent *event)
{
    if (event->key() == Qt::Key_Escape) {
        m_region = m_initialRegion;
        emit regionSelected(m_region);
        close();
        return;
    }
    if (event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) {
        accept();
        return;
    }
    QDialog::keyPressEvent(event);
}

void BarcodeRegionDialog::mouseMoveEvent(QMouseEvent *event)
{
    m_curPos = event->pos();
    if (m_dragMode == NoDrag) {
        updateCursor();
        return;
    }
    update();
}

void BarcodeRegionDialog::mouseReleaseEvent(QMouseEvent *event)
{
    if (event->button() != Qt::LeftButton || m_dragMode == NoDrag) {
        return;
    }
    DragMode mode = m_dragMode;
    m_dragMode = NoDrag;

    if (mode == DrawNew) {
        QRect rc = QRect(m_startPos, event->pos()).normalized().intersected(contentRect());
        if (rc.width() > 10 && rc.height() > 10) {
            m_region = widgetToNormalized(rc);
            emit regionSelected(m_region);
        }
    } else {
        QRect rc = applyDrag(m_dragOriginRect, mode, event->pos() - m_startPos);
        m_region = widgetToNormalized(rc);
        emit regionSelected(m_region);
    }
    update();
}

void BarcodeRegionDialog::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    QRect area = contentRect();
    if (!m_frame.isNull()) {
        p.drawPixmap(area, m_frame.scaled(area.size(), Qt::IgnoreAspectRatio, Qt::SmoothTransformation));
    } else {
        p.fillRect(area, QColor(40, 40, 40));
    }

    QRect rc = normalizedToWidget(m_region);
    if (m_dragMode == DrawNew) {
        rc = QRect(m_startPos, m_curPos).normalized();
    } else if (m_dragMode != NoDrag) {
        rc = applyDrag(m_dragOriginRect, m_dragMode, m_curPos - m_startPos);
    }

    p.setPen(QPen(QColor(0, 220, 120), 2));
    p.setBrush(QColor(0, 220, 120, 45));
    p.drawRect(rc);

    // 八个调整手柄：四角 + 四边中点
    p.setPen(QColor(0, 220, 120));
    p.setBrush(QColor(255, 255, 255));
    for (const QRect &h : handleRects(rc)) {
        p.drawRect(h);
    }

    QFontMetrics fm(font());
    QString tip = QStringLiteral("拖动框内移动，拖白点或边线缩放，框外重新框选；右键恢复全画面");
    p.fillRect(12, 8, fm.horizontalAdvance(tip) + 20, fm.height() + 10, QColor(0, 0, 0, 160));
    p.setPen(Qt::white);
    p.drawText(22, 8 + fm.height() + 2, tip);
}

BarcodeRegionOverlay::BarcodeRegionOverlay(QWidget *parent) : QWidget(parent)
{
    setAttribute(Qt::WA_TransparentForMouseEvents);
    setAttribute(Qt::WA_NoSystemBackground);
}

void BarcodeRegionOverlay::setRegion(const QRectF &region)
{
    if (m_region != region) {
        m_region = region;
        update();
    }
}

void BarcodeRegionOverlay::paintEvent(QPaintEvent *)
{
    if (m_region.isEmpty() || m_region.width() <= 0.0 || m_region.height() <= 0.0) {
        return;
    }
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    QRect rc(qRound(m_region.x() * width()), qRound(m_region.y() * height()),
             qRound(m_region.width() * width()), qRound(m_region.height() * height()));
    rc = rc.intersected(rect());

    // 半透明遮罩突出识别区域外侧
    p.setPen(Qt::NoPen);
    p.setBrush(QColor(0, 0, 0, 90));
    QRegion shade(rect());
    shade = shade.subtracted(QRegion(rc));
    for (const QRect &r : shade) {
        p.drawRect(r);
    }

    // 绿色识别框与角标
    p.setBrush(QColor(0, 220, 120, 30));
    p.setPen(QPen(QColor(0, 230, 118), 2));
    p.drawRect(rc);

    QFontMetrics fm(font());
    QString tip = QStringLiteral("识别区域");
    int tw = fm.horizontalAdvance(tip) + 12;
    QRect labelRect(rc.x(), qMax(0, rc.y() - fm.height() - 8), tw, fm.height() + 6);
    p.fillRect(labelRect, QColor(0, 150, 80, 220));
    p.setPen(Qt::white);
    p.drawText(labelRect, Qt::AlignCenter, tip);
}

#ifndef BARCODECONFIGDIALOG_H
#define BARCODECONFIGDIALOG_H

#include <QDialog>
#include <QPointer>
#include <QRect>
#include <QRectF>
#include <QVector>

#include <functional>

#include "barcodeconfig.h"

class QPushButton;
class QTimer;

namespace Ui
{
    class BarcodeConfigDialog;
}

class BarcodeRegionDialog;

// 实时获取手机摄像头画面的回调
using BarcodeFrameProvider = std::function<QPixmap()>;

// 扫码枪配置对话框：启用开关、码制、识别区域、模拟扫码枪行为
class BarcodeConfigDialog : public QDialog
{
    Q_OBJECT
public:
    explicit BarcodeConfigDialog(const BarcodeConfig &config, QWidget *parent = nullptr,
                                 const QPixmap &previewFrame = QPixmap(),
                                 BarcodeFrameProvider frameProvider = nullptr);
    ~BarcodeConfigDialog();

    BarcodeConfig config() const;
    bool useRegionChecked() const;

private slots:
    void on_enabledCheck_toggled(bool checked);
    void on_useRegionCheck_toggled(bool checked);
    void on_selectRegionBtn_clicked();
    void on_clearRegionBtn_clicked();
    void on_centerRegionBtn_clicked();
    void on_refreshFrameBtn_clicked();

private:
    void updateRegionText();
    void updateControls();
    void updatePreview();

    Ui::BarcodeConfigDialog *ui;
    QPointer<BarcodeRegionDialog> m_regionDialog;
    BarcodeFrameProvider m_frameProvider;
    QRectF m_region;
    bool m_useRegion = false;
    QPixmap m_previewFrame;
};

// 在视频画面上交互框选识别区域（归一化坐标）
class BarcodeRegionDialog : public QDialog
{
    Q_OBJECT
public:
    explicit BarcodeRegionDialog(const QPixmap &frame, const QRectF &region, QWidget *parent = nullptr,
                                 BarcodeFrameProvider frameProvider = nullptr);
    ~BarcodeRegionDialog();

    QRectF selectedRegion() const { return m_region; }
    void setFrame(const QPixmap &frame);
    void setRegion(const QRectF &region);

signals:
    void regionSelected(const QRectF &region);

protected:
    void resizeEvent(QResizeEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void paintEvent(QPaintEvent *event) override;

private:
    enum DragMode {
        NoDrag,
        DrawNew,
        MoveRegion,
        ResizeTL, ResizeTR, ResizeBL, ResizeBR,
        ResizeTop, ResizeBottom, ResizeLeft, ResizeRight,
    };

    QRect contentRect() const;
    QVector<QRect> handleRects(const QRect &rc) const;
    DragMode hitTest(const QPoint &pos, const QRect &rc) const;
    QRect applyDrag(const QRect &origin, DragMode mode, const QPoint &delta) const;
    QRectF widgetToNormalized(const QRect &rc) const;
    QRect normalizedToWidget(const QRectF &rc) const;
    void updateCursor();

    BarcodeFrameProvider m_frameProvider;
    QPushButton *m_refreshBtn = nullptr;
    QPushButton *m_overlayRefreshBtn = nullptr;
    QTimer *m_liveTimer = nullptr;
    QPixmap m_frame;
    QRectF m_region;
    QRectF m_initialRegion;
    QRect m_dragOriginRect;
    QPoint m_startPos;
    QPoint m_curPos;
    DragMode m_dragMode = NoDrag;
};

// 摄像头画面上叠加显示当前生效的识别区域（透明、不拦截鼠标事件）
class BarcodeRegionOverlay : public QWidget
{
    Q_OBJECT
public:
    explicit BarcodeRegionOverlay(QWidget *parent = nullptr);

    void setRegion(const QRectF &region);
    QRectF region() const { return m_region; }

protected:
    void paintEvent(QPaintEvent *event) override;

private:
    QRectF m_region;
};

#endif // BARCODECONFIGDIALOG_H

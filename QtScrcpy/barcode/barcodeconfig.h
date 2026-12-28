#ifndef BARCODECONFIG_H
#define BARCODECONFIG_H

#include <QRectF>

// 扫码枪功能配置，持久化到用户配置 (QSettings)
struct BarcodeConfig
{
    bool enabled = true;                  // 连接设备后自动启用摄像头画面条码识别
    int scanMode = 0;                     // 0=自动连续识别 1=音量键触发识别(+/-)
    bool soundEnabled = true;             // 识别成功/失败声音反馈
    bool windowOnTop = false;             // 摄像头窗口置顶（独立于工具栏显示设置）
    int formatMode = 0;                   // 0=全部 1=仅一维码 2=仅二维码
    bool useRegion = false;               // 仅在指定区域内识别
    double regionX = 0.0;                 // 归一化区域 [0,1]
    double regionY = 0.0;
    double regionW = 1.0;
    double regionH = 1.0;
    bool appendEnter = true;              // 输入后追加回车（模拟扫码枪 Enter 后缀）
    bool restoreFocus = true;             // 输入前将焦点切回上一个 PC 窗口
    int repeatIntervalMs = 400;           // 相同内容去重间隔
    int confirmCount = 3;                 // 连续相同帧确认次数，过滤误读

    QRectF region() const
    {
        return QRectF(regionX, regionY, regionW, regionH);
    }
    void setRegion(const QRectF &rc)
    {
        QRectF r = rc.normalized();
        regionX = r.x();
        regionY = r.y();
        regionW = r.width();
        regionH = r.height();
    }
};

#endif // BARCODECONFIG_H

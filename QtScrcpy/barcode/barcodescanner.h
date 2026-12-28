#ifndef BARCODESCANNER_H
#define BARCODESCANNER_H

#include <QMutex>
#include <QObject>
#include <QRectF>
#include <QString>

#include "ReadBarcode.h"

// 一维码 / 二维码识别：直接消费解码后的 Y 平面，零拷贝交给 ZXing-C++。
class BarcodeScanner : public QObject
{
    Q_OBJECT
public:
    enum FormatMode {
        AllCodes = 0,  // 一维码 + 二维码
        LinearOnly,    // 仅一维码 (EAN/UPC/Code39/Code128/ITF/Codabar/DataBar...)
        MatrixOnly,    // 仅二维码 (QR/DataMatrix/PDF417/Aztec/MaxiCode...)
    };
    Q_ENUM(FormatMode)

    struct Result {
        bool valid = false;
        QString text;
        QString format;
    };

    explicit BarcodeScanner(QObject *parent = nullptr);

    void setFormatMode(int mode);
    void setRegion(const QRectF &normalizedRegion);
    Result decodeYPlane(int width, int height, const uint8_t *dataY, int linesizeY) const;

private:
    mutable QMutex m_mutex;
    ZXing::ReaderOptions m_options;
    QRectF m_region = QRectF(0.0, 0.0, 1.0, 1.0);
};

#endif // BARCODESCANNER_H

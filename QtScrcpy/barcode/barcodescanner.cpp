#include "barcodescanner.h"

#include <QRect>

#include "BarcodeFormat.h"

BarcodeScanner::BarcodeScanner(QObject *parent) : QObject(parent)
{
    // 一维码（尤其 Code128 混合数字/字母）容易因单行模糊导致码字误判，
    // 开启 tryHarder 让 ZXing 扫描更多行并要求至少 3 行一致；关闭降采样避免细条合并。
    m_options.setTryHarder(true);
    m_options.setTryRotate(true);
    m_options.setTryInvert(false);
    m_options.setTryDownscale(false);
    m_options.setMinLineCount(3);
    m_options.setFormats(ZXing::BarcodeFormat::Any);
    m_options.setTextMode(ZXing::TextMode::Plain);
}

void BarcodeScanner::setFormatMode(int mode)
{
    QMutexLocker locker(&m_mutex);
    ZXing::BarcodeFormats formats = ZXing::BarcodeFormat::Any;
    switch (mode) {
    case LinearOnly:
        formats = ZXing::BarcodeFormat::LinearCodes;
        break;
    case MatrixOnly:
        formats = ZXing::BarcodeFormat::MatrixCodes;
        break;
    case AllCodes:
    default:
        break;
    }
    m_options.setFormats(formats);
}

void BarcodeScanner::setRegion(const QRectF &normalizedRegion)
{
    QMutexLocker locker(&m_mutex);
    m_region = normalizedRegion;
}

BarcodeScanner::Result BarcodeScanner::decodeYPlane(int width, int height, const uint8_t *dataY, int linesizeY) const
{
    Result result;
    if (width <= 0 || height <= 0 || !dataY || linesizeY < width) {
        return result;
    }

    ZXing::ReaderOptions options;
    QRectF region;
    {
        QMutexLocker locker(&m_mutex);
        options = m_options;
        region = m_region.normalized();
    }
    if (region.isEmpty() || region.width() <= 0.0 || region.height() <= 0.0) {
        region = QRectF(0.0, 0.0, 1.0, 1.0);
    }

    int left = qBound(0, qRound(region.left() * width), width - 1);
    int top = qBound(0, qRound(region.top() * height), height - 1);
    int right = qBound(left + 1, qRound(region.right() * width), width);
    int bottom = qBound(top + 1, qRound(region.bottom() * height), height);
    int roiW = right - left;
    int roiH = bottom - top;

    // YUV420p 的 Y 平面即灰度图，ZXing::ImageFormat::Lum 可直接读取，无需转换成 RGB。
    const uint8_t *roiData = dataY + top * linesizeY + left;
    ZXing::ImageView image(roiData, roiW, roiH, ZXing::ImageFormat::Lum, linesizeY, 1);
    ZXing::Result code = ZXing::ReadBarcode(image, options);
    if (!code.isValid()) {
        return result;
    }

    result.valid = true;
    result.text = QString::fromStdString(code.text());
    result.format = QString::fromStdString(ZXing::ToString(code.format()));
    return result;
}

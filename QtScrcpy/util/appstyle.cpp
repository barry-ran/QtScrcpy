#include "appstyle.h"

#include <QApplication>
#include <QColor>
#include <QDebug>
#include <QFile>
#include <QPalette>

void AppStyle::apply(bool darkMode)
{
    QFile file(darkMode ? QStringLiteral(":/qss/dark.qss") : QStringLiteral(":/qss/modern.qss"));
    if (!file.open(QFile::ReadOnly)) {
        qWarning() << "Unable to load application stylesheet:" << file.fileName();
        return;
    }

    QPalette palette;
    if (darkMode) {
        palette.setColor(QPalette::Window, QColor("#181c21"));
        palette.setColor(QPalette::WindowText, QColor("#e3e8ed"));
        palette.setColor(QPalette::Base, QColor("#20262d"));
        palette.setColor(QPalette::AlternateBase, QColor("#282f37"));
        palette.setColor(QPalette::Text, QColor("#e3e8ed"));
        palette.setColor(QPalette::Button, QColor("#272e36"));
        palette.setColor(QPalette::ButtonText, QColor("#e3e8ed"));
        palette.setColor(QPalette::Highlight, QColor("#5a9b70"));
        palette.setColor(QPalette::HighlightedText, QColor("#ffffff"));
        palette.setColor(QPalette::ToolTipBase, QColor("#252c33"));
        palette.setColor(QPalette::ToolTipText, QColor("#f4f6f8"));
        palette.setColor(QPalette::Disabled, QPalette::Text, QColor("#89929b"));
        palette.setColor(QPalette::Disabled, QPalette::ButtonText, QColor("#89929b"));
        palette.setColor(QPalette::Disabled, QPalette::Base, QColor("#252a30"));
    } else {
        palette.setColor(QPalette::Window, QColor("#fcfcfa"));
        palette.setColor(QPalette::WindowText, QColor("#303832"));
        palette.setColor(QPalette::Base, QColor("#ffffff"));
        palette.setColor(QPalette::AlternateBase, QColor("#f0f2eb"));
        palette.setColor(QPalette::Text, QColor("#303832"));
        palette.setColor(QPalette::Button, QColor("#ffffff"));
        palette.setColor(QPalette::ButtonText, QColor("#303832"));
        palette.setColor(QPalette::Highlight, QColor("#5a775e"));
        palette.setColor(QPalette::HighlightedText, QColor("#ffffff"));
        palette.setColor(QPalette::ToolTipBase, QColor("#46594a"));
        palette.setColor(QPalette::ToolTipText, QColor("#ffffff"));
        palette.setColor(QPalette::Disabled, QPalette::Text, QColor("#727a70"));
        palette.setColor(QPalette::Disabled, QPalette::ButtonText, QColor("#727a70"));
        palette.setColor(QPalette::Disabled, QPalette::Base, QColor("#f0f2eb"));
    }

    qApp->setPalette(palette);
    qApp->setStyleSheet(QString::fromUtf8(file.readAll()));
}

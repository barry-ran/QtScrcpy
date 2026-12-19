#include <QDebug>
#include <QHostAddress>
#include <QInputDialog>
#include <QMessageBox>
#include <QProcess>
#include <QMenu>
#include <QToolButton>
#include <functional>
#include "../QtScrcpyCore/src/adb/adbprocessimpl.h"
#include <QAbstractItemView>
#include <QDesktopServices>
#include <QCheckBox>
#include <QDir>
#include <QFileDialog>
#include <QFrame>
#include <QFileInfo>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QGuiApplication>
#include <QKeyEvent>
#include <QComboBox>
#include <QLineEdit>
#include <QPushButton>
#include <QProgressBar>
#include <QLabel>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QSizePolicy>
#include <QScreen>
#include <QScrollArea>
#include <QStyledItemDelegate>
#include <QSpinBox>
#include <QTabWidget>
#include <QTcpServer>
#include <QButtonGroup>
#include <QSettings>
#include "deviceoptionstate.h"
#include <QTime>
#include <QTimer>
#include <QVBoxLayout>
#include <QUrl>

#include "config.h"
#include "controlonlywindow.h"
#include "dialog.h"
#include "../util/appstyle.h"
#include "keymapfiles.h"
#include "ui_dialog.h"
#include "videoform.h"
#include "../groupcontroller/groupcontroller.h"

#ifdef Q_OS_WIN32
#include "../util/winutils.h"
#endif

namespace {
constexpr int sndcpyPort = 28200;
constexpr int startupAudioBitRates[] = {0, 64000, 96000, 160000, 0};
constexpr int startupAudioBuffersMs[] = {80, 110, 150};

class ComboBoxItemDelegate final : public QStyledItemDelegate
{
public:
    explicit ComboBoxItemDelegate(QObject *parent = nullptr) : QStyledItemDelegate(parent) {}

    QSize sizeHint(const QStyleOptionViewItem &option, const QModelIndex &index) const override
    {
        QSize hint = QStyledItemDelegate::sizeHint(option, index);
        hint.setHeight(qMax(hint.height(), 30));
        return hint;
    }
};
} // namespace

Dialog::Dialog(QWidget *parent) : QWidget(parent), ui(new Ui::Widget)
{
    ui->setupUi(this);
    KeyMapFiles::initialize();
    initUI();
    auto *wirelessDebug = new QToolButton(ui->wirelessGroupBox);
    wirelessDebug->setText(tr("Wireless debugging"));
    wirelessDebug->setPopupMode(QToolButton::InstantPopup);
    auto *wirelessMenu = new QMenu(wirelessDebug);
    wirelessDebug->setMenu(wirelessMenu);
    auto *discover = wirelessMenu->addAction(tr("Discover devices"));
    auto *pair = wirelessMenu->addAction(tr("Pair with code"));
    ui->wirelessGroupBox->layout()->addWidget(wirelessDebug);

    const auto runWirelessAdb = [this, wirelessDebug](const QStringList &args, const QByteArray &input,
                                        const std::function<void(bool, const QString &)> &completed) {
        const QString path = AdbProcessImpl::getAdbPath();
        if (path.isEmpty()) {
            outLog(tr("ADB executable was not found."));
            return;
        }
        wirelessDebug->setEnabled(false);
        auto *process = new QProcess(this);
        auto *timeout = new QTimer(process);
        timeout->setSingleShot(true);
        connect(timeout, &QTimer::timeout, process, &QProcess::kill);
        const auto finish = [process, timeout, wirelessDebug, completed](bool ok) {
            timeout->stop();
            wirelessDebug->setEnabled(true);
            const auto output = QString::fromUtf8(process->readAllStandardOutput());
            process->deleteLater();
            completed(ok, output);
        };
        connect(process, &QProcess::started, process, [process, input] {
            if (!input.isEmpty()) {
                process->write(input);
            }
            process->closeWriteChannel();
        });
        connect(process, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), this,
                [finish](int code, QProcess::ExitStatus status) {
            finish(code == 0 && status == QProcess::NormalExit);
        });
        connect(process, &QProcess::errorOccurred, this, [finish](QProcess::ProcessError error) {
            if (error == QProcess::FailedToStart) {
                finish(false);
            }
        });
        timeout->start(12000);
        process->start(path, args);
    };
    const QRegularExpression endpoint(QStringLiteral(R"(^\[?([0-9A-Fa-f:.%]+)\]?:([0-9]{1,5})$)"));
    const auto parseEndpoint = [endpoint](const QString &value, QString &host, QString &port) {
        const auto parts = endpoint.match(value);
        QHostAddress address;
        if (!parts.hasMatch() || !address.setAddress(parts.captured(1)) || !parts.captured(2).toUShort()) {
            return false;
        }
        host = address.protocol() == QAbstractSocket::IPv6Protocol
            ? QStringLiteral("[%1]").arg(parts.captured(1)) : parts.captured(1);
        port = parts.captured(2);
        return true;
    };
    connect(discover, &QAction::triggered, this, [this, runWirelessAdb, parseEndpoint] {
        outLog(tr("Discovering wireless debugging devices…"));
        runWirelessAdb({QStringLiteral("mdns"), QStringLiteral("services")}, {},
                       [this, parseEndpoint](bool ok, const QString &output) {
            const QRegularExpression service(QStringLiteral(R"(_adb-tls-connect\._tcp\.?\s+(\S+))"));
            QStringList endpoints;
            auto matches = service.globalMatch(output);
            while (matches.hasNext()) {
                QString host, port;
                if (parseEndpoint(matches.next().captured(1), host, port)) {
                    endpoints.append(host + QLatin1Char(':') + port);
                }
            }
            endpoints.removeDuplicates();
            if (!ok || endpoints.isEmpty()) {
                outLog(tr("No wireless debugging devices found. Check the phone and network."));
                return;
            }
            bool accepted = false;
            const QString choice = QInputDialog::getItem(this, tr("Wireless debugging"), tr("Select a device"),
                                                         endpoints, 0, false, &accepted);
            QString host, port;
            if (accepted && parseEndpoint(choice, host, port)) {
                ui->deviceIpEdt->setEditText(host);
                ui->devicePortEdt->setEditText(port);
            }
        });
    });
    connect(pair, &QAction::triggered, this, [this, runWirelessAdb, parseEndpoint] {
        bool accepted = false;
        const QString address = QInputDialog::getText(this, tr("Pair with code"), tr("Pairing address and port"),
                                                      QLineEdit::Normal, QString(), &accepted).trimmed();
        if (!accepted) {
            return;
        }
        QString host, port;
        if (!parseEndpoint(address, host, port)) {
            outLog(tr("Enter a valid pairing address and port."));
            return;
        }
        const QString code = QInputDialog::getText(this, tr("Pair with code"), tr("Six-digit pairing code"),
                                                   QLineEdit::Password, QString(), &accepted).trimmed();
        if (!accepted) {
            return;
        }
        if (!QRegularExpression(QStringLiteral("^[0-9]{6}$")).match(code).hasMatch()) {
            outLog(tr("Enter the six digits displayed on the phone."));
            return;
        }
        outLog(tr("Pairing with the selected device…"));
        runWirelessAdb({QStringLiteral("pair"), host + QLatin1Char(':') + port}, code.toLatin1() + '\n',
                       [this](bool ok, const QString &output) {
            outLog(ok && output.contains(QStringLiteral("Successfully paired"))
                       ? tr("Paired. Discover devices to select the current connection port.")
                       : tr("Pairing failed. Check the address, port and current code."));
        });
    });

    updateBootConfig(true);

    // Intel Mac 上如果配置文件遗留 decodeMode=1，强制重置为 0
    // （VideoToolbox 选项在 initUI() 中已被移除）
#if defined(Q_OS_MACOS) && !defined(__arm64__)
    if (ui->decodeModeBox->currentIndex() != 0) {
        ui->decodeModeBox->setCurrentIndex(0);
    }
#endif

    on_useSingleModeCheck_clicked();
    if (QScreen *screen = QGuiApplication::primaryScreen()) {
        const QRect availableGeometry = screen->availableGeometry();
        move(availableGeometry.x() + (availableGeometry.width() - width()) / 2,
             availableGeometry.y() + (availableGeometry.height() - height()) / 2);
    }
    on_updateDevice_clicked();

    connect(&m_autoUpdatetimer, &QTimer::timeout, this, &Dialog::on_updateDevice_clicked);
    if (ui->autoUpdatecheckBox->isChecked()) {
        m_autoUpdatetimer.start(5000);
    }

    connect(&m_adb, &qsc::AdbProcess::adbProcessResult, this, [this](qsc::AdbProcess::ADB_EXEC_RESULT processResult) {
        QString log = "";
        bool newLine = true;
        QStringList args = m_adb.arguments();

        switch (processResult) {
        case qsc::AdbProcess::AER_ERROR_START:
            break;
        case qsc::AdbProcess::AER_SUCCESS_START:
            log = "adb run";
            newLine = false;
            break;
        case qsc::AdbProcess::AER_ERROR_EXEC:
            //log = m_adb.getErrorOut();
            if (args.contains("ifconfig") && args.contains("wlan0")) {
                getIPbyIp();
            }
            break;
        case qsc::AdbProcess::AER_ERROR_MISSING_BINARY:
            log = "adb not found";
            break;
        case qsc::AdbProcess::AER_SUCCESS_EXEC:
            //log = m_adb.getStdOut();
            if (args.contains("devices")) {
                QStringList devices = m_adb.getDevicesSerialFromStdOut();
                const QString selectedSerial = m_pendingConnectionSerial.isEmpty()
                    ? ui->serialBox->currentText() : m_pendingConnectionSerial;
                if (m_sensorPrivacyDevice) {
                    const auto selected = m_sensorPrivacyDevice->currentText();
                    m_sensorPrivacyDevice->clear();
                    m_sensorPrivacyDevice->addItems(devices);
                    m_sensorPrivacyDevice->setCurrentIndex(m_sensorPrivacyDevice->findText(selected));
                }
                ui->serialBox->clear();
                ui->connectedPhoneList->clear();
                for (auto &item : devices) {
                    m_audioOutput.retryPhoneVolumeRestore(item);
                    ui->serialBox->addItem(item);
                    ui->connectedPhoneList->addItem(Config::getInstance().getNickName(item) + "-" + item);
                }
                const int selected = ui->serialBox->findText(selectedSerial);
                if (selected >= 0) ui->serialBox->setCurrentIndex(selected);
            } else if (args.contains("show") && args.contains("wlan0")) {
                QString ip = m_adb.getDeviceIPFromStdOut();
                if (ip.isEmpty()) {
                    log = "ip not find, connect to wifi?";
                    break;
                }
                ui->deviceIpEdt->setEditText(ip);
            } else if (args.contains("ifconfig") && args.contains("wlan0")) {
                QString ip = m_adb.getDeviceIPFromStdOut();
                if (ip.isEmpty()) {
                    log = "ip not find, connect to wifi?";
                    break;
                }
                ui->deviceIpEdt->setEditText(ip);
            } else if (args.contains("ip -o a")) {
                QString ip = m_adb.getDeviceIPByIpFromStdOut();
                if (ip.isEmpty()) {
                    log = "ip not find, connect to wifi?";
                    break;
                }
                ui->deviceIpEdt->setEditText(ip);
            }
            break;
        }
        if (!log.isEmpty()) {
            outLog(log, newLine);
        }
    });

    m_hideIcon = new QSystemTrayIcon(this);
    m_hideIcon->setIcon(QIcon(":/image/tray/logo.png"));
    m_menu = new QMenu(this);
    m_quit = new QAction(this);
    m_showWindow = new QAction(this);
    m_showWindow->setText(tr("show"));
    m_quit->setText(tr("quit"));
    m_menu->addAction(m_showWindow);
    m_menu->addAction(m_quit);
    m_hideIcon->setContextMenu(m_menu);
    m_hideIcon->show();
    connect(m_showWindow, &QAction::triggered, this, &Dialog::show);
    connect(m_quit, &QAction::triggered, this, [this]() {
        m_hideIcon->hide();
        qApp->quit();
    });
    connect(m_hideIcon, &QSystemTrayIcon::activated, this, &Dialog::slotActivated);

    connect(&qsc::IDeviceManage::getInstance(), &qsc::IDeviceManage::deviceConnected, this, &Dialog::onDeviceConnected);
    connect(&qsc::IDeviceManage::getInstance(), &qsc::IDeviceManage::deviceDisconnected, this, &Dialog::onDeviceDisconnected);
    connect(&m_audioOutput, &AudioOutput::nativeOutputFailed, this, [this](const QString &serial) {
        if (serial == m_mirrorAudioSerial) {
            m_mirrorAudioSerial.clear();
            if (auto device = qsc::IDeviceManage::getInstance().getDevice(serial)) {
                device->stopNativeAudio();
            }
            outLog(tr("Could not start audio output on the computer."));
        }
    });
}

Dialog::~Dialog()
{
    cancelReconnect();
    qDebug() << "~Dialog()";
    updateBootConfig(false);
    qsc::IDeviceManage::getInstance().disconnectAllDevice();
    delete ui;
}

void Dialog::initUI()
{
    setAttribute(Qt::WA_DeleteOnClose);
    //setWindowFlags(windowFlags() | Qt::WindowMinimizeButtonHint | Qt::WindowCloseButtonHint | Qt::CustomizeWindowHint);

    setWindowTitle(Config::getInstance().getTitle());
#ifdef Q_OS_LINUX
    // Set window icon (inherits from application icon set in main.cpp)
    // If application icon was set, this will use it automatically
    if (!qApp->windowIcon().isNull()) {
        setWindowIcon(qApp->windowIcon());
    }
#endif

#ifdef Q_OS_WIN32
    WinUtils::setDarkBorderToWindow((HWND)this->winId(), true);
#endif

    ui->bitRateEdit->setValidator(new QIntValidator(1, 99999, this));

    ui->presetConfigBtn->setVisible(false);

    // Populate the codec-mode combo. Index 0 is the static "Default (Auto)"
    // item from the .ui; every registered encoder preset is appended below it.
    for (const EncoderPreset &preset : EncoderPresetRegistry::all()) {
        ui->codecModeBox->addItem(preset.displayName);
    }

    ui->maxSizeBox->addItem("640");
    ui->maxSizeBox->addItem("720");
    ui->maxSizeBox->addItem("1080");
    ui->maxSizeBox->addItem("1280");
    ui->maxSizeBox->addItem("1920");
    ui->maxSizeBox->addItem(tr("original"));

    ui->videoSourceBox->addItem(tr("display"));
    ui->videoSourceBox->addItem(tr("camera"));
    ui->cameraFacingBox->addItem(tr("back"));
    ui->cameraFacingBox->addItem(tr("front"));

    ui->formatBox->addItem("mp4");
    ui->formatBox->addItem("mkv");

    ui->lockOrientationBox->addItem(tr("no lock"));
    ui->lockOrientationBox->addItem("0");
    ui->lockOrientationBox->addItem("90");
    ui->lockOrientationBox->addItem("180");
    ui->lockOrientationBox->addItem("270");
    ui->lockOrientationBox->setCurrentIndex(0);

    ui->decodeModeBox->addItem(tr("FFmpeg + OpenGL (Universal Default)"));
    ui->decodeModeBox->addItem(tr("VideoToolbox + Metal (Apple Silicon Only)"));
    ui->decodeModeBox->setCurrentIndex(0);

#ifndef Q_OS_MACOS
    // 非 macOS：隐藏整个解码模式控件行
    ui->decodeModeLabel->hide();
    ui->decodeModeBox->hide();
#elif !defined(__arm64__)
    // Intel Mac：移除 VideoToolbox 选项，用户只看到 FFmpeg
    ui->decodeModeBox->removeItem(1);
#endif

    // 加载IP历史记录
    loadIpHistory();

    // 加载端口历史记录
    loadPortHistory();

    // 为deviceIpEdt添加右键菜单
    if (ui->deviceIpEdt->lineEdit()) {
        ui->deviceIpEdt->lineEdit()->setContextMenuPolicy(Qt::CustomContextMenu);
        connect(ui->deviceIpEdt->lineEdit(), &QWidget::customContextMenuRequested,
                this, &Dialog::showIpEditMenu);
    }
    
    // 为devicePortEdt添加右键菜单
    if (ui->devicePortEdt->lineEdit()) {
        ui->devicePortEdt->lineEdit()->setContextMenuPolicy(Qt::CustomContextMenu);
        connect(ui->devicePortEdt->lineEdit(), &QWidget::customContextMenuRequested,
                this, &Dialog::showPortEditMenu);
    }
    initAdvancedDisplayUi();
    connect(ui->notDisplayCheck, &QCheckBox::toggled, this, &Dialog::updateVideoSourceUi);
    connect(ui->startAudioModeBox, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &Dialog::updateVideoSourceUi);

    m_configTabs = new QTabWidget(ui->rightWidget);
    auto *configTabs = m_configTabs;
    auto *startConfigPage = new QWidget(configTabs);
    auto *advancedDisplayPage = new QWidget(configTabs);
    auto *advancedConfigPage = new QWidget(configTabs);
    auto *startConfigLayout = new QVBoxLayout(startConfigPage);
    auto *advancedDisplayLayout = new QVBoxLayout(advancedDisplayPage);
    startConfigLayout->setContentsMargins(0, 0, 0, 0);
    advancedDisplayLayout->setContentsMargins(0, 0, 0, 0);

    ui->verticalLayout_5->removeWidget(ui->adbGroupBox);
    ui->verticalLayout_5->removeWidget(ui->outEdit);
    ui->verticalLayout_6->removeWidget(ui->configGroupBox);
    ui->verticalLayout_6->removeWidget(ui->usbGroupBox);
    ui->verticalLayout_6->removeWidget(ui->wirelessGroupBox);
    ui->verticalLayout_6->removeWidget(m_advancedDisplayGroup);
    delete ui->verticalLayout_6->takeAt(0);

    auto *connectionsPage = new QWidget(configTabs);
    auto *connectionsLayout = new QVBoxLayout(connectionsPage);
    connectionsLayout->addWidget(ui->usbGroupBox);
    connectionsLayout->addWidget(ui->wirelessGroupBox);
    connectionsLayout->addStretch();
#ifdef Q_OS_WIN32
    auto *sessionModes = new QHBoxLayout;
    sessionModes->setSpacing(0);
    auto *sessionGroup = new QButtonGroup(startConfigPage);
    auto *withDisplay = new QPushButton(tr("Control with display"), startConfigPage);
    auto *withoutDisplay = new QPushButton(tr("Control without display"), startConfigPage);
    for (auto *button : {withDisplay, withoutDisplay}) {
        button->setCheckable(true);
        button->setStyleSheet(QStringLiteral(
            "QPushButton { min-height: 32px; border-radius: 0; }"
            "QPushButton:checked { background: palette(highlight); color: palette(highlighted-text); }"));
        sessionGroup->addButton(button);
        sessionModes->addWidget(button, 1);
    }
    m_controlWithoutDisplay = QSettings().value("controlWithoutDisplay", false).toBool();
    (m_controlWithoutDisplay ? withoutDisplay : withDisplay)->setChecked(true);
    connect(withoutDisplay, &QPushButton::toggled, this, [this](bool checked) {
        m_controlWithoutDisplay = checked;
        QSettings().setValue("controlWithoutDisplay", checked);
    });
    startConfigLayout->addLayout(sessionModes);
#endif
    startConfigLayout->addWidget(ui->configGroupBox);
    ui->gridLayout->addWidget(createReconnectOption(ui->configWidget3), 2, 2, 1, 3);
    startConfigLayout->addWidget(createSensorPrivacyPanel(startConfigPage));
    startConfigLayout->addStretch();
    auto *audioPage = new QWidget(configTabs);
    auto *audioLayout = new QVBoxLayout(audioPage);
    audioLayout->addWidget(ui->installSndcpyBtn);
    audioLayout->addWidget(ui->startAudioBtn);
    audioLayout->addWidget(ui->stopAudioBtn);
    audioLayout->addStretch();
    m_diagnosticsPage = new QWidget(configTabs);
    auto *diagnosticsPage = m_diagnosticsPage;
    auto *diagnosticsLayout = new QVBoxLayout(diagnosticsPage);
    diagnosticsLayout->addWidget(ui->adbGroupBox);
    diagnosticsLayout->addWidget(ui->outEdit, 1);
    advancedDisplayLayout->addWidget(m_advancedDisplayGroup);
    advancedDisplayLayout->addStretch();
    initAdvancedConfigUi(advancedConfigPage);
    auto *startConfigScroll = new QScrollArea(configTabs);
    startConfigScroll->setFrameShape(QFrame::NoFrame);
    startConfigScroll->setWidgetResizable(true);
    startConfigScroll->setWidget(startConfigPage);
    configTabs->addTab(startConfigScroll, tr("Start Config"));
    configTabs->addTab(advancedDisplayPage, tr("Advanced Display"));
    configTabs->addTab(advancedConfigPage, tr("Advanced Config"));
    configTabs->addTab(audioPage, tr("Audio"));
    configTabs->addTab(diagnosticsPage, tr("Diagnostics"));
    configTabs->insertTab(1, connectionsPage, tr("Connections"));
    configTabs->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Expanding);
    ui->verticalLayout_6->addWidget(configTabs);
    auto *actions = new QHBoxLayout;
    actions->addWidget(ui->stopServerBtn, 1);
    actions->addWidget(ui->startServerBtn, 1);
    ui->verticalLayout_6->addLayout(actions);

    ui->leftWidget->setSizePolicy(QSizePolicy::Maximum, QSizePolicy::Preferred);
    ui->leftWidget->setMinimumWidth(280);
    ui->horizontalLayout_11->setStretch(0, 0);
    ui->horizontalLayout_11->setStretch(1, 2);
    ui->horizontalLayout->setStretch(0, 1);
    ui->horizontalLayout->setStretch(2, 0);

    for (QComboBox *comboBox : findChildren<QComboBox *>()) {
        comboBox->view()->setItemDelegate(new ComboBoxItemDelegate(comboBox->view()));
    }

    QSizePolicy simpleModePolicy = ui->simpleGroupBox->sizePolicy();
    simpleModePolicy.setVerticalPolicy(QSizePolicy::Expanding);
    ui->simpleGroupBox->setSizePolicy(simpleModePolicy);

    QSizePolicy logPolicy = ui->outEdit->sizePolicy();
    logPolicy.setVerticalPolicy(QSizePolicy::Expanding);
    ui->outEdit->setSizePolicy(logPolicy);
    ui->verticalLayout_5->setStretch(0, 0);
    ui->verticalLayout_5->setStretch(1, 1);
    ui->verticalLayout_5->setStretch(2, 0);
    ui->verticalLayout_5->setStretch(3, 0);
    ui->verticalLayout_4->setStretch(2, 1);
    ui->verticalLayout_6->setStretch(0, 1);

    auto *connectionStatusLayout = new QHBoxLayout();
    m_connectionProgressBar = new QProgressBar(ui->simpleGroupBox);
    m_connectionProgressBar->setRange(0, 0);
    m_connectionProgressBar->setTextVisible(false);
    m_connectionProgressBar->setFixedWidth(58);
    m_connectionProgressBar->setMaximumHeight(10);
    m_connectionProgressBar->hide();
    m_connectionStatusLabel = new QLabel(tr("Ready to connect."), ui->simpleGroupBox);
    m_connectionStatusLabel->setWordWrap(true);
    m_connectionStatusLabel->setMinimumWidth(0);
    m_connectionStatusLabel->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    m_connectionDiagnosticsButton = new QPushButton(tr("Open Diagnostics"), ui->simpleGroupBox);
    m_connectionDiagnosticsButton->hide();
    connectionStatusLayout->addWidget(m_connectionProgressBar);
    connectionStatusLayout->addWidget(m_connectionStatusLabel, 1);
    connectionStatusLayout->addWidget(m_connectionDiagnosticsButton);
    ui->verticalLayout_4->addLayout(connectionStatusLayout);
    connect(m_connectionDiagnosticsButton, &QPushButton::clicked, this, [this]() {
        if (ui->useSingleModeCheck->isChecked()) {
            ui->useSingleModeCheck->setChecked(false);
            on_useSingleModeCheck_clicked();
        }
        if (m_configTabs && m_diagnosticsPage) {
            m_configTabs->setCurrentWidget(m_diagnosticsPage);
        }
    });
}

void Dialog::initAdvancedDisplayUi()
{
    m_advancedDisplayGroup = new QGroupBox(tr("Advanced display"), this);
    m_advancedDisplayGroup->setCheckable(true);
    m_advancedDisplayGroup->setChecked(false);
    auto *layout = new QFormLayout(m_advancedDisplayGroup);
    layout->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);

    m_displayModeBox = new QComboBox(m_advancedDisplayGroup);
    m_displayModeBox->addItem(tr("Primary display"));
    m_displayModeBox->addItem(tr("Existing display ID"));
    m_displayModeBox->addItem(tr("New virtual display"));
    layout->addRow(tr("Display mode"), m_displayModeBox);

    m_displayIdEdit = new QLineEdit(m_advancedDisplayGroup);
    m_displayIdEdit->setPlaceholderText("1");
    layout->addRow(tr("Display ID"), m_displayIdEdit);

    m_newDisplayEdit = new QLineEdit(m_advancedDisplayGroup);
    m_newDisplayEdit->setPlaceholderText("1920x1080/240");
    layout->addRow(tr("Virtual size / DPI"), m_newDisplayEdit);

    m_cropEdit = new QLineEdit(m_advancedDisplayGroup);
    m_cropEdit->setPlaceholderText("width:height:x:y");
    layout->addRow(tr("Crop"), m_cropEdit);

    m_flexDisplayCheck = new QCheckBox(tr("Resize virtual display with window"), m_advancedDisplayGroup);
    layout->addRow(m_flexDisplayCheck);
    m_displayImePolicyBox = new QComboBox(m_advancedDisplayGroup);
    m_displayImePolicyBox->addItem(tr("Server default"), "");
    m_displayImePolicyBox->addItem(tr("Local IME"), "local");
    m_displayImePolicyBox->addItem(tr("Fallback IME"), "fallback");
    m_displayImePolicyBox->addItem(tr("Hide IME"), "hide");
    layout->addRow(tr("IME policy"), m_displayImePolicyBox);
    m_vdSystemDecorationsCheck = new QCheckBox(tr("Show system decorations"), m_advancedDisplayGroup);
    m_vdSystemDecorationsCheck->setChecked(true);
    layout->addRow(m_vdSystemDecorationsCheck);
    m_vdDestroyContentCheck = new QCheckBox(tr("Destroy content on close"), m_advancedDisplayGroup);
    m_vdDestroyContentCheck->setChecked(true);
    layout->addRow(m_vdDestroyContentCheck);
    m_keepActiveCheck = new QCheckBox(tr("Keep device active"), m_advancedDisplayGroup);
    layout->addRow(m_keepActiveCheck);
    auto *startAppWidget = new QWidget(m_advancedDisplayGroup);
    auto *startAppLayout = new QHBoxLayout(startAppWidget);
    startAppLayout->setContentsMargins(0, 0, 0, 0);
    m_startAppBox = new QComboBox(startAppWidget);
    m_startAppBox->setEditable(true);
    m_startAppBox->setInsertPolicy(QComboBox::NoInsert);
    m_startAppBox->setPlaceholderText("com.android.settings");
    m_startAppBox->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    m_refreshAppsBtn = new QPushButton(tr("refresh"), startAppWidget);
    m_refreshAppsBtn->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
    m_refreshAppsBtn->setFixedWidth(m_refreshAppsBtn->sizeHint().width());
    startAppLayout->addWidget(m_startAppBox);
    startAppLayout->addWidget(m_refreshAppsBtn);
    layout->addRow(tr("Start app"), startAppWidget);

    connect(m_displayModeBox, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &Dialog::updateAdvancedDisplayUi);
    connect(m_flexDisplayCheck, &QCheckBox::toggled, this, &Dialog::updateAdvancedDisplayUi);
    connect(m_refreshAppsBtn, &QPushButton::clicked, this, &Dialog::refreshApps);
    updateAdvancedDisplayUi();
}

void Dialog::initAdvancedConfigUi(QWidget *parent)
{
    auto *pageLayout = new QVBoxLayout(parent);
    pageLayout->setContentsMargins(0, 0, 0, 0);
    auto *scrollArea = new QScrollArea(parent);
    scrollArea->setWidgetResizable(true);
    scrollArea->setFrameShape(QFrame::NoFrame);
    auto *content = new QWidget(scrollArea);
    auto *contentLayout = new QVBoxLayout(content);
    contentLayout->setContentsMargins(0, 0, 0, 0);

    auto *group = new QGroupBox(tr("Application configuration"), content);
    auto *layout = new QFormLayout(group);
    layout->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);

    m_configLanguageBox = new QComboBox(group);
    m_configLanguageBox->addItem(tr("Automatic"), "Auto");
    m_configLanguageBox->addItem("简体中文", "zh_CN");
    m_configLanguageBox->addItem("English", "en_US");
    m_configLanguageBox->addItem("日本語", "ja_JP");
    m_configLanguageBox->addItem("한국어", "ko_KR");
    m_configLanguageBox->addItem(QStringLiteral("العربية"), QStringLiteral("ar"));
    layout->addRow(tr("Language"), m_configLanguageBox);

    m_configThemeBox = new QComboBox(group);
    m_configThemeBox->addItem(tr("Light"), false);
    m_configThemeBox->addItem(tr("Dark"), true);
    layout->addRow(tr("Theme"), m_configThemeBox);

    m_configTitleEdit = new QLineEdit(group);
    layout->addRow(tr("Window title"), m_configTitleEdit);

    m_configPushPathEdit = new QLineEdit(group);
    m_configPushPathEdit->setPlaceholderText("/sdcard/");
    layout->addRow(tr("Push file path"), m_configPushPathEdit);

    m_configMaxFpsSpin = new QSpinBox(group);
    m_configMaxFpsSpin->setRange(0, 1000);
    m_configMaxFpsSpin->setSpecialValueText(tr("Unlimited"));
    layout->addRow(tr("Maximum FPS"), m_configMaxFpsSpin);

    m_configRenderExpiredCheck = new QCheckBox(tr("Render expired video frames"), group);
    layout->addRow(m_configRenderExpiredCheck);

    m_configOpenGlBox = new QComboBox(group);
    m_configOpenGlBox->addItem(tr("Automatic"), -1);
    m_configOpenGlBox->addItem(tr("Software OpenGL"), 0);
    m_configOpenGlBox->addItem(tr("OpenGL ES"), 1);
    m_configOpenGlBox->addItem(tr("Desktop OpenGL"), 2);
    m_configOpenGlBox->setToolTip(tr("Takes effect after restarting QtScrcpy."));
    layout->addRow(tr("OpenGL backend"), m_configOpenGlBox);

    m_configServerPathEdit = new QLineEdit(group);
    m_configServerPathEdit->setPlaceholderText("/data/local/tmp/scrcpy-server.jar");
    layout->addRow(tr("Device server path"), m_configServerPathEdit);

    m_configAdbPathEdit = new QLineEdit(group);
    m_configAdbPathEdit->setPlaceholderText(tr("Use bundled ADB"));
    layout->addRow(tr("ADB executable"), m_configAdbPathEdit);

    m_configCodecOptionsEdit = new QLineEdit(group);
    m_configCodecOptionsEdit->setPlaceholderText("profile=1,level=2");
    layout->addRow(tr("Codec options"), m_configCodecOptionsEdit);

    m_configCodecNameEdit = new QLineEdit(group);
    m_configCodecNameEdit->setPlaceholderText("OMX.qcom.video.encoder.avc");
    layout->addRow(tr("Codec name"), m_configCodecNameEdit);

    m_configLogLevelBox = new QComboBox(group);
    m_configLogLevelBox->addItem("verbose", "verbose");
    m_configLogLevelBox->addItem("debug", "debug");
    m_configLogLevelBox->addItem("info", "info");
    m_configLogLevelBox->addItem("warn", "warn");
    m_configLogLevelBox->addItem("error", "error");
    layout->addRow(tr("Log level"), m_configLogLevelBox);

    auto *buttons = new QHBoxLayout();
    auto *openConfigButton = new QPushButton(tr("Open Config Directory"), group);
    auto *openKeymapButton = new QPushButton(tr("Open Keymap Directory"), group);
    auto *saveButton = new QPushButton(tr("Save"), group);
    buttons->addWidget(openConfigButton);
    buttons->addWidget(openKeymapButton);
    buttons->addStretch();
    buttons->addWidget(saveButton);
    layout->addRow(buttons);

    contentLayout->addWidget(group);
    contentLayout->addStretch();
    scrollArea->setWidget(content);
    pageLayout->addWidget(scrollArea);

    connect(openConfigButton, &QPushButton::clicked, this, [this] {
        openUserDirectory(Config::getInstance().getConfigDirectory());
    });
    connect(openKeymapButton, &QPushButton::clicked, this, [this] {
        openUserDirectory(KeyMapFiles::userDirectory());
    });
    connect(saveButton, &QPushButton::clicked, this, &Dialog::saveAdvancedConfig);
    loadAdvancedConfig();
}

void Dialog::loadAdvancedConfig()
{
    Config &config = Config::getInstance();
    m_configLanguageBox->setCurrentIndex(qMax(0, m_configLanguageBox->findData(config.getLanguage())));
    m_configThemeBox->setCurrentIndex(qMax(0, m_configThemeBox->findData(config.getDarkMode())));
    m_configTitleEdit->setText(config.getTitle());
    m_configPushPathEdit->setText(config.getPushFilePath());
    m_configMaxFpsSpin->setValue(qBound(0, config.getMaxFps(), m_configMaxFpsSpin->maximum()));
    m_configRenderExpiredCheck->setChecked(config.getRenderExpiredFrames() != 0);
    m_configOpenGlBox->setCurrentIndex(qMax(0, m_configOpenGlBox->findData(config.getDesktopOpenGL())));
    m_configServerPathEdit->setText(config.getServerPath());
    m_configAdbPathEdit->setText(config.getAdbPath());
    m_configCodecOptionsEdit->setText(config.getCodecOptions());
    m_configCodecNameEdit->setText(config.getCodecName());
    m_configLogLevelBox->setCurrentIndex(qMax(0, m_configLogLevelBox->findData(config.getLogLevel())));
}

void Dialog::saveAdvancedConfig()
{
    QString pushPath = m_configPushPathEdit->text().trimmed();
    if (!pushPath.isEmpty() && !pushPath.endsWith('/')) {
        pushPath += '/';
    }

    QMap<QString, QVariant> values;
    values.insert("Language", m_configLanguageBox->currentData());
    values.insert("DarkMode", m_configThemeBox->currentData().toBool());
    values.insert("WindowTitle", m_configTitleEdit->text().trimmed());
    values.insert("PushFilePath", pushPath);
    values.insert("MaxFps", m_configMaxFpsSpin->value());
    values.insert("RenderExpiredFrames", m_configRenderExpiredCheck->isChecked() ? 1 : 0);
    values.insert("UseDesktopOpenGL", m_configOpenGlBox->currentData());
    values.insert("ServerPath", m_configServerPathEdit->text().trimmed());
    values.insert("AdbPath", m_configAdbPathEdit->text().trimmed());
    values.insert("CodecOptions", m_configCodecOptionsEdit->text().trimmed());
    values.insert("CodecName", m_configCodecNameEdit->text().trimmed());
    values.insert("LogLevel", m_configLogLevelBox->currentData());

    if (!Config::getInstance().updateCommonConfig(values)) {
        QMessageBox::warning(this, tr("Save failed"), tr("Unable to save config.ini."));
        return;
    }
    m_configPushPathEdit->setText(pushPath);
    AppStyle::apply(m_configThemeBox->currentData().toBool());
    QMessageBox::information(this, tr("Configuration saved"),
                             tr("The theme is applied immediately. Restart QtScrcpy for the other settings to take effect."));
}

void Dialog::openUserDirectory(const QString &path)
{
    if (!QDir().mkpath(path) || !QDesktopServices::openUrl(QUrl::fromLocalFile(path))) {
        QMessageBox::warning(this, tr("Open directory failed"), path);
    }
}

void Dialog::updateAdvancedDisplayUi()
{
    if (!m_displayModeBox) {
        return;
    }
    const bool existing = m_displayModeBox->currentIndex() == 1;
    const bool virtualDisplay = m_displayModeBox->currentIndex() == 2;
    m_displayIdEdit->setEnabled(existing);
    m_newDisplayEdit->setEnabled(virtualDisplay);
    m_flexDisplayCheck->setEnabled(virtualDisplay);
    if (!virtualDisplay) {
        m_flexDisplayCheck->setChecked(false);
    }
    m_displayImePolicyBox->setEnabled(virtualDisplay);
    m_vdSystemDecorationsCheck->setEnabled(virtualDisplay);
    m_vdDestroyContentCheck->setEnabled(virtualDisplay);
    m_cropEdit->setEnabled(!m_flexDisplayCheck->isChecked());
}

void Dialog::updateBootConfig(bool toView)
{
    if (toView) {
        UserBootConfig config = Config::getInstance().getUserBootConfig();

        if (config.bitRate == 0) {
            ui->bitRateBox->setCurrentText("Mbps");
        } else if (config.bitRate % 1000000 == 0) {
            ui->bitRateEdit->setText(QString::number(config.bitRate / 1000000));
            ui->bitRateBox->setCurrentText("Mbps");
        } else {
            ui->bitRateEdit->setText(QString::number(config.bitRate / 1000));
            ui->bitRateBox->setCurrentText("Kbps");
        }

        ui->maxSizeBox->setCurrentIndex(config.maxSizeIndex);
        ui->startAudioModeBox->setCurrentIndex(static_cast<int>(config.audioMode));
        ui->startAudioQualityBox->setCurrentIndex(config.audioQualityIndex);
        ui->startAudioBufferBox->setCurrentIndex(config.audioBufferIndex);
        ui->formatBox->setCurrentIndex(config.recordFormatIndex);
        ui->recordPathEdt->setText(config.recordPath);
        ui->lockOrientationBox->setCurrentIndex(config.lockOrientationIndex);
        ui->framelessCheck->setChecked(config.framelessWindow);
        ui->recordScreenCheck->setChecked(config.recordScreen);
        ui->notDisplayCheck->setChecked(config.recordBackground);
        ui->useReverseCheck->setChecked(config.reverseConnect);
        ui->fpsCheck->setChecked(config.showFPS);
        ui->alwaysTopCheck->setChecked(config.windowOnTop);
        ui->closeScreenCheck->setChecked(config.autoOffScreen);
        ui->stayAwakeCheck->setChecked(config.keepAlive);
        ui->useSingleModeCheck->setChecked(config.simpleMode);
        ui->autoUpdatecheckBox->setChecked(config.autoUpdateDevice);
        ui->showToolbar->setChecked(config.showToolbar);
        ui->quitOnCloseCheck->setChecked(config.quitOnClose);
        ui->decodeModeBox->setCurrentIndex(config.decodeMode);
        m_prevBitRate = getBitRate();
        m_prevMaxSizeIndex = ui->maxSizeBox->currentIndex();
        ui->codecModeBox->setCurrentIndex(config.codecModeIndex);

        // Restore encoder preset dialog state (if dialog was previously opened)
        if (m_presetDialog) {
            m_presetDialog->setLevel(config.presetLevel);
        }
        ui->videoSourceBox->setCurrentIndex(config.videoSource);
        ui->cameraFacingBox->setCurrentIndex(qBound(0, config.cameraFacing, 1));
        if (m_advancedDisplayGroup) {
            m_advancedDisplayGroup->setChecked(config.advancedDisplay);
            m_displayModeBox->setCurrentIndex(qBound(0, config.displayMode, 2));
            m_displayIdEdit->setText(config.displayId);
            m_newDisplayEdit->setText(config.newDisplay);
            m_cropEdit->setText(config.crop);
            m_flexDisplayCheck->setChecked(config.flexDisplay);
            m_displayImePolicyBox->setCurrentIndex(qMax(0, m_displayImePolicyBox->findData(config.displayImePolicy)));
            m_vdSystemDecorationsCheck->setChecked(config.vdSystemDecorations);
            m_vdDestroyContentCheck->setChecked(config.vdDestroyContent);
            m_keepActiveCheck->setChecked(config.keepActive);
            m_startAppBox->setEditText(config.startApp);
            updateAdvancedDisplayUi();
        }
        updateVideoSourceUi();
    } else {
        UserBootConfig config = Config::getInstance().getUserBootConfig();

        const bool usesPreset = ui->codecModeBox->currentIndex() > 0;
        config.bitRate = usesPreset ? m_prevBitRate : getBitRate();
        config.maxSizeIndex = usesPreset ? m_prevMaxSizeIndex : ui->maxSizeBox->currentIndex();
        config.audioMode = static_cast<StartupAudioMode>(ui->startAudioModeBox->currentIndex());
        config.audioQualityIndex = ui->startAudioQualityBox->currentIndex();
        config.audioBufferIndex = ui->startAudioBufferBox->currentIndex();
        config.recordFormatIndex = ui->formatBox->currentIndex();
        config.recordPath = ui->recordPathEdt->text();
        config.lockOrientationIndex = ui->lockOrientationBox->currentIndex();
        config.recordScreen = ui->recordScreenCheck->isChecked();
        config.recordBackground = ui->notDisplayCheck->isChecked();
        config.reverseConnect = ui->useReverseCheck->isChecked();
        config.showFPS = ui->fpsCheck->isChecked();
        config.windowOnTop = ui->alwaysTopCheck->isChecked();
        config.autoOffScreen = ui->closeScreenCheck->isChecked();
        config.framelessWindow = ui->framelessCheck->isChecked();
        config.keepAlive = ui->stayAwakeCheck->isChecked();
        config.simpleMode = ui->useSingleModeCheck->isChecked();
        config.autoUpdateDevice = ui->autoUpdatecheckBox->isChecked();
        config.showToolbar = ui->showToolbar->isChecked();
        config.quitOnClose = ui->quitOnCloseCheck->isChecked();
        config.decodeMode = ui->decodeModeBox->currentIndex();
        config.codecModeIndex = ui->codecModeBox->currentIndex();

        // Save encoder preset dialog state (if opened)
        if (m_presetDialog) {
            config.presetLevel = m_presetDialog->selectedLevel();
        }

        config.videoSource = ui->videoSourceBox->currentIndex();
        config.cameraFacing = qMin(ui->cameraFacingBox->currentIndex(), 1);
        if (m_advancedDisplayGroup) {
            config.advancedDisplay = m_advancedDisplayGroup->isChecked();
            config.displayMode = m_displayModeBox->currentIndex();
            config.displayId = m_displayIdEdit->text().trimmed();
            config.newDisplay = m_newDisplayEdit->text().trimmed();
            config.crop = m_cropEdit->text().trimmed();
            config.flexDisplay = m_flexDisplayCheck->isChecked();
            config.displayImePolicy = m_displayImePolicyBox->currentData().toString();
            config.vdSystemDecorations = m_vdSystemDecorationsCheck->isChecked();
            config.vdDestroyContent = m_vdDestroyContentCheck->isChecked();
            config.keepActive = m_keepActiveCheck->isChecked();
            config.startApp = m_startAppBox->currentData().toString();
            if (config.startApp.isEmpty()) {
                config.startApp = m_startAppBox->currentText().trimmed();
            }
        }

        // 保存当前IP到历史记录
        QString currentIp = ui->deviceIpEdt->currentText().trimmed();
        if (!currentIp.isEmpty()) {
            saveIpHistory(currentIp);
        }

        Config::getInstance().setUserBootConfig(config);
    }
}

void Dialog::execAdbCmd()
{
    if (checkAdbRun()) {
        return;
    }
    QString cmd = ui->adbCommandEdt->text().trimmed();
    outLog("adb " + cmd, false);
#if QT_VERSION >= QT_VERSION_CHECK(5, 15, 0)
    m_adb.execute(ui->serialBox->currentText().trimmed(), cmd.split(" ", Qt::SkipEmptyParts));
#else
    m_adb.execute(ui->serialBox->currentText().trimmed(), cmd.split(" ", QString::SkipEmptyParts));
#endif
}

void Dialog::delayMs(int ms)
{
    QTime dieTime = QTime::currentTime().addMSecs(ms);

    while (QTime::currentTime() < dieTime) {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 100);
    }
}

void Dialog::slotActivated(QSystemTrayIcon::ActivationReason reason)
{
    switch (reason) {
    case QSystemTrayIcon::Trigger:
#ifdef Q_OS_WIN32
        this->show();
#endif
        break;
    default:
        break;
    }
}

void Dialog::bringToFront()
{
    show();
    setWindowState((windowState() & ~Qt::WindowMinimized) | Qt::WindowActive);
    raise();
    activateWindow();
}

void Dialog::closeEvent(QCloseEvent *event)
{
    updateBootConfig(false);
    if (ui->quitOnCloseCheck->isChecked()) {
        // The user opted out of the system tray: closing the window quits the app.
        // Ignore the event (instead of accepting it) so WA_DeleteOnClose does not
        // delete this dialog here; main() deletes it after the event loop returns.
        m_hideIcon->hide();
        event->ignore();
        qApp->quit();
        return;
    }

    this->hide();
    if (!Config::getInstance().getTrayMessageShown()) {
        Config::getInstance().setTrayMessageShown(true);
        m_hideIcon->showMessage(tr("Notice"),
                                tr("Hidden here!"),
                                QSystemTrayIcon::Information,
                                3000);
    }
    event->ignore();
}

void Dialog::on_updateDevice_clicked()
{
    if (checkAdbRun()) {
        return;
    }
    outLog("update devices...", false);
    m_adb.execute("", QStringList() << "devices");
}

void Dialog::updateVideoSourceUi()
{
    const bool camera = ui->videoSourceBox->currentIndex() == qsc::VIDEO_SOURCE_CAMERA;
    ui->cameraFacingLabel->setEnabled(camera);
    ui->cameraFacingBox->setEnabled(camera);
    ui->refreshCameraBtn->setEnabled(camera);
    ui->closeScreenCheck->setEnabled(!camera);
    ui->stayAwakeCheck->setEnabled(!camera);
    ui->installSndcpyBtn->setEnabled(!camera);
    ui->startAudioBtn->setEnabled(!camera);
    const bool mirrorAudioAvailable = !camera && !ui->notDisplayCheck->isChecked();
    ui->startAudioModeLabel->setEnabled(mirrorAudioAvailable);
    ui->startAudioModeBox->setEnabled(mirrorAudioAvailable);
    const bool configureAudio = mirrorAudioAvailable && ui->startAudioModeBox->currentIndex() != static_cast<int>(StartupAudioMode::Off);
    ui->startAudioQualityLabel->setEnabled(configureAudio);
    ui->startAudioQualityBox->setEnabled(configureAudio);
    ui->startAudioBufferLabel->setEnabled(configureAudio);
    ui->startAudioBufferBox->setEnabled(configureAudio);
    if (m_advancedDisplayGroup) {
        m_advancedDisplayGroup->setEnabled(!camera);
    }
}

void Dialog::on_videoSourceBox_currentIndexChanged(int)
{
    updateVideoSourceUi();
}

void Dialog::on_startServerBtn_clicked()
{
    if (m_connectionInProgress) {
        return;
    }
    const QString serial = ui->serialBox->currentText().trimmed();
    if (serial.isEmpty()) {
        failConnectionAttempt(serial, tr("No device selected. Open Diagnostics for details."));
        outLog(tr("no device"));
        return;
    }
    beginConnectionAttempt(serial, tr("Connecting to %1…").arg(connectionDeviceLabel(serial)));
    startServerForSelectedDevice();
}

bool Dialog::focusExistingDeviceWindow(const QString &serial)
{
    auto device = qsc::IDeviceManage::getInstance().getDevice(serial);
    if (!device) {
        return false;
    }
    if (const auto window = m_controlOnlyWindows.value(serial)) {
        window->showNormal();
        window->raise();
        window->activateWindow();
        if (m_connectionInProgress) {
            finishConnectionAttempt(tr("The phone is already connected."));
        }
        return true;
    }

    auto *videoForm = static_cast<VideoForm *>(device->getUserData());
    if (videoForm) {
        if (videoForm->isMinimized()) {
            videoForm->setWindowState(videoForm->windowState() & ~Qt::WindowMinimized);
            videoForm->show();
        } else if (!videoForm->isVisible()) {
            videoForm->show();
        }
        videoForm->raise();
        videoForm->activateWindow();
    }

    const QString status = tr("The phone is already connected.");
    if (m_connectionInProgress
        && (m_pendingConnectionSerial.isEmpty() || m_pendingConnectionSerial == serial)) {
        finishConnectionAttempt(status);
    } else {
        updateConnectionStatus(status);
    }
    return true;
}

void Dialog::startControlOnly(const QString &serial)
{
    qsc::DeviceParams params;
    params.serial = serial;
    params.serverLocalPath = getServerPath();
    params.serverRemotePath = QStringLiteral("/data/local/tmp/qtscrcpy-control-only.jar");
    params.display = false;
    params.controlOnly = true;
    params.useReverse = false;
    params.stayAwake = ui->stayAwakeCheck->isChecked();
    requestDeviceConnection(params);
}

void Dialog::startServerForSelectedDevice(const QString &targetSerial)
{
    const QString serial = targetSerial.isEmpty() ? ui->serialBox->currentText().trimmed() : targetSerial;
    if (serial.isEmpty()) {
        failConnectionAttempt(serial, tr("No device selected. Open Diagnostics for details."));
        outLog(tr("no device"));
        return;
    }
    if (focusExistingDeviceWindow(serial)) {
        return;
    }
    updateBootConfig(false);
    m_pendingConnectionSerial = serial;
    if (m_controlWithoutDisplay) {
        startControlOnly(serial);
        return;
    }
    updateConnectionStatus(tr("Starting the phone server and opening video/control channels…"));
    outLog("start server...", false);

    // this is ok that "original" toUshort is 0
    quint16 videoSize = ui->maxSizeBox->currentText().trimmed().toUShort();
    qsc::DeviceParams params;
    params.serial = serial;
    params.maxSize = videoSize;
    params.bitRate = getBitRate();
    // on devices with Android >= 10, the capture frame rate can be limited
    params.maxFps = static_cast<quint32>(Config::getInstance().getMaxFps());
    params.videoSource = static_cast<qsc::VideoSource>(ui->videoSourceBox->currentIndex());
    params.cameraFacing = ui->cameraFacingBox->currentIndex() == 1
            ? qsc::CAMERA_FACING_FRONT
            : qsc::CAMERA_FACING_BACK;
    params.cameraId = ui->cameraFacingBox->currentData().toString();
    const bool camera = params.videoSource == qsc::VIDEO_SOURCE_CAMERA;
    params.closeScreen = !camera && ui->closeScreenCheck->isChecked();
    params.useReverse = ui->useReverseCheck->isChecked();
    params.display = !ui->notDisplayCheck->isChecked();
    params.renderExpiredFrames = Config::getInstance().getRenderExpiredFrames();
    if (ui->lockOrientationBox->currentIndex() > 0) {
        params.captureOrientationLock = 1;
        params.captureOrientation = (ui->lockOrientationBox->currentIndex() - 1) * 90;
    }
    // Camera sensors expose their video stream in landscape by default. Rotate
    // the default camera preview to portrait, while preserving an explicit
    // orientation selected by the user.
    if (camera && params.captureOrientationLock == 0) {
        params.captureOrientation = 90;
    }
    params.stayAwake = !camera && ui->stayAwakeCheck->isChecked();
    params.recordFile = ui->recordScreenCheck->isChecked();
    params.recordPath = ui->recordPathEdt->text().trimmed();
    params.recordFileFormat = ui->formatBox->currentText().trimmed();
    params.serverLocalPath = getServerPath();
    params.serverRemotePath = Config::getInstance().getServerPath();
    params.pushFilePath = Config::getInstance().getPushFilePath();
    params.logLevel = Config::getInstance().getLogLevel();
    // Apply an encoder preset (when a preset mode is selected) or the ini default.
    const int codecModeIndex = ui->codecModeBox->currentIndex();
    if (codecModeIndex > 0) {
        const EncoderPreset &preset = EncoderPresetRegistry::all().at(codecModeIndex - 1);
        // Restore from the open dialog's selection, or fall back to the saved tier.
        int level = 1;
        if (m_presetDialog) {
            level = m_presetDialog->selectedLevel();
        } else {
            level = Config::getInstance().getUserBootConfig().presetLevel;
        }
        QString codecOptions;
        quint32 bitRate = 0;
        preset.buildParams(level, codecOptions, bitRate);
        params.codecOptions = codecOptions;
        if (!preset.codecName.isEmpty()) {
            params.codecName = preset.codecName;
        }
        if (bitRate > 0) {
            params.bitRate = bitRate;
        }
    } else {
        params.codecOptions = Config::getInstance().getCodecOptions();
        params.codecName = Config::getInstance().getCodecName();
    }
    params.decodeMode = ui->decodeModeBox->currentIndex();
    // Disabled widgets may remain checked from persisted settings. Advanced
    // display options are not valid for camera capture, so never copy them
    // into camera session parameters.
    if (!camera && m_advancedDisplayGroup && m_advancedDisplayGroup->isChecked()) {
        const int displayMode = m_displayModeBox->currentIndex();
        if (displayMode == 1) {
            bool ok = false;
            const int displayId = m_displayIdEdit->text().trimmed().toInt(&ok);
            if (!ok || displayId < 0) {
                outLog(tr("invalid display ID"));
                failConnectionAttempt(params.serial);
                return;
            }
            params.displayId = displayId;
        } else if (displayMode == 2) {
            params.newDisplay = m_newDisplayEdit->text().trimmed();
            if (params.newDisplay.isEmpty()) {
                // Match scrcpy's flex default (1280x960 at 160 dpi) while
                // keeping the command-line parameter explicit.
                params.newDisplay = "1280x960/160";
            }
            params.flexDisplay = m_flexDisplayCheck->isChecked();
            params.vdSystemDecorations = m_vdSystemDecorationsCheck->isChecked();
            params.vdDestroyContent = m_vdDestroyContentCheck->isChecked();
            params.displayImePolicy = m_displayImePolicyBox->currentData().toString();
        }
        params.keepActive = m_keepActiveCheck->isChecked();
        params.startApp = m_startAppBox->currentData().toString();
        if (params.startApp.isEmpty()) {
            params.startApp = m_startAppBox->currentText().trimmed();
        }
        // scrcpy forbids crop with flex display. Preserve the entered value
        // for a later non-flex session, but never pass it to the server.
        params.crop = params.flexDisplay ? QString() : m_cropEdit->text().trimmed();
    }
    if (params.flexDisplay && (params.newDisplay.isEmpty() || !params.display || !params.crop.isEmpty())) {
        outLog(tr("flex display requires video, a new virtual display, and no crop"));
        failConnectionAttempt(params.serial);
        return;
    }

    const bool needsVirtualDisplayCheck = !params.newDisplay.isEmpty();
    if (!camera && !needsVirtualDisplayCheck) {
        requestDeviceConnection(params);
        return;
    }

    updateConnectionStatus(tr("Checking phone compatibility…"));
    auto *versionAdb = new qsc::AdbProcess(this);
    connect(versionAdb, &qsc::AdbProcess::adbProcessResult, this,
            [this, versionAdb, camera, params](qsc::AdbProcess::ADB_EXEC_RESULT result) {
        if (result == qsc::AdbProcess::AER_SUCCESS_EXEC) {
            bool ok = false;
            const int sdk = versionAdb->getStdOut().trimmed().toInt(&ok);
            const int minimumSdk = camera ? 31 : 29;
            if (ok && sdk >= minimumSdk) {
                requestDeviceConnection(params);
            } else {
                outLog(camera ? tr("camera preview requires Android 12 or later")
                              : tr("virtual display requires Android 10 or later"));
                failConnectionAttempt(params.serial);
            }
            versionAdb->deleteLater();
        } else if (result == qsc::AdbProcess::AER_ERROR_EXEC
                   || result == qsc::AdbProcess::AER_ERROR_START
                   || result == qsc::AdbProcess::AER_ERROR_MISSING_BINARY) {
            outLog(tr("could not verify Android version for camera preview"));
            failConnectionAttempt(params.serial);
            versionAdb->deleteLater();
        }
    });
    versionAdb->execute(params.serial, QStringList() << "shell" << "getprop" << "ro.build.version.sdk");
}

void Dialog::on_refreshCameraBtn_clicked()
{
    const QString serial = ui->serialBox->currentText().trimmed();
    if (serial.isEmpty()) {
        outLog(tr("no device"));
        return;
    }
    if (qsc::IDeviceManage::getInstance().getDevice(serial)) {
        outLog(tr("stop preview first"));
        return;
    }

    ui->refreshCameraBtn->setEnabled(false);
    ui->refreshCameraBtn->setText("...");

    auto *pushAdb = new qsc::AdbProcess(this);
    connect(pushAdb, &qsc::AdbProcess::adbProcessResult, this,
            [this, pushAdb, serial](qsc::AdbProcess::ADB_EXEC_RESULT result) {
        if (result == qsc::AdbProcess::AER_SUCCESS_EXEC) {
            pushAdb->deleteLater();

            auto *listAdb = new qsc::AdbProcess(this);
            connect(listAdb, &qsc::AdbProcess::adbProcessResult, this,
                    [this, listAdb](qsc::AdbProcess::ADB_EXEC_RESULT listResult) {
                if (listResult == qsc::AdbProcess::AER_SUCCESS_START) {
                    return;
                }
                ui->refreshCameraBtn->setText(tr("refresh"));
                ui->refreshCameraBtn->setEnabled(ui->videoSourceBox->currentIndex() == qsc::VIDEO_SOURCE_CAMERA);

                if (listResult != qsc::AdbProcess::AER_SUCCESS_EXEC) {
                    outLog(tr("camera refresh failed"));
                    listAdb->deleteLater();
                    return;
                }

                const QString output = listAdb->getStdOut() + '\n' + listAdb->getErrorOut();
                const QRegularExpression pattern(R"(--camera-id=(\S+)\s+\(([^,\)]+))");
                QRegularExpressionMatchIterator matches = pattern.globalMatch(output);

                const int facingIndex = ui->cameraFacingBox->currentIndex();
                ui->cameraFacingBox->clear();
                ui->cameraFacingBox->addItem(tr("back"));
                ui->cameraFacingBox->addItem(tr("front"));

                int cameraCount = 0;
                while (matches.hasNext()) {
                    const QRegularExpressionMatch match = matches.next();
                    const QString cameraId = match.captured(1);
                    const QString facing = match.captured(2).trimmed();
                    ui->cameraFacingBox->addItem(QString("%1 (%2)").arg(cameraId, facing), cameraId);
                    ++cameraCount;
                }

                ui->cameraFacingBox->setCurrentIndex(qMin(facingIndex, ui->cameraFacingBox->count() - 1));
                outLog(cameraCount ? tr("camera refreshed") : tr("no camera"));
                listAdb->deleteLater();
            });

            QStringList args;
            args << "shell";
            args << QString("CLASSPATH=%1").arg(Config::getInstance().getServerPath());
            args << "app_process" << "/" << "com.genymobile.scrcpy.Server" << "4.1";
            args << "list_cameras=true" << "log_level=info";
            listAdb->execute(serial, args);
        } else if (result == qsc::AdbProcess::AER_ERROR_EXEC
                   || result == qsc::AdbProcess::AER_ERROR_START
                   || result == qsc::AdbProcess::AER_ERROR_MISSING_BINARY) {
            ui->refreshCameraBtn->setText(tr("refresh"));
            ui->refreshCameraBtn->setEnabled(ui->videoSourceBox->currentIndex() == qsc::VIDEO_SOURCE_CAMERA);
            outLog(tr("camera refresh failed"));
            pushAdb->deleteLater();
        }
    });
    pushAdb->push(serial, getServerPath(), Config::getInstance().getServerPath());
}

void Dialog::refreshApps()
{
    const QString serial = ui->serialBox->currentText().trimmed();
    if (serial.isEmpty()) {
        outLog(tr("no device"));
        return;
    }
    if (qsc::IDeviceManage::getInstance().getDevice(serial)) {
        outLog(tr("stop server first"));
        return;
    }

    m_refreshAppsBtn->setEnabled(false);
    m_refreshAppsBtn->setText("...");

    auto restoreRefreshButton = [this]() {
        m_refreshAppsBtn->setText(tr("refresh"));
        m_refreshAppsBtn->setEnabled(ui->videoSourceBox->currentIndex() == qsc::VIDEO_SOURCE_DISPLAY);
    };

    auto *pushAdb = new qsc::AdbProcess(this);
    connect(pushAdb, &qsc::AdbProcess::adbProcessResult, this,
            [this, pushAdb, serial, restoreRefreshButton](qsc::AdbProcess::ADB_EXEC_RESULT result) {
        if (result == qsc::AdbProcess::AER_SUCCESS_EXEC) {
            pushAdb->deleteLater();

            auto *listAdb = new qsc::AdbProcess(this);
            connect(listAdb, &qsc::AdbProcess::adbProcessResult, this,
                    [this, listAdb, restoreRefreshButton](qsc::AdbProcess::ADB_EXEC_RESULT listResult) {
                if (listResult == qsc::AdbProcess::AER_SUCCESS_START) {
                    return;
                }
                restoreRefreshButton();

                if (listResult != qsc::AdbProcess::AER_SUCCESS_EXEC) {
                    outLog(tr("app refresh failed"));
                    listAdb->deleteLater();
                    return;
                }

                const QString selected = m_startAppBox->currentData().toString().isEmpty()
                        ? m_startAppBox->currentText().trimmed()
                        : m_startAppBox->currentData().toString();
                const QString output = listAdb->getStdOut() + '\n' + listAdb->getErrorOut();
                const QRegularExpression pattern(
                        R"(^\s*[\*\-]\s+(.+?)\s+([A-Za-z0-9_]+(?:\.[A-Za-z0-9_]+)+)\s*$)",
                        QRegularExpression::MultilineOption);
                QRegularExpressionMatchIterator matches = pattern.globalMatch(output);

                m_startAppBox->clear();
                m_startAppBox->addItem(QString(), QString());
                int appCount = 0;
                while (matches.hasNext()) {
                    const QRegularExpressionMatch match = matches.next();
                    const QString name = match.captured(1).trimmed();
                    const QString packageName = match.captured(2);
                    m_startAppBox->addItem(QString("%1 (%2)").arg(name, packageName), packageName);
                    ++appCount;
                }

                const int selectedIndex = m_startAppBox->findData(selected);
                if (selectedIndex >= 0) {
                    m_startAppBox->setCurrentIndex(selectedIndex);
                } else {
                    m_startAppBox->setEditText(selected);
                }
                outLog(appCount ? tr("apps refreshed") : tr("no launchable app"));
                listAdb->deleteLater();
            });

            QStringList args;
            args << "shell";
            args << QString("CLASSPATH=%1").arg(Config::getInstance().getServerPath());
            args << "app_process" << "/" << "com.genymobile.scrcpy.Server" << "4.1";
            args << "list_apps=true" << "log_level=info";
            listAdb->execute(serial, args);
        } else if (result == qsc::AdbProcess::AER_ERROR_EXEC
                   || result == qsc::AdbProcess::AER_ERROR_START
                   || result == qsc::AdbProcess::AER_ERROR_MISSING_BINARY) {
            restoreRefreshButton();
            outLog(tr("app refresh failed"));
            pushAdb->deleteLater();
        }
    });
    pushAdb->push(serial, getServerPath(), Config::getInstance().getServerPath());
}

void Dialog::on_stopServerBtn_clicked()
{
    const auto serial = ui->serialBox->currentText().trimmed();
    // A disconnected phone may already have dropped out of the device selector.
    for (auto it = m_recoverableConnections.begin(); it != m_recoverableConnections.end();) {
        if (it->waiting) {
            it = m_recoverableConnections.erase(it);
        } else {
            ++it;
        }
    }
    cancelReconnect(serial);
    m_pendingMirrorAudio.remove(serial);
    if (m_connectionInProgress && !serial.isEmpty() && m_pendingConnectionSerial == serial) {
        finishConnectionAttempt(tr("Ready to connect."));
    }
    if (qsc::IDeviceManage::getInstance().disconnectDevice(serial)) {
        outLog("stop server");
    }
}

void Dialog::on_wirelessConnectBtn_clicked()
{
    connectWirelessTransport(true);
}

void Dialog::connectWirelessTransport(bool startSession)
{
    if (checkAdbRun()) {
        return;
    }
    QString addr = ui->deviceIpEdt->currentText().trimmed();
    if (addr.isEmpty()) {
        outLog("error: device ip is null", false);
        return;
    }

    if (!ui->devicePortEdt->currentText().isEmpty()) {
        addr += ":";
        addr += ui->devicePortEdt->currentText().trimmed();
    } else if (!ui->devicePortEdt->lineEdit()->placeholderText().isEmpty()) {
        addr += ":";
        addr += ui->devicePortEdt->lineEdit()->placeholderText().trimmed();
    } else {
        outLog("error: device port is null", false);
        return;
    }

    // 保存IP历史记录 - 只保存IP部分,不包含端口
    const QString ip = ui->deviceIpEdt->currentText().trimmed();
    if (!ip.isEmpty()) {
        saveIpHistory(ip);
    }
    
    // 保存端口历史记录
    QString port = addr.split(":").last();
    if (!port.isEmpty() && port != ip) {
        savePortHistory(port);
    }

    outLog("wireless connect...", false);
    QStringList adbArgs;
    adbArgs << "connect";
    adbArgs << addr;
    if (!startSession) {
        m_adb.execute("", adbArgs);
        return;
    }
    if (m_connectionInProgress) return;
    beginConnectionAttempt(addr, tr("Connecting to %1…").arg(addr));
    runDeviceOptionAdb(adbArgs, [this, addr](bool ok, const QString &output) {
        if (!m_connectionInProgress || m_pendingConnectionSerial != addr) return;
        if (!ok || (!output.startsWith("connected to ") && !output.startsWith("already connected to "))) {
            if (!output.isEmpty()) outLog(output);
            failConnectionAttempt(addr);
            return;
        }
        on_updateDevice_clicked();
        startServerForSelectedDevice(addr);
    });
}

void Dialog::on_startAdbdBtn_clicked()
{
    if (checkAdbRun()) {
        return;
    }
    outLog("start devices adbd...", false);
    // adb tcpip 5555
    QStringList adbArgs;
    adbArgs << "tcpip";
    adbArgs << "5555";
    m_adb.execute(ui->serialBox->currentText().trimmed(), adbArgs);
}

void Dialog::outLog(const QString &log, bool newLine)
{
    // avoid sub thread update ui
    QString backLog = log;
    QTimer::singleShot(0, this, [this, backLog, newLine]() {
        ui->outEdit->append(backLog);
        if (newLine) {
            ui->outEdit->append("<br/>");
        }
    });
}

bool Dialog::filterLog(const QString &log)
{
    if (log.contains("app_proces")) {
        return true;
    }
    if (log.contains("Unable to set geometry")) {
        return true;
    }
    return false;
}

bool Dialog::checkAdbRun()
{
    if (m_adb.isRuning()) {
        outLog("wait for the end of the current command to run");
    }
    return m_adb.isRuning();
}

void Dialog::on_getIPBtn_clicked()
{
    if (checkAdbRun()) {
        return;
    }

    outLog("get ip...", false);
    // adb -s P7C0218510000537 shell ifconfig wlan0
    // or
    // adb -s P7C0218510000537 shell ip -f inet addr show wlan0
    QStringList adbArgs;
#if 0
    adbArgs << "shell";
    adbArgs << "ip";
    adbArgs << "-f";
    adbArgs << "inet";
    adbArgs << "addr";
    adbArgs << "show";
    adbArgs << "wlan0";
#else
    adbArgs << "shell";
    adbArgs << "ifconfig";
    adbArgs << "wlan0";
#endif
    m_adb.execute(ui->serialBox->currentText().trimmed(), adbArgs);
}

void Dialog::getIPbyIp()
{
    if (checkAdbRun()) {
        return;
    }

    QStringList adbArgs;
    adbArgs << "shell";
    adbArgs << "ip -o a";

    m_adb.execute(ui->serialBox->currentText().trimmed(), adbArgs);
}

void Dialog::beginConnectionAttempt(const QString &serial, const QString &status)
{
    m_connectionInProgress = true;
    m_pendingConnectionSerial = serial;
    m_autoUpdatetimer.stop();
    ui->usbConnectBtn->setEnabled(false);
    ui->wifiConnectBtn->setEnabled(false);
    ui->startServerBtn->setEnabled(false);
    ui->connectedPhoneList->setEnabled(false);
    m_connectionDiagnosticsButton->hide();
    m_connectionProgressBar->show();
    updateConnectionStatus(status);
}

void Dialog::updateConnectionStatus(const QString &status)
{
    if (!m_connectionStatusLabel) {
        return;
    }
    m_displayedSerial.clear();
    m_connectionStatusLabel->setText(status);
    m_connectionStatusLabel->setToolTip(status);
}

void Dialog::finishConnectionAttempt(const QString &status)
{
    m_connectionInProgress = false;
    m_pendingConnectionSerial.clear();
    ui->usbConnectBtn->setEnabled(true);
    ui->wifiConnectBtn->setEnabled(true);
    ui->startServerBtn->setEnabled(true);
    ui->connectedPhoneList->setEnabled(true);
    m_connectionProgressBar->hide();
    m_connectionDiagnosticsButton->hide();
    updateConnectionStatus(status);
    if (ui->autoUpdatecheckBox->isChecked()) {
        m_autoUpdatetimer.start(5000);
    }
}

void Dialog::failConnectionAttempt(const QString &serial, const QString &failureMessage)
{
    const QString deviceName = serial.isEmpty() ? QString() : connectionDeviceLabel(serial);
    const QString status = !failureMessage.isEmpty()
        ? failureMessage
        : deviceName.isEmpty()
            ? tr("The connection failed. Open Diagnostics for details.")
            : tr("Connection to %1 failed. Open Diagnostics for details.").arg(deviceName);
    m_connectionInProgress = false;
    m_pendingConnectionSerial.clear();
    ui->usbConnectBtn->setEnabled(true);
    ui->wifiConnectBtn->setEnabled(true);
    ui->startServerBtn->setEnabled(true);
    ui->connectedPhoneList->setEnabled(true);
    m_connectionProgressBar->hide();
    m_connectionDiagnosticsButton->show();
    updateConnectionStatus(status);
    if (ui->autoUpdatecheckBox->isChecked()) {
        m_autoUpdatetimer.start(5000);
    }
}

QString Dialog::connectionDeviceLabel(const QString &serial)
{
    const QString nickname = Config::getInstance().getNickName(serial).trimmed();
    return nickname.isEmpty() ? serial : nickname;
}

void Dialog::requestDeviceConnection(qsc::DeviceParams params)
{
    MirrorAudio audio;
    params.audioSource = qsc::AUDIO_SOURCE_NONE;
    const auto mode = static_cast<StartupAudioMode>(ui->startAudioModeBox->currentIndex());
    if (params.display && params.videoSource == qsc::VIDEO_SOURCE_DISPLAY && mode != StartupAudioMode::Off
        && m_audioOutput.targetSerial().isEmpty() && m_pendingMirrorAudio.isEmpty()) {
        const int quality = qBound(0, ui->startAudioQualityBox->currentIndex(), 4);
        const int bitrate = startupAudioBitRates[quality];
        audio.mode = mode;
        audio.native = quality != 0;
        audio.bufferMs = startupAudioBuffersMs[qBound(0, ui->startAudioBufferBox->currentIndex(), 2)];
        if (audio.native) {
            audio.retryParams = params;
            params.audioSource = mode == StartupAudioMode::PlayAndMutePhone ? qsc::AUDIO_SOURCE_OUTPUT : qsc::AUDIO_SOURCE_PLAYBACK_DUP;
            const bool useAac = bitrate > 0 && qsc::isNativeAacDecodingAvailable();
            params.audioCodec = useAac ? QStringLiteral("aac") : QStringLiteral("raw");
            if (useAac) {
                params.audioBitRate = bitrate;
            } else if (bitrate > 0) {
                outLog(tr("AAC decoding is unavailable on this computer. Using uncompressed native audio."));
            }
        }
    }
    startDeviceConnection(params, audio);
}

void Dialog::startDeviceConnection(qsc::DeviceParams params, const MirrorAudio &audio)
{
    params.scid = QRandomGenerator::global()->bounded(1, 10000) & 0x7FFFFFFF;
    updateConnectionStatus(tr("Starting the phone server and opening video/control channels…"));
    m_audioOutput.retryPhoneVolumeRestore(params.serial);
    if (audio.mode != StartupAudioMode::Off) {
        m_pendingMirrorAudio.insert(params.serial, audio);
    }
    QTcpServer controlPort;
    if (params.controlOnly) {
        if (!controlPort.listen(QHostAddress::LocalHost)) {
            failConnectionAttempt(params.serial);
            return;
        }
        params.localPort = controlPort.serverPort();
        controlPort.close();
        m_controlOnlyWindows.insert(params.serial, {});
    }
    rememberConnection(params);
    if (!qsc::IDeviceManage::getInstance().connectDevice(params)) {
        m_controlOnlyWindows.remove(params.serial);
        m_pendingMirrorAudio.remove(params.serial);
        cancelReconnect(params.serial);
        failConnectionAttempt(params.serial);
    }
}

bool Dialog::retryNativeAudioStartup(const QString &serial, const MirrorAudio &audio, bool reachedDevice)
{
    if (!audio.native || !m_connectionInProgress || m_pendingConnectionSerial != serial) {
        return false;
    }
    // Retry once after DeviceManage has removed the failed connection.
    auto retry = audio;
    retry.native = false;
    if (reachedDevice) {
        retry.retryParams.startApp.clear();
    }
    cancelReconnect(serial);
    QTimer::singleShot(0, this, [this, serial, retry] {
        if (m_connectionInProgress && m_pendingConnectionSerial == serial) {
            // The failed Forward session can still be removing its ADB mapping.
            QTcpServer localPort;
            if (!localPort.listen(QHostAddress::LocalHost)) {
                failConnectionAttempt(serial);
                return;
            }
            auto params = retry.retryParams;
            params.localPort = localPort.serverPort();
            localPort.close();
            outLog(tr("Native audio is unavailable on %1. Switching to sndcpy.").arg(serial));
            startDeviceConnection(params, retry);
        }
    });
    return true;
}

void Dialog::startMirrorSndcpy(const QString &serial, const MirrorAudio &audio)
{
    if (m_audioOutput.targetSerial().isEmpty() &&
        m_audioOutput.start(serial, sndcpyPort, audio.mode == StartupAudioMode::PlayAndMutePhone, audio.bufferMs)) {
        m_mirrorAudioSerial = serial;
    }
}

void Dialog::startMirrorNativeAudio(const QPointer<qsc::IDevice> &device, const MirrorAudio &audio)
{
    const QString serial = device->getSerial();
    if (!m_audioOutput.startNative(serial, audio.bufferMs)) {
        device->stopNativeAudio();
        outLog(tr("Could not start audio output on the computer."));
        return;
    }
    m_mirrorAudioSerial = serial;
    connect(device, &qsc::IDevice::nativeAudioPcm, this, [this, serial](const QByteArray &pcm) {
        m_audioOutput.pushNativePcm(serial, pcm);
    });
    connect(device, &qsc::IDevice::nativeAudioFailed, this, [this, device, serial, audio] {
        if (!device || m_mirrorAudioSerial != serial || !m_audioOutput.isNative()) {
            return;
        }
        device->stopNativeAudio();
        m_mirrorAudioSerial.clear();
        m_audioOutput.stop();
        outLog(tr("Native audio is unavailable on %1. Switching to sndcpy.").arg(serial));
        startMirrorSndcpy(serial, audio);
    }, Qt::QueuedConnection);
}

void Dialog::onDeviceConnected(bool success, const QString &serial, const QString &deviceName, const QSize &size)
{
    if (m_controlOnlyWindows.contains(serial)) {
        const auto device = qsc::IDeviceManage::getInstance().getDevice(serial);
        if (!success || !device) {
            m_controlOnlyWindows.remove(serial);
            cancelReconnect(serial);
            failConnectionAttempt(serial);
            return;
        }
        auto *window = new ControlOnlyWindow(device, this);
        m_controlOnlyWindows.insert(serial, window);
        connect(window, &ControlOnlyWindow::manualDisconnect, this, [this, serial] { cancelReconnect(serial); });
        auto session = m_recoverableConnections.find(serial);
        if (session != m_recoverableConnections.end()) session->connected = true;
        window->show();
        finishConnectionAttempt(tr("Control without display connected to %1.").arg(connectionDeviceLabel(serial)));
        return;
    }
    if (!success) {
        const MirrorAudio audio = m_pendingMirrorAudio.take(serial);
        cancelReconnect(serial);
        if (!retryNativeAudioStartup(serial, audio, false)) {
            failConnectionAttempt(serial);
        }
        return;
    }
    const MirrorAudio audio = m_pendingMirrorAudio.value(serial);

    const QString displayName = deviceName.trimmed().isEmpty() ? connectionDeviceLabel(serial) : deviceName.trimmed();
    if (m_connectionInProgress && m_pendingConnectionSerial == serial) {
        updateConnectionStatus(tr("Connected to %1. Opening the mirror window…").arg(displayName));
    }

    auto videoForm = new VideoForm(ui->framelessCheck->isChecked(), Config::getInstance().getSkin(), ui->showToolbar->isChecked(), ui->decodeModeBox->currentIndex());
    videoForm->setSerial(serial);
    connect(videoForm, &VideoForm::manualCloseRequested, this, [this, serial] {
        m_pendingMirrorAudio.remove(serial);
        cancelReconnect(serial);
    });

    auto device = qsc::IDeviceManage::getInstance().getDevice(serial);
    if (!device) {
        m_pendingMirrorAudio.remove(serial);
        videoForm->deleteLater();
        failConnectionAttempt(serial);
        return;
    }
    auto usb = m_recoverableConnections.find(serial);
    if (usb != m_recoverableConnections.end()) {
        usb->connected = true;
    }
    device->setUserData(static_cast<void*>(videoForm));
    device->registerDeviceObserver(videoForm);
    if (audio.native) {
        startMirrorNativeAudio(device, audio);
    } else if (audio.mode != StartupAudioMode::Off) {
        startMirrorSndcpy(serial, audio);
    }
    videoForm->showFPS(ui->fpsCheck->isChecked());

    if (ui->alwaysTopCheck->isChecked()) {
        videoForm->staysOnTop();
    }

    QString titleName = Config::getInstance().getNickName(serial);
    if (titleName.isEmpty()) {
        titleName = Config::getInstance().getTitle();
    }
    videoForm->setWindowTitle(titleName + "-" + serial);
    videoForm->updateShowSize(size);

    const bool deviceVer = size.height() > size.width();
    const QRect rc = Config::getInstance().getRect(serial);
    const bool rcVer = rc.height() > rc.width();
    if (rc.isValid() && (deviceVer == rcVer)) {
        videoForm->restoreWindowGeometry(rc);
    }

    QPointer<VideoForm> videoFormPointer(videoForm);
    const bool maximized = Config::getInstance().wasVideoWindowMaximized(serial);
    const auto showMirror = [this, videoFormPointer, serial, displayName, maximized]() {
        const auto device = qsc::IDeviceManage::getInstance().getDevice(serial);
        if (!videoFormPointer || !device || device->getUserData() != videoFormPointer.data()) {
            return;
        }
        m_pendingMirrorAudio.remove(serial);
        if (maximized) {
            videoFormPointer->showMaximized();
        } else {
            videoFormPointer->show();
        }
        m_displayingDevices.append(qMakePair(serial, displayName));
        const QString status = tr("Now displaying %1 (%2).").arg(displayName).arg(serial);
        if (m_connectionInProgress && m_pendingConnectionSerial == serial) {
            finishConnectionAttempt(status);
            m_displayedSerial = serial;
        } else if (!m_connectionInProgress) {
            updateConnectionStatus(status);
            m_displayedSerial = serial;
        }
    };

#ifdef Q_OS_WIN32
    // Keep the phone window from visibly passing through intermediate sizes.
    QTimer::singleShot(200, this, showMirror);
#else
    showMirror();
#endif

    GroupController::instance().addDevice(serial);
}

void Dialog::onDeviceDisconnected(QString serial)
{
    const bool controlOnly = m_controlOnlyWindows.contains(serial);
    if (controlOnly) {
        const auto window = m_controlOnlyWindows.take(serial);
        if (window) {
            window->deviceDisconnected();
        }
        if (!m_connectionInProgress) {
            updateConnectionStatus(tr("Control without display disconnected."));
        }
    }
    const auto audio = m_pendingMirrorAudio.take(serial);
    if (m_mirrorAudioSerial == serial) {
        m_mirrorAudioSerial.clear();
        if (m_audioOutput.targetSerial() == serial) {
            m_audioOutput.stop();
        }
    }
    auto usb = m_recoverableConnections.find(serial);
    if (usb != m_recoverableConnections.end()) {
        if (usb->connected && usb->transportConfirmed && Config::getInstance().reconnectUsbMirror()) {
            usb->connected = false;
            usb->waiting = true;
            usb->reconnectDeadline = QDeadlineTimer(30000);
        } else {
            cancelReconnect(serial);
        }
    }
    if (controlOnly) return;
    if (m_connectionInProgress && m_pendingConnectionSerial == serial) {
        if (!retryNativeAudioStartup(serial, audio, true)) {
            failConnectionAttempt(serial);
        }
    }
    for (int i = m_displayingDevices.size() - 1; i >= 0; --i) {
        if (m_displayingDevices.at(i).first == serial) {
            m_displayingDevices.removeAt(i);
        }
    }
    if (!m_connectionInProgress && m_displayedSerial == serial) {
        if (m_displayingDevices.isEmpty()) {
            updateConnectionStatus(tr("Ready to connect."));
        } else {
            const auto &remaining = m_displayingDevices.constLast();
            updateConnectionStatus(tr("Now displaying %1 (%2).").arg(remaining.second, remaining.first));
            m_displayedSerial = remaining.first;
        }
    }
    GroupController::instance().removeDevice(serial);
    auto device = qsc::IDeviceManage::getInstance().getDevice(serial);
    if (!device) {
        return;
    }
    auto data = device->getUserData();
    if (data) {
        VideoForm* vf = static_cast<VideoForm*>(data);
        qsc::IDeviceManage::getInstance().getDevice(serial)->deRegisterDeviceObserver(vf);
        vf->closeAfterDisconnect();
        vf->deleteLater();
    }
}

void Dialog::on_wirelessDisConnectBtn_clicked()
{
    if (checkAdbRun()) {
        return;
    }
    QString addr = ui->deviceIpEdt->currentText().trimmed();
    const QString port = ui->devicePortEdt->currentText().trimmed();
    if (!addr.isEmpty() && !port.isEmpty()) {
        addr += QLatin1Char(':') + port;
    }
    if (!addr.isEmpty() && port.isEmpty()) {
        const QString defaultPort = ui->devicePortEdt->lineEdit()->placeholderText().trimmed();
        if (!defaultPort.isEmpty()) addr += QLatin1Char(':') + defaultPort;
    }
    if (addr.isEmpty()) {
        const auto serials = m_recoverableConnections.keys();
        for (const auto &serial : serials) {
            if (DeviceOptionState::isWirelessSerial(serial)) cancelReconnect(serial);
        }
    } else {
        cancelReconnect(addr);
    }
    outLog("wireless disconnect...", false);
    QStringList adbArgs;
    adbArgs << "disconnect";
    adbArgs << addr;
    m_adb.execute("", adbArgs);
}

void Dialog::on_selectRecordPathBtn_clicked()
{
    QFileDialog::Options options = QFileDialog::DontResolveSymlinks | QFileDialog::ShowDirsOnly;
    QString directory = QFileDialog::getExistingDirectory(this, tr("select path"), "", options);
    ui->recordPathEdt->setText(directory);
}

void Dialog::on_recordPathEdt_textChanged(const QString &arg1)
{
    ui->recordPathEdt->setToolTip(arg1.trimmed());
    ui->notDisplayCheck->setCheckable(!arg1.trimmed().isEmpty());
}

void Dialog::on_adbCommandBtn_clicked()
{
    execAdbCmd();
}

void Dialog::on_stopAdbBtn_clicked()
{
    cancelReconnect();
    m_adb.kill();
}

void Dialog::on_clearOut_clicked()
{
    ui->outEdit->clear();
}

void Dialog::on_stopAllServerBtn_clicked()
{
    cancelReconnect();
    m_pendingMirrorAudio.clear();
    if (m_connectionInProgress && !m_pendingConnectionSerial.isEmpty()) {
        finishConnectionAttempt(tr("Ready to connect."));
    }
    qsc::IDeviceManage::getInstance().disconnectAllDevice();
}

void Dialog::on_recordScreenCheck_clicked(bool checked)
{
    if (!checked) {
        return;
    }

    QString fileDir(ui->recordPathEdt->text().trimmed());
    if (fileDir.isEmpty()) {
        qWarning() << "please select record save path!!!";
        ui->recordScreenCheck->setChecked(false);
    }
}

void Dialog::on_usbConnectBtn_clicked()
{
    if (m_connectionInProgress) {
        return;
    }
    beginConnectionAttempt(QString(), tr("Discovering connected USB devices…"));
    updateConnectionStatus(tr("Discovering connected USB devices…"));
    on_updateDevice_clicked();
    delayMs(200);

    const int firstUsbDevice = findDeviceFromeSerialBox(false);
    if (firstUsbDevice == -1) {
        const QString failure = tr("No USB device found. Open Diagnostics for details.");
        outLog(tr("No USB device found."));
        failConnectionAttempt(QString(), failure);
        return;
    }
    ui->serialBox->setCurrentIndex(firstUsbDevice);
    const QString existingSerial = ui->serialBox->currentText().trimmed();
    if (focusExistingDeviceWindow(existingSerial)) {
        return;
    }

    updateConnectionStatus(tr("Preparing USB connection…"));
    on_stopAllServerBtn_clicked();
    delayMs(200);

    updateConnectionStatus(tr("Discovering connected USB devices…"));
    on_updateDevice_clicked();
    delayMs(200);
    const int refreshedUsbDevice = findDeviceFromeSerialBox(false);
    if (refreshedUsbDevice == -1) {
        const QString failure = tr("No USB device found. Open Diagnostics for details.");
        outLog(tr("No USB device found."));
        failConnectionAttempt(QString(), failure);
        return;
    }
    ui->serialBox->setCurrentIndex(refreshedUsbDevice);

    const QString serial = ui->serialBox->currentText().trimmed();
    m_pendingConnectionSerial = serial;
    updateConnectionStatus(tr("Connecting to %1…").arg(connectionDeviceLabel(serial)));
    startServerForSelectedDevice();
}

int Dialog::findDeviceFromeSerialBox(bool wifi)
{
    const auto matches = [this, wifi](int index) {
        const QString serial = ui->serialBox->itemText(index);
        return !serial.isEmpty() && !serial.startsWith("emulator-")
            && DeviceOptionState::isWirelessSerial(serial) == wifi;
    };
    const int selected = ui->serialBox->currentIndex();
    if (selected >= 0 && matches(selected)) return selected;
    for (int index = 0; index < ui->serialBox->count(); ++index) {
        if (matches(index)) return index;
    }
    return -1;
}

void Dialog::on_wifiConnectBtn_clicked()
{
    if (m_connectionInProgress) {
        return;
    }
    const int existing = findDeviceFromeSerialBox(true);
    if (existing >= 0) {
        ui->serialBox->setCurrentIndex(existing);
        on_startServerBtn_clicked();
        return;
    }
    beginConnectionAttempt(QString(), tr("Preparing wireless connection…"));

    on_stopAllServerBtn_clicked();
    delayMs(200);

    updateConnectionStatus(tr("Discovering connected USB devices…"));
    on_updateDevice_clicked();
    delayMs(200);

    const int firstUsbDevice = findDeviceFromeSerialBox(false);
    if (firstUsbDevice == -1) {
        const QString failure = tr("No USB device found. Open Diagnostics for details.");
        outLog(tr("No USB device found."));
        failConnectionAttempt(QString(), failure);
        return;
    }
    ui->serialBox->setCurrentIndex(firstUsbDevice);

    updateConnectionStatus(tr("Reading the phone IP address…"));
    on_getIPBtn_clicked();
    delayMs(200);

    updateConnectionStatus(tr("Enabling wireless ADB…"));
    on_startAdbdBtn_clicked();
    delayMs(1000);

    updateConnectionStatus(tr("Connecting to the phone over Wi-Fi…"));
    connectWirelessTransport(false);
    delayMs(2000);

    updateConnectionStatus(tr("Discovering the wireless phone connection…"));
    on_updateDevice_clicked();
    delayMs(200);

    const int firstWifiDevice = findDeviceFromeSerialBox(true);
    if (firstWifiDevice == -1) {
        const QString failure = tr("No wireless device found. Open Diagnostics for details.");
        outLog(tr("No wireless device found."));
        failConnectionAttempt(QString(), failure);
        return;
    }
    ui->serialBox->setCurrentIndex(firstWifiDevice);

    const QString serial = ui->serialBox->currentText().trimmed();
    m_pendingConnectionSerial = serial;
    updateConnectionStatus(tr("Connecting to %1…").arg(connectionDeviceLabel(serial)));
    startServerForSelectedDevice();
}

void Dialog::on_connectedPhoneList_itemClicked(QListWidgetItem *item)
{
    if (m_connectionInProgress) {
        return;
    }
    ui->serialBox->setCurrentIndex(ui->connectedPhoneList->row(item));
    on_startServerBtn_clicked();
}

void Dialog::on_updateNameBtn_clicked()
{
    if (ui->serialBox->count() != 0) {
        if (ui->userNameEdt->text().isEmpty()) {
            Config::getInstance().setNickName(ui->serialBox->currentText(), "Phone");
        } else {
            Config::getInstance().setNickName(ui->serialBox->currentText(), ui->userNameEdt->text());
        }

        on_updateDevice_clicked();

        qDebug() << "Update OK!";
    } else {
        qWarning() << "No device is connected!";
    }
}

void Dialog::on_useSingleModeCheck_clicked()
{
    if (ui->useSingleModeCheck->isChecked()) {
        ui->rightWidget->hide();
    } else {
        ui->rightWidget->show();
    }

    adjustSize();
}

void Dialog::on_serialBox_currentIndexChanged(const QString &arg1)
{
    ui->userNameEdt->setText(Config::getInstance().getNickName(arg1));
}

quint32 Dialog::getBitRate()
{
    return ui->bitRateEdit->text().trimmed().toUInt() *
            (ui->bitRateBox->currentText() == QString("Mbps") ? 1000000 : 1000);
}

const QString &Dialog::getServerPath()
{
    static QString serverPath;
    if (serverPath.isEmpty()) {
        serverPath = QString::fromLocal8Bit(qgetenv("QTSCRCPY_SERVER_PATH"));
        QFileInfo fileInfo(serverPath);
        if (serverPath.isEmpty() || !fileInfo.isFile()) {
            serverPath = QCoreApplication::applicationDirPath() + "/scrcpy-server";
        }
    }
    return serverPath;
}

void Dialog::on_startAudioBtn_clicked()
{
    if (ui->serialBox->count() == 0) {
        qWarning() << "No device is connected!";
        return;
    }

    if (m_audioOutput.isNative() || !m_pendingMirrorAudio.isEmpty()) {
        stopAudio();
    }
    if (m_audioOutput.start(ui->serialBox->currentText(), sndcpyPort)) {
        m_mirrorAudioSerial.clear();
    }
}

void Dialog::on_stopAudioBtn_clicked()
{
    stopAudio();
}

void Dialog::stopAudio()
{
    auto &deviceManager = qsc::IDeviceManage::getInstance();
    if (m_audioOutput.isNative()) {
        if (auto device = deviceManager.getDevice(m_audioOutput.targetSerial())) {
            device->stopNativeAudio();
        }
    }
    for (auto it = m_pendingMirrorAudio.cbegin(); it != m_pendingMirrorAudio.cend(); ++it) {
        if (it->native) {
            if (auto device = deviceManager.getDevice(it.key())) {
                device->stopNativeAudio();
            }
        }
    }
    m_pendingMirrorAudio.clear();
    m_mirrorAudioSerial.clear();
    m_audioOutput.stop();
}

void Dialog::on_installSndcpyBtn_clicked()
{
    if (ui->serialBox->count() == 0) {
        qWarning() << "No device is connected!";
        return;
    }
    m_audioOutput.installonly(ui->serialBox->currentText(), sndcpyPort);
}

void Dialog::on_autoUpdatecheckBox_toggled(bool checked)
{
    if (checked && !m_connectionInProgress) {
        m_autoUpdatetimer.start(5000);
    } else {
        m_autoUpdatetimer.stop();
    }
}

void Dialog::loadIpHistory()
{
    QStringList ipList = Config::getInstance().getIpHistory();
    ui->deviceIpEdt->clear();
    ui->deviceIpEdt->addItems(ipList);

    if (ui->deviceIpEdt->lineEdit()) {
        ui->deviceIpEdt->lineEdit()->setFrame(false);
        ui->deviceIpEdt->lineEdit()->setTextMargins(0, 0, 0, 0);
        ui->deviceIpEdt->lineEdit()->setMaxLength(128);
        ui->deviceIpEdt->lineEdit()->setPlaceholderText("192.168.0.1");
    }
}

void Dialog::saveIpHistory(const QString &ip)
{
    if (ip.isEmpty()) {
        return;
    }
    
    Config::getInstance().saveIpHistory(ip);
    
    // 更新ComboBox
    loadIpHistory();
    ui->deviceIpEdt->setCurrentText(ip);
}

void Dialog::showIpEditMenu(const QPoint &pos)
{
    QMenu *menu = ui->deviceIpEdt->lineEdit()->createStandardContextMenu();
    menu->addSeparator();
    
    QAction *clearHistoryAction = new QAction(tr("Clear History"), menu);
    connect(clearHistoryAction, &QAction::triggered, this, [this]() {
        Config::getInstance().clearIpHistory();
        loadIpHistory();
    });
    
    menu->addAction(clearHistoryAction);
    menu->exec(ui->deviceIpEdt->lineEdit()->mapToGlobal(pos));
    delete menu;
}

void Dialog::loadPortHistory()
{
    QStringList portList = Config::getInstance().getPortHistory();
    ui->devicePortEdt->clear();
    ui->devicePortEdt->addItems(portList);

    if (ui->devicePortEdt->lineEdit()) {
        ui->devicePortEdt->lineEdit()->setFrame(false);
        ui->devicePortEdt->lineEdit()->setTextMargins(0, 0, 0, 0);
        ui->devicePortEdt->lineEdit()->setMaxLength(6);
        ui->devicePortEdt->lineEdit()->setPlaceholderText("5555");
    }
}

void Dialog::savePortHistory(const QString &port)
{
    if (port.isEmpty()) {
        return;
    }
    
    Config::getInstance().savePortHistory(port);
    
    // 更新ComboBox
    loadPortHistory();
    ui->devicePortEdt->setCurrentText(port);
}

void Dialog::showPortEditMenu(const QPoint &pos)
{
    QMenu *menu = ui->devicePortEdt->lineEdit()->createStandardContextMenu();
    menu->addSeparator();
    
    QAction *clearHistoryAction = new QAction(tr("Clear History"), menu);
    connect(clearHistoryAction, &QAction::triggered, this, [this]() {
        Config::getInstance().clearPortHistory();
        loadPortHistory();
    });
    
    menu->addAction(clearHistoryAction);
    menu->exec(ui->devicePortEdt->lineEdit()->mapToGlobal(pos));
    delete menu;
}


void Dialog::on_codecModeBox_currentIndexChanged(int index)
{
    // Block signals while updating bitrate to avoid recursive calls
    ui->bitRateEdit->blockSignals(true);
    ui->bitRateBox->blockSignals(true);

    const EncoderPreset *preset = nullptr;
    if (index > 0) {
        preset = &EncoderPresetRegistry::all().at(index - 1);
    }

    if (index == 0) {
        // Default: restore previous settings
        if (m_prevBitRate == 0) {
            ui->bitRateEdit->setText("2");
            ui->bitRateBox->setCurrentText("Mbps");
        } else if (m_prevBitRate % 1000000 == 0) {
            ui->bitRateEdit->setText(QString::number(m_prevBitRate / 1000000));
            ui->bitRateBox->setCurrentText("Mbps");
        } else {
            ui->bitRateEdit->setText(QString::number(m_prevBitRate / 1000));
            ui->bitRateBox->setCurrentText("Kbps");
        }
        // Restore previous max size
        ui->maxSizeBox->setCurrentIndex(m_prevMaxSizeIndex);
    } else {
        // Preset mode: save current settings for Default-mode restoration
        m_prevBitRate = getBitRate();
        m_prevMaxSizeIndex = ui->maxSizeBox->currentIndex();

        // Sync bitrate & maxSize to match the saved encoder tier
        UserBootConfig config = Config::getInstance().getUserBootConfig();
        int level = config.presetLevel;
        quint32 bitrate = preset->levelBitRate(level);
        if (bitrate > 0) {
            if (bitrate % 1000000 == 0) {
                ui->bitRateEdit->setText(QString::number(bitrate / 1000000));
                ui->bitRateBox->setCurrentText("Mbps");
            } else {
                ui->bitRateEdit->setText(QString::number(bitrate / 1000));
                ui->bitRateBox->setCurrentText("Kbps");
            }
        }
        int maxSizeIdx = preset->levelMaxSizeIndex(level);
        if (maxSizeIdx >= 0) {
            ui->maxSizeBox->setCurrentIndex(maxSizeIdx);
        }
    }

    // Show the encoder settings button only for presets with adjustable tiers
    ui->presetConfigBtn->setVisible(preset && preset->levelCount() >= 2);

    ui->bitRateEdit->blockSignals(false);
    ui->bitRateBox->blockSignals(false);
}

void Dialog::on_presetConfigBtn_clicked()
{
    const int codecModeIndex = ui->codecModeBox->currentIndex();
    if (codecModeIndex <= 0) {
        return;
    }
    const EncoderPreset &preset = EncoderPresetRegistry::all().at(codecModeIndex - 1);

    // (Re)create the dialog when the selected preset changes.
    if (!m_presetDialog || m_presetDialog->presetId() != preset.id) {
        m_presetDialog = new PresetConfigDialog(preset, this);
        // Only restore the saved tier on first creation — subsequent opens
        // preserve the user's last selection in the dialog.
        UserBootConfig bootConfig = Config::getInstance().getUserBootConfig();
        m_presetDialog->setLevel(bootConfig.presetLevel);

        // Sync bitrate & maxSize UI in real-time as the user switches tiers.
        connect(m_presetDialog.data(), &PresetConfigDialog::levelChanged,
                this, &Dialog::syncPresetLevelToUi);
    }

    m_presetDialog->exec();

    // Sync after dialog closes — covers the case where the initial tier was
    // restored via setLevel() above and no levelChanged signal fired.
    syncPresetLevelToUi();
}

void Dialog::syncPresetLevelToUi()
{
    const int codecModeIndex = ui->codecModeBox->currentIndex();
    if (codecModeIndex <= 0 || !m_presetDialog) {
        return;
    }
    const EncoderPreset &preset = EncoderPresetRegistry::all().at(codecModeIndex - 1);
    int level = m_presetDialog->selectedLevel();

    // Update bitrate
    quint32 bitrate = preset.levelBitRate(level);
    if (bitrate > 0) {
        ui->bitRateEdit->blockSignals(true);
        ui->bitRateBox->blockSignals(true);
        if (bitrate % 1000000 == 0) {
            ui->bitRateEdit->setText(QString::number(bitrate / 1000000));
            ui->bitRateBox->setCurrentText("Mbps");
        } else {
            ui->bitRateEdit->setText(QString::number(bitrate / 1000));
            ui->bitRateBox->setCurrentText("Kbps");
        }
        ui->bitRateEdit->blockSignals(false);
        ui->bitRateBox->blockSignals(false);
    }

    // Update max size (only when the tier prescribes one)
    int maxSizeIdx = preset.levelMaxSizeIndex(level);
    if (maxSizeIdx >= 0) {
        ui->maxSizeBox->setCurrentIndex(maxSizeIdx);
    }
}

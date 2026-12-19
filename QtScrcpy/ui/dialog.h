#ifndef DIALOG_H
#define DIALOG_H

#include <QWidget>
#include <QPointer>
#include <QMessageBox>
#include <QMenu>
#include <QSystemTrayIcon>
#include <QListWidget>
#include <QTimer>
#include <QDeadlineTimer>
#include <QHash>

#include <functional>


#include "adbprocess.h"
#include "../QtScrcpyCore/include/QtScrcpyCore.h"
#include "audio/audiooutput.h"
#include "presetconfigdialog.h"

namespace Ui
{
    class Widget;
}

class QYUVOpenGLWidget;
class QComboBox;
class QLineEdit;
class QCheckBox;
class QGroupBox;
class QPushButton;
class QProgressBar;
class QLabel;
class QTabWidget;
class QSpinBox;
class QProcess;
class ControlOnlyWindow;
enum class StartupAudioMode;
class Dialog : public QWidget
{
    Q_OBJECT

public:
    explicit Dialog(QWidget *parent = 0);
    ~Dialog();

    void outLog(const QString &log, bool newLine = true);
    bool filterLog(const QString &log);
    void getIPbyIp();
    // show the main window (e.g. when hidden in the tray) and give it focus
    void bringToFront();

private slots:
    void onDeviceConnected(bool success, const QString& serial, const QString& deviceName, const QSize& size);
    void onDeviceDisconnected(QString serial);

    void on_updateDevice_clicked();
    void on_startServerBtn_clicked();
    void on_stopServerBtn_clicked();
    void on_wirelessConnectBtn_clicked();
    void on_startAdbdBtn_clicked();
    void on_getIPBtn_clicked();
    void on_wirelessDisConnectBtn_clicked();
    void on_selectRecordPathBtn_clicked();
    void on_recordPathEdt_textChanged(const QString &arg1);
    void on_adbCommandBtn_clicked();
    void on_stopAdbBtn_clicked();
    void on_clearOut_clicked();
    void on_stopAllServerBtn_clicked();
    void on_recordScreenCheck_clicked(bool checked);
    void on_usbConnectBtn_clicked();
    void on_wifiConnectBtn_clicked();
    void on_connectedPhoneList_itemClicked(QListWidgetItem *item);
    void on_updateNameBtn_clicked();
    void on_useSingleModeCheck_clicked();
    void on_serialBox_currentIndexChanged(const QString &arg1);

    void on_startAudioBtn_clicked();

    void on_stopAudioBtn_clicked();

    void on_installSndcpyBtn_clicked();

    void on_autoUpdatecheckBox_toggled(bool checked);

    void on_codecModeBox_currentIndexChanged(int index);
    void on_presetConfigBtn_clicked();

    void on_videoSourceBox_currentIndexChanged(int index);
    void on_refreshCameraBtn_clicked();

    void showIpEditMenu(const QPoint &pos);

private:
    bool checkAdbRun();
    void initUI();
    void updateBootConfig(bool toView = true);
    void execAdbCmd();
    void delayMs(int ms);
    void slotActivated(QSystemTrayIcon::ActivationReason reason);
    int findDeviceFromeSerialBox(bool wifi);
    quint32 getBitRate();
    const QString &getServerPath();
    void initAdvancedConfigUi(QWidget *parent);
    void loadAdvancedConfig();
    void saveAdvancedConfig();
    void openUserDirectory(const QString &path);
    void refreshApps();
    void updateVideoSourceUi();
    void initAdvancedDisplayUi();
    void updateAdvancedDisplayUi();
    void loadIpHistory();
    void saveIpHistory(const QString &ip);
    void loadPortHistory();
    void savePortHistory(const QString &port);

    void showPortEditMenu(const QPoint &pos);
    void syncPresetLevelToUi();
    void beginConnectionAttempt(const QString &serial, const QString &status);
    void updateConnectionStatus(const QString &status);
    void finishConnectionAttempt(const QString &status);
    void failConnectionAttempt(const QString &serial, const QString &failureMessage = QString());
    QString connectionDeviceLabel(const QString &serial);
    bool focusExistingDeviceWindow(const QString &serial);
    void startServerForSelectedDevice(const QString &targetSerial = {});
    void connectWirelessTransport(bool startSession);
    void startControlOnly(const QString &serial);
    bool m_controlWithoutDisplay = false;
    void requestDeviceConnection(qsc::DeviceParams params);
    struct MirrorAudio
    {
        StartupAudioMode mode{};
        bool native = false;
        int bufferMs = 150;
        qsc::DeviceParams retryParams;
    };
    void startDeviceConnection(qsc::DeviceParams params, const MirrorAudio &audio);
    bool retryNativeAudioStartup(const QString &serial, const MirrorAudio &audio, bool reachedDevice);
    void startMirrorSndcpy(const QString &serial, const MirrorAudio &audio);
    void startMirrorNativeAudio(const QPointer<qsc::IDevice> &device, const MirrorAudio &audio);
    void stopAudio();
    QWidget *createSensorPrivacyPanel(QWidget *parent);
    QCheckBox *createReconnectOption(QWidget *parent);
    void pollReconnect();
    void updateReconnect(const QString &devices, const QString &singleUsbSerial);
    void rememberConnection(const qsc::DeviceParams &params);
    void cancelReconnect(const QString &serial = {});
    using AdbCompletion = std::function<void(bool, const QString &)>;
    QProcess *runDeviceOptionAdb(const QStringList &args, const AdbCompletion &completion);

protected:
    void closeEvent(QCloseEvent *event);

private:
    Ui::Widget *ui;
    qsc::AdbProcess m_adb;
    QSystemTrayIcon *m_hideIcon;
    QGroupBox *m_advancedDisplayGroup = nullptr;
    QComboBox *m_configLanguageBox = nullptr;
    QComboBox *m_configThemeBox = nullptr;
    QLineEdit *m_configTitleEdit = nullptr;
    QLineEdit *m_configPushPathEdit = nullptr;
    QSpinBox *m_configMaxFpsSpin = nullptr;
    QCheckBox *m_configRenderExpiredCheck = nullptr;
    QComboBox *m_configOpenGlBox = nullptr;
    QLineEdit *m_configServerPathEdit = nullptr;
    QLineEdit *m_configAdbPathEdit = nullptr;
    QLineEdit *m_configCodecOptionsEdit = nullptr;
    QLineEdit *m_configCodecNameEdit = nullptr;
    QComboBox *m_configLogLevelBox = nullptr;
    QComboBox *m_displayModeBox = nullptr;
    QLineEdit *m_displayIdEdit = nullptr;
    QLineEdit *m_newDisplayEdit = nullptr;
    QLineEdit *m_cropEdit = nullptr;
    QCheckBox *m_flexDisplayCheck = nullptr;
    QComboBox *m_displayImePolicyBox = nullptr;
    QCheckBox *m_vdSystemDecorationsCheck = nullptr;
    QCheckBox *m_vdDestroyContentCheck = nullptr;
    QCheckBox *m_keepActiveCheck = nullptr;
    QComboBox *m_startAppBox = nullptr;
    QPushButton *m_refreshAppsBtn = nullptr;
    QMenu *m_menu;
    QAction *m_showWindow;
    QAction *m_quit;
    AudioOutput m_audioOutput;
    QHash<QString, MirrorAudio> m_pendingMirrorAudio;
    QString m_mirrorAudioSerial;
    QTimer m_autoUpdatetimer;
    quint32 m_prevBitRate = 2000000;
    int m_prevMaxSizeIndex = 0;
    QPointer<PresetConfigDialog> m_presetDialog;
    QLabel *m_connectionStatusLabel = nullptr;
    QString m_displayedSerial;
    QList<QPair<QString, QString>> m_displayingDevices;
    QProgressBar *m_connectionProgressBar = nullptr;
    QPushButton *m_connectionDiagnosticsButton = nullptr;
    QTabWidget *m_configTabs = nullptr;
    QWidget *m_diagnosticsPage = nullptr;
    QComboBox *m_sensorPrivacyDevice = nullptr;
    bool m_connectionInProgress = false;
    QString m_pendingConnectionSerial;
    struct RecoverableConnection
    {
        bool wireless = false;
        qsc::DeviceParams params;
        QString transportId;
        QDeadlineTimer reconnectDeadline;
        QDeadlineTimer wirelessRetry;
        bool connected = false;
        bool waiting = false;
        bool transportConfirmed = false;
        bool sawLoss = false;
    };
    QHash<QString, RecoverableConnection> m_recoverableConnections;
    QTimer m_reconnectTimer;
    QHash<QString, QPointer<ControlOnlyWindow>> m_controlOnlyWindows;
    QPointer<QProcess> m_reconnectProcess;
};

#endif // DIALOG_H

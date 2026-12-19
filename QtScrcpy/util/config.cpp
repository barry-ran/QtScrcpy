#include <QCoreApplication>
#include <QFileInfo>
#include <QSettings>
#include <QDebug>
#include <QDir>
#include <QFile>
#include <QStandardPaths>

#include "config.h"

#define GROUP_COMMON "common"

// config
#define COMMON_LANGUAGE_KEY "Language"
#define COMMON_LANGUAGE_DEF "Auto"

#define COMMON_TITLE_KEY "WindowTitle"
#define COMMON_TITLE_DEF QCoreApplication::applicationName()

#define COMMON_PUSHFILE_KEY "PushFilePath"
#define COMMON_PUSHFILE_DEF "/sdcard/"

#define COMMON_SERVER_PATH_KEY "ServerPath"
#define COMMON_SERVER_PATH_DEF "/data/local/tmp/scrcpy-server.jar"

#define COMMON_MAX_FPS_KEY "MaxFps"
#define COMMON_MAX_FPS_DEF 0

#define COMMON_DESKTOP_OPENGL_KEY "UseDesktopOpenGL"
#define COMMON_DESKTOP_OPENGL_DEF -1

#define COMMON_SKIN_KEY "UseSkin"
#define COMMON_SKIN_DEF 1

#define COMMON_RENDER_EXPIRED_FRAMES_KEY "RenderExpiredFrames"
#define COMMON_RENDER_EXPIRED_FRAMES_DEF 0

#define COMMON_ADB_PATH_KEY "AdbPath"
#define COMMON_ADB_PATH_DEF ""

#define COMMON_LOG_LEVEL_KEY "LogLevel"
#define COMMON_LOG_LEVEL_DEF "info"

#define COMMON_CODEC_OPTIONS_KEY "CodecOptions"
#define COMMON_CODEC_OPTIONS_DEF ""

#define COMMON_CODEC_NAME_KEY "CodecName"
#define COMMON_CODEC_NAME_DEF ""

// user config
#define COMMON_RECORD_KEY "RecordPath"
#define COMMON_RECORD_DEF ""

#define COMMON_BITRATE_KEY "BitRate"
#define COMMON_BITRATE_DEF 2000000

#define COMMON_MAX_SIZE_INDEX_KEY "MaxSizeIndex"
#define COMMON_MAX_SIZE_INDEX_DEF 2

#define COMMON_RECORD_FORMAT_INDEX_KEY "RecordFormatIndex"
#define COMMON_RECORD_FORMAT_INDEX_DEF 0

#define COMMON_LOCK_ORIENTATION_INDEX_KEY "LockDirectionIndex"
#define COMMON_LOCK_ORIENTATION_INDEX_DEF 0

#define COMMON_RECORD_SCREEN_KEY "RecordScreen"
#define COMMON_RECORD_SCREEN_DEF false

#define COMMON_RECORD_BACKGROUD_KEY "RecordBackGround"
#define COMMON_RECORD_BACKGROUD_DEF false

#define COMMON_REVERSE_CONNECT_KEY "ReverseConnect"
#define COMMON_REVERSE_CONNECT_DEF true

#define COMMON_SHOW_FPS_KEY "ShowFPS"
#define COMMON_SHOW_FPS_DEF false

#define COMMON_WINDOW_ON_TOP_KEY "WindowOnTop"
#define COMMON_WINDOW_ON_TOP_DEF false

#define COMMON_AUTO_OFF_SCREEN_KEY "AutoOffScreen"
#define COMMON_AUTO_OFF_SCREEN_DEF false

#define COMMON_FRAMELESS_WINDOW_KEY "FramelessWindow"
#define COMMON_FRAMELESS_WINDOW_DEF false

#define COMMON_KEEP_ALIVE_KEY "KeepAlive"
#define COMMON_KEEP_ALIVE_DEF false

#define COMMON_SIMPLE_MODE_KEY "SimpleMode"
#define COMMON_SIMPLE_MODE_DEF false

#define COMMON_AUTO_UPDATE_DEVICE_KEY "AutoUpdateDevice"
#define COMMON_AUTO_UPDATE_DEVICE_DEF true

#define COMMON_TRAY_MESSAGE_SHOWN_KEY "TrayMessageShown"
#define COMMON_TRAY_MESSAGE_SHOWN_DEF false

#define COMMON_SHOW_TOOLBAR_KEY "showToolbar"
#define COMMON_SHOW_TOOLBAR_DEF true

#define COMMON_QUIT_ON_CLOSE_KEY "QuitOnClose"
#define COMMON_QUIT_ON_CLOSE_DEF false

#define COMMON_DECODE_MODE_KEY "DecodeMode"
#define COMMON_DECODE_MODE_DEF 0

#define COMMON_CODEC_MODE_INDEX_KEY "CodecModeIndex"
#define COMMON_CODEC_MODE_INDEX_DEF 0

#define COMMON_PRESET_LEVEL_KEY "PresetLevel"
#define COMMON_PRESET_LEVEL_DEF 1

#define COMMON_VIDEO_SOURCE_KEY "VideoSource"
#define COMMON_VIDEO_SOURCE_DEF 0

#define COMMON_CAMERA_FACING_KEY "CameraFacing"
#define COMMON_CAMERA_FACING_DEF 0

// device config
#define SERIAL_WINDOW_RECT_KEY_X "WindowRectX"
#define SERIAL_WINDOW_RECT_KEY_Y "WindowRectY"
#define SERIAL_WINDOW_RECT_KEY_W "WindowRectW"
#define SERIAL_WINDOW_RECT_KEY_H "WindowRectH"
#define SERIAL_WINDOW_RECT_KEY_DEF -1
#define SERIAL_NICK_NAME_KEY "NickName"
#define SERIAL_NICK_NAME_DEF "Phone"

// IP history
#define IP_HISTORY_KEY "IpHistory"
#define IP_HISTORY_DEF ""
#define IP_HISTORY_MAX 10

// Port history  
#define PORT_HISTORY_KEY "PortHistory"
#define PORT_HISTORY_DEF ""
#define PORT_HISTORY_MAX 10

QString Config::s_configPath = "";

Config::Config(QObject *parent) : QObject(parent)
{
    initializeConfig();
    m_settings = new QSettings(getConfigPath() + "/config.ini", QSettings::IniFormat);
    m_userData = new QSettings(getConfigPath() + "/userdata.ini", QSettings::IniFormat);
#if (QT_VERSION < QT_VERSION_CHECK(6, 0, 0))
    m_settings->setIniCodec("UTF-8");
    m_userData->setIniCodec("UTF-8");
#endif

    qDebug()<<m_userData->childGroups();
}

Config &Config::getInstance()
{
    static Config config;
    return config;
}

const QString &Config::getConfigPath()
{
    if (s_configPath.isEmpty()) {
        s_configPath = QString::fromLocal8Bit(qgetenv("QTSCRCPY_CONFIG_PATH"));
        if (s_configPath.isEmpty()) {
            s_configPath = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + "/config";
        }
        if (!QDir().mkpath(s_configPath)) {
            qWarning() << "Failed to create configuration directory:" << s_configPath;
        }
    }
    return s_configPath;
}

QString Config::getDefaultConfigPath() const
{
    return QString::fromLocal8Bit(qgetenv("QTSCRCPY_DEFAULT_CONFIG_PATH"));
}

void Config::initializeConfig()
{
    const QString configPath = getConfigPath();
    const QString configFile = configPath + "/config.ini";
    const QString defaultConfigFile = getDefaultConfigPath() + "/config.ini";

    // The application bundle is read-only in AppImage and should be treated as
    // read-only on macOS. Seed a user-owned copy only once, preserving changes
    // across upgrades. If a package lacks the template, create a complete
    // default config so the directory always contains config.ini.
    if (!QFileInfo::exists(configFile)) {
        if (QFileInfo(defaultConfigFile).isFile() && !QFile::copy(defaultConfigFile, configFile)) {
            qWarning() << "Failed to copy default configuration to:" << configFile;
        }
        if (!QFileInfo::exists(configFile)) {
            QSettings defaults(configFile, QSettings::IniFormat);
#if (QT_VERSION < QT_VERSION_CHECK(6, 0, 0))
            defaults.setIniCodec("UTF-8");
#endif
            defaults.beginGroup(GROUP_COMMON);
            defaults.setValue(COMMON_LANGUAGE_KEY, COMMON_LANGUAGE_DEF);
            defaults.setValue(COMMON_TITLE_KEY, COMMON_TITLE_DEF);
            defaults.setValue(COMMON_PUSHFILE_KEY, COMMON_PUSHFILE_DEF);
            defaults.setValue(COMMON_MAX_FPS_KEY, COMMON_MAX_FPS_DEF);
            defaults.setValue(COMMON_RENDER_EXPIRED_FRAMES_KEY, COMMON_RENDER_EXPIRED_FRAMES_DEF);
            defaults.setValue(COMMON_DESKTOP_OPENGL_KEY, COMMON_DESKTOP_OPENGL_DEF);
            defaults.setValue(COMMON_SERVER_PATH_KEY, COMMON_SERVER_PATH_DEF);
            defaults.setValue(COMMON_ADB_PATH_KEY, COMMON_ADB_PATH_DEF);
            defaults.setValue(COMMON_CODEC_OPTIONS_KEY, COMMON_CODEC_OPTIONS_DEF);
            defaults.setValue(COMMON_CODEC_NAME_KEY, COMMON_CODEC_NAME_DEF);
            defaults.setValue(COMMON_LOG_LEVEL_KEY, COMMON_LOG_LEVEL_DEF);
            defaults.endGroup();
            defaults.sync();
            if (defaults.status() != QSettings::NoError) {
                qWarning() << "Failed to create default configuration:" << configFile;
            }
        }
    }
}

void Config::setUserBootConfig(const UserBootConfig &config)
{
    m_userData->beginGroup(GROUP_COMMON);
    m_userData->setValue(COMMON_RECORD_KEY, config.recordPath);
    m_userData->setValue(COMMON_BITRATE_KEY, config.bitRate);
    m_userData->setValue(COMMON_MAX_SIZE_INDEX_KEY, config.maxSizeIndex);
    m_userData->setValue("StartupAudioMode", static_cast<int>(config.audioMode));
    m_userData->setValue("StartupAudioQualityIndex", config.audioQualityIndex);
    m_userData->setValue("StartupAudioBufferIndex", config.audioBufferIndex);
    m_userData->setValue(COMMON_RECORD_FORMAT_INDEX_KEY, config.recordFormatIndex);
    m_userData->setValue(COMMON_FRAMELESS_WINDOW_KEY, config.framelessWindow);
    m_userData->setValue(COMMON_LOCK_ORIENTATION_INDEX_KEY, config.lockOrientationIndex);
    m_userData->setValue(COMMON_RECORD_SCREEN_KEY, config.recordScreen);
    m_userData->setValue(COMMON_RECORD_BACKGROUD_KEY, config.recordBackground);
    m_userData->setValue(COMMON_REVERSE_CONNECT_KEY, config.reverseConnect);
    m_userData->setValue(COMMON_SHOW_FPS_KEY, config.showFPS);
    m_userData->setValue(COMMON_WINDOW_ON_TOP_KEY, config.windowOnTop);
    m_userData->setValue(COMMON_AUTO_OFF_SCREEN_KEY, config.autoOffScreen);
    m_userData->setValue(COMMON_KEEP_ALIVE_KEY, config.keepAlive);
    m_userData->setValue(COMMON_SIMPLE_MODE_KEY, config.simpleMode);
    m_userData->setValue(COMMON_AUTO_UPDATE_DEVICE_KEY, config.autoUpdateDevice);
    m_userData->setValue(COMMON_SHOW_TOOLBAR_KEY, config.showToolbar);
    m_userData->setValue(COMMON_QUIT_ON_CLOSE_KEY, config.quitOnClose);
    m_userData->setValue(COMMON_DECODE_MODE_KEY, config.decodeMode);
    m_userData->setValue(COMMON_CODEC_MODE_INDEX_KEY, config.codecModeIndex);
    m_userData->setValue(COMMON_PRESET_LEVEL_KEY, config.presetLevel);
    m_userData->setValue(COMMON_VIDEO_SOURCE_KEY, config.videoSource);
    m_userData->setValue(COMMON_CAMERA_FACING_KEY, config.cameraFacing);
    m_userData->setValue("AdvancedDisplay", config.advancedDisplay);
    m_userData->setValue("DisplayMode", config.displayMode);
    m_userData->setValue("DisplayId", config.displayId);
    m_userData->setValue("NewDisplay", config.newDisplay);
    m_userData->setValue("Crop", config.crop);
    m_userData->setValue("FlexDisplay", config.flexDisplay);
    m_userData->setValue("DisplayImePolicy", config.displayImePolicy);
    m_userData->setValue("VdSystemDecorations", config.vdSystemDecorations);
    m_userData->setValue("VdDestroyContent", config.vdDestroyContent);
    m_userData->setValue("KeepActive", config.keepActive);
    m_userData->setValue("StartApp", config.startApp);
    m_userData->endGroup();
    m_userData->sync();
}

UserBootConfig Config::getUserBootConfig()
{
    UserBootConfig config;
    m_userData->beginGroup(GROUP_COMMON);
    config.recordPath = m_userData->value(COMMON_RECORD_KEY, COMMON_RECORD_DEF).toString();
    config.bitRate = m_userData->value(COMMON_BITRATE_KEY, COMMON_BITRATE_DEF).toUInt();
    config.maxSizeIndex = m_userData->value(COMMON_MAX_SIZE_INDEX_KEY, COMMON_MAX_SIZE_INDEX_DEF).toInt();
    const int audioMode = m_userData->value("StartupAudioMode", static_cast<int>(config.audioMode)).toInt();
    if (audioMode >= static_cast<int>(StartupAudioMode::Off) && audioMode <= static_cast<int>(StartupAudioMode::PlayAndMutePhone)) {
        config.audioMode = static_cast<StartupAudioMode>(audioMode);
    }
    const int audioQuality = m_userData->value("StartupAudioQualityIndex", config.audioQualityIndex).toInt();
    if (audioQuality >= 0 && audioQuality <= 4) {
        config.audioQualityIndex = audioQuality;
    }
    bool validBuffer = false;
    const int audioBuffer = m_userData->value("StartupAudioBufferIndex", config.audioBufferIndex).toInt(&validBuffer);
    if (validBuffer && audioBuffer >= 0 && audioBuffer <= 2) {
        config.audioBufferIndex = audioBuffer;
    }
    config.recordFormatIndex = m_userData->value(COMMON_RECORD_FORMAT_INDEX_KEY, COMMON_RECORD_FORMAT_INDEX_DEF).toInt();
    config.lockOrientationIndex = m_userData->value(COMMON_LOCK_ORIENTATION_INDEX_KEY, COMMON_LOCK_ORIENTATION_INDEX_DEF).toInt();
    config.framelessWindow = m_userData->value(COMMON_FRAMELESS_WINDOW_KEY, COMMON_FRAMELESS_WINDOW_DEF).toBool();
    config.recordScreen = m_userData->value(COMMON_RECORD_SCREEN_KEY, COMMON_RECORD_SCREEN_DEF).toBool();
    config.recordBackground = m_userData->value(COMMON_RECORD_BACKGROUD_KEY, COMMON_RECORD_BACKGROUD_DEF).toBool();
    config.reverseConnect = m_userData->value(COMMON_REVERSE_CONNECT_KEY, COMMON_REVERSE_CONNECT_DEF).toBool();
    config.showFPS = m_userData->value(COMMON_SHOW_FPS_KEY, COMMON_SHOW_FPS_DEF).toBool();
    config.windowOnTop = m_userData->value(COMMON_WINDOW_ON_TOP_KEY, COMMON_WINDOW_ON_TOP_DEF).toBool();
    config.autoOffScreen = m_userData->value(COMMON_AUTO_OFF_SCREEN_KEY, COMMON_AUTO_OFF_SCREEN_DEF).toBool();
    config.keepAlive = m_userData->value(COMMON_KEEP_ALIVE_KEY, COMMON_KEEP_ALIVE_DEF).toBool();
    config.simpleMode = m_userData->value(COMMON_SIMPLE_MODE_KEY, COMMON_SIMPLE_MODE_DEF).toBool();
    config.autoUpdateDevice = m_userData->value(COMMON_AUTO_UPDATE_DEVICE_KEY, COMMON_AUTO_UPDATE_DEVICE_DEF).toBool();
    config.showToolbar =m_userData->value(COMMON_SHOW_TOOLBAR_KEY,COMMON_SHOW_TOOLBAR_DEF).toBool();
    config.quitOnClose = m_userData->value(COMMON_QUIT_ON_CLOSE_KEY, COMMON_QUIT_ON_CLOSE_DEF).toBool();
    config.decodeMode = m_userData->value(COMMON_DECODE_MODE_KEY, COMMON_DECODE_MODE_DEF).toInt();
    config.codecModeIndex = m_userData->value(COMMON_CODEC_MODE_INDEX_KEY, COMMON_CODEC_MODE_INDEX_DEF).toInt();
    // PresetLevel replaced the MTK-specific MtkLevel key; fall back to the old
    // key so users who already picked a tier keep their selection.
    config.presetLevel = m_userData->value(COMMON_PRESET_LEVEL_KEY, -1).toInt();
    if (config.presetLevel < 0) {
        config.presetLevel = m_userData->value("MtkLevel", COMMON_PRESET_LEVEL_DEF).toInt();
    }
    config.videoSource = m_userData->value(COMMON_VIDEO_SOURCE_KEY, COMMON_VIDEO_SOURCE_DEF).toInt();
    config.cameraFacing = m_userData->value(COMMON_CAMERA_FACING_KEY, COMMON_CAMERA_FACING_DEF).toInt();
    config.advancedDisplay = m_userData->value("AdvancedDisplay", false).toBool();
    config.displayMode = m_userData->value("DisplayMode", 0).toInt();
    config.displayId = m_userData->value("DisplayId", "").toString();
    config.newDisplay = m_userData->value("NewDisplay", "").toString();
    config.crop = m_userData->value("Crop", "").toString();
    config.flexDisplay = m_userData->value("FlexDisplay", false).toBool();
    config.displayImePolicy = m_userData->value("DisplayImePolicy", "").toString();
    config.vdSystemDecorations = m_userData->value("VdSystemDecorations", true).toBool();
    config.vdDestroyContent = m_userData->value("VdDestroyContent", true).toBool();
    config.keepActive = m_userData->value("KeepActive", false).toBool();
    config.startApp = m_userData->value("StartApp", "").toString();
    m_userData->endGroup();
    return config;
}

void Config::setTrayMessageShown(bool shown)
{
    m_userData->beginGroup(GROUP_COMMON);
    m_userData->setValue(COMMON_TRAY_MESSAGE_SHOWN_KEY, shown);
    m_userData->endGroup();
    m_userData->sync();
}

bool Config::getTrayMessageShown()
{
    bool shown;
    m_userData->beginGroup(GROUP_COMMON);
    shown = m_userData->value(COMMON_TRAY_MESSAGE_SHOWN_KEY, COMMON_TRAY_MESSAGE_SHOWN_DEF).toBool();
    m_userData->endGroup();
    return shown;
}

void Config::setRect(const QString &serial, const QRect &rc, bool maximized)
{
    m_userData->beginGroup(serial);
    m_userData->setValue(SERIAL_WINDOW_RECT_KEY_X, rc.left());
    m_userData->setValue(SERIAL_WINDOW_RECT_KEY_Y, rc.top());
    m_userData->setValue(SERIAL_WINDOW_RECT_KEY_W, rc.width());
    m_userData->setValue(SERIAL_WINDOW_RECT_KEY_H, rc.height());
    m_userData->setValue(QStringLiteral("WindowMaximized"), maximized);
    m_userData->endGroup();
    m_userData->sync();
}

QRect Config::getRect(const QString &serial)
{
    QRect rc;
    m_userData->beginGroup(serial);
    rc.setX(m_userData->value(SERIAL_WINDOW_RECT_KEY_X, SERIAL_WINDOW_RECT_KEY_DEF).toInt());
    rc.setY(m_userData->value(SERIAL_WINDOW_RECT_KEY_Y, SERIAL_WINDOW_RECT_KEY_DEF).toInt());
    rc.setWidth(m_userData->value(SERIAL_WINDOW_RECT_KEY_W, SERIAL_WINDOW_RECT_KEY_DEF).toInt());
    rc.setHeight(m_userData->value(SERIAL_WINDOW_RECT_KEY_H, SERIAL_WINDOW_RECT_KEY_DEF).toInt());
    m_userData->endGroup();
    return rc;
}

bool Config::wasVideoWindowMaximized(const QString &serial) const
{
    m_userData->beginGroup(serial);
    const bool maximized = m_userData->value(QStringLiteral("WindowMaximized"), false).toBool();
    m_userData->endGroup();
    return maximized;
}

void Config::setNickName(const QString &serial, const QString &name)
{
    m_userData->beginGroup(serial);
    m_userData->setValue(SERIAL_NICK_NAME_KEY, name);
    m_userData->endGroup();
    m_userData->sync();
}

QString Config::getNickName(const QString &serial)
{
    QString name;
    m_userData->beginGroup(serial);
    name = m_userData->value(SERIAL_NICK_NAME_KEY, SERIAL_NICK_NAME_DEF).toString();
    m_userData->endGroup();
    return name;
}

int Config::getMaxFps()
{
    int fps = 0;
    m_settings->beginGroup(GROUP_COMMON);
    fps = m_settings->value(COMMON_MAX_FPS_KEY, COMMON_MAX_FPS_DEF).toInt();
    m_settings->endGroup();
    return fps;
}

int Config::getDesktopOpenGL()
{
    int opengl = 0;
    m_settings->beginGroup(GROUP_COMMON);
    opengl = m_settings->value(COMMON_DESKTOP_OPENGL_KEY, COMMON_DESKTOP_OPENGL_DEF).toInt();
    m_settings->endGroup();
    return opengl;
}

int Config::getSkin()
{
    // force disable skin
    return 0;
    int skin = 1;
    m_settings->beginGroup(GROUP_COMMON);
    skin = m_settings->value(COMMON_SKIN_KEY, COMMON_SKIN_DEF).toInt();
    m_settings->endGroup();
    return skin;
}

int Config::getRenderExpiredFrames()
{
    int renderExpiredFrames = 1;
    m_settings->beginGroup(GROUP_COMMON);
    renderExpiredFrames = m_settings->value(COMMON_RENDER_EXPIRED_FRAMES_KEY, COMMON_RENDER_EXPIRED_FRAMES_DEF).toInt();
    m_settings->endGroup();
    return renderExpiredFrames;
}

QString Config::getPushFilePath()
{
    QString pushFile;
    m_settings->beginGroup(GROUP_COMMON);
    pushFile = m_settings->value(COMMON_PUSHFILE_KEY, COMMON_PUSHFILE_DEF).toString();
    m_settings->endGroup();
    return pushFile;
}

QString Config::getServerPath()
{
    QString serverPath;
    m_settings->beginGroup(GROUP_COMMON);
    serverPath = m_settings->value(COMMON_SERVER_PATH_KEY, COMMON_SERVER_PATH_DEF).toString();
    m_settings->endGroup();
    return serverPath;
}

QString Config::getAdbPath()
{
    QString adbPath;
    m_settings->beginGroup(GROUP_COMMON);
    adbPath = m_settings->value(COMMON_ADB_PATH_KEY, COMMON_ADB_PATH_DEF).toString();
    m_settings->endGroup();
    return adbPath;
}

QString Config::getLogLevel()
{
    QString logLevel;
    m_settings->beginGroup(GROUP_COMMON);
    logLevel = m_settings->value(COMMON_LOG_LEVEL_KEY, COMMON_LOG_LEVEL_DEF).toString();
    m_settings->endGroup();
    return logLevel;
}

QString Config::getCodecOptions()
{
    QString codecOptions;
    m_settings->beginGroup(GROUP_COMMON);
    codecOptions = m_settings->value(COMMON_CODEC_OPTIONS_KEY, COMMON_CODEC_OPTIONS_DEF).toString();
    m_settings->endGroup();
    return codecOptions;
}

QString Config::getCodecName()
{
    QString codecName;
    m_settings->beginGroup(GROUP_COMMON);
    codecName = m_settings->value(COMMON_CODEC_NAME_KEY, COMMON_CODEC_NAME_DEF).toString();
    m_settings->endGroup();
    return codecName;
}

QString Config::getConfigDirectory()
{
    return getConfigPath();
}

bool Config::updateCommonConfig(const QMap<QString, QVariant> &values)
{
    m_settings->beginGroup(GROUP_COMMON);
    for (auto it = values.cbegin(); it != values.cend(); ++it) {
        m_settings->setValue(it.key(), it.value());
    }
    m_settings->endGroup();
    m_settings->sync();
    return m_settings->status() == QSettings::NoError;
}

QStringList Config::getConnectedGroups()
{
    return m_userData->childGroups();
}

void Config::deleteGroup(const QString &serial)
{
    m_userData->remove(serial);
}

QString Config::getLanguage()
{
    QString language;
    m_settings->beginGroup(GROUP_COMMON);
    language = m_settings->value(COMMON_LANGUAGE_KEY, COMMON_LANGUAGE_DEF).toString();
    m_settings->endGroup();
    return language;
}

bool Config::getDarkMode() const
{
    return m_settings->value(QStringLiteral(GROUP_COMMON "/DarkMode"), false).toBool();
}

QString Config::getTitle()
{
    QString title;
    m_settings->beginGroup(GROUP_COMMON);
    title = m_settings->value(COMMON_TITLE_KEY, COMMON_TITLE_DEF).toString();
    m_settings->endGroup();
    return title;
}

QString Config::lastKeyMap() const
{
    return m_userData->value(QStringLiteral(GROUP_COMMON "/LastKeyMap")).toString();
}

void Config::setLastKeyMap(const QString &name)
{
    m_userData->setValue(QStringLiteral(GROUP_COMMON "/LastKeyMap"), name);
    m_userData->sync();
}

int Config::videoWindowOpacity(const QString &serial) const
{
    return qBound(20, m_userData->value(QStringLiteral("VideoWindow/%1/Opacity").arg(serial), 100).toInt(), 100);
}

void Config::setVideoWindowOpacity(const QString &serial, int opacity)
{
    m_userData->setValue(QStringLiteral("VideoWindow/%1/Opacity").arg(serial), qBound(20, opacity, 100));
    m_userData->sync();
}

bool Config::reconnectUsbMirror() const
{
    return m_userData->value(QStringLiteral(GROUP_COMMON "/ReconnectUsbMirror"), false).toBool();
}

void Config::setReconnectUsbMirror(bool enabled)
{
    m_userData->setValue(QStringLiteral(GROUP_COMMON "/ReconnectUsbMirror"), enabled);
    m_userData->sync();
}

bool Config::keyMapLabelsOnly() const
{
    return m_userData->value(QStringLiteral(GROUP_COMMON "/KeyMapLabelsOnly"), true).toBool();
}

void Config::setKeyMapLabelsOnly(bool enabled)
{
    m_userData->setValue(QStringLiteral(GROUP_COMMON "/KeyMapLabelsOnly"), enabled);
    m_userData->sync();
}

void Config::saveIpHistory(const QString &ip)
{
    QStringList ipList = getIpHistory();
    
    // 移除已存在的相同IP（避免重复）
    ipList.removeAll(ip);
    
    // 将新IP添加到开头
    ipList.prepend(ip);
    
    // 限制历史记录数量
    while (ipList.size() > IP_HISTORY_MAX) {
        ipList.removeLast();
    }
    
    m_userData->setValue(IP_HISTORY_KEY, ipList);
    m_userData->sync();
}

QStringList Config::getIpHistory()
{
    QStringList ipList = m_userData->value(IP_HISTORY_KEY, IP_HISTORY_DEF).toStringList();
    ipList.removeAll("");
    return ipList;
}

void Config::clearIpHistory()
{
    m_userData->remove(IP_HISTORY_KEY);
    m_userData->sync();
}

void Config::savePortHistory(const QString &port)
{
    QStringList portList = getPortHistory();
    
    // 移除已存在的相同Port（避免重复）
    portList.removeAll(port);
    
    // 将新Port添加到开头
    portList.prepend(port);
    
    // 限制历史记录数量
    while (portList.size() > PORT_HISTORY_MAX) {
        portList.removeLast();
    }
    
    m_userData->setValue(PORT_HISTORY_KEY, portList);
    m_userData->sync();
}

QStringList Config::getPortHistory()
{
    QStringList portList = m_userData->value(PORT_HISTORY_KEY, PORT_HISTORY_DEF).toStringList();
    portList.removeAll("");
    return portList;
}

void Config::clearPortHistory()
{
    m_userData->remove(PORT_HISTORY_KEY);
    m_userData->sync();
}

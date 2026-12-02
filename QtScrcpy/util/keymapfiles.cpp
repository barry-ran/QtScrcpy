#include "keymapfiles.h"

#include <QCoreApplication>
#include <QDebug>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStandardPaths>

namespace
{
QString defaultDirectory()
{
    const QString path = QString::fromLocal8Bit(qgetenv("QTSCRCPY_DEFAULT_KEYMAP_PATH"));
    return path.isEmpty() ? QCoreApplication::applicationDirPath() + "/keymap" : path;
}

QStringList directoryNames(const QDir &directory)
{
    return directory.entryList(QStringList() << "*.json", QDir::Files | QDir::NoSymLinks);
}
}

QString KeyMapFiles::userDirectory()
{
    const QString path = QString::fromLocal8Bit(qgetenv("QTSCRCPY_KEYMAP_PATH"));
    return path.isEmpty() ? QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + "/keymap" : path;
}

void KeyMapFiles::initialize()
{
    const QDir userDir(userDirectory());
    if (!QDir().mkpath(userDir.absolutePath())) {
        qWarning() << "Failed to create keymap directory:" << userDir.absolutePath();
        return;
    }
    const QDir defaultDir(defaultDirectory());
    for (const QString &name : directoryNames(defaultDir)) {
        const QString target = userDir.filePath(name);
        if (!QFileInfo::exists(target) && !QFile::copy(defaultDir.filePath(name), target)) {
            qWarning() << "Failed to copy default keymap to:" << target;
        }
    }
}

QStringList KeyMapFiles::names()
{
    QStringList files = directoryNames(QDir(userDirectory())) + directoryNames(QDir(defaultDirectory()));
    files.removeDuplicates();
    files.sort(Qt::CaseInsensitive);
    return files;
}

bool KeyMapFiles::isValidName(const QString &fileName)
{
    if (fileName.size() <= 5 || !fileName.endsWith(".json", Qt::CaseInsensitive)
        || fileName != QFileInfo(fileName).fileName() || fileName.size() > 240) {
        return false;
    }
    static const QRegularExpression forbidden(R"([<>:"/\\|?*\x00-\x1f])");
    static const QRegularExpression reserved(R"(^(CON|PRN|AUX|NUL|COM[1-9¹²³]|LPT[1-9¹²³])(?:\.|$))",
                                             QRegularExpression::CaseInsensitiveOption);
    const QString base = fileName.chopped(5);
    return base == base.trimmed() && !base.startsWith('.') && !base.endsWith('.')
        && !forbidden.match(fileName).hasMatch() && !reserved.match(fileName).hasMatch();
}

bool KeyMapFiles::read(const QString &fileName, QByteArray &script)
{
    script.clear();
    if (fileName.isEmpty()) {
        return true;
    }
    // Legacy mappings may have names that we would no longer create.
    if (!names().contains(fileName)) {
        return false;
    }
    QFile file(QDir(userDirectory()).filePath(fileName));
    if (!file.exists()) {
        file.setFileName(QDir(defaultDirectory()).filePath(fileName));
    }
    if (!file.open(QIODevice::ReadOnly)) {
        return false;
    }
    script = file.readAll();
    return file.error() == QFileDevice::NoError && !script.trimmed().isEmpty();
}

bool KeyMapFiles::write(const QString &fileName, const QByteArray &script, bool replace)
{
    if (!isValidName(fileName) && !(replace && names().contains(fileName))) {
        return false;
    }
    if (!replace && names().contains(fileName, Qt::CaseInsensitive)) {
        return false;
    }
    const QDir userDir(userDirectory());
    const QString path = userDir.filePath(fileName);
    if (!QDir().mkpath(userDir.absolutePath()) || QFileInfo(path).isSymLink()) {
        return false;
    }
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly) || file.write(script) != script.size() || !file.commit()) {
        qWarning() << "Could not write key mapping:" << path << file.errorString();
        return false;
    }
    return true;
}

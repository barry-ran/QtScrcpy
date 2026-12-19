#ifndef KEYMAPFILES_H
#define KEYMAPFILES_H

#include <QByteArray>
#include <QStringList>

namespace KeyMapFiles
{
QString userDirectory();
void initialize();
QStringList names();
bool isValidName(const QString &fileName);
bool read(const QString &fileName, QByteArray &script);
bool write(const QString &fileName, const QByteArray &script, bool replace);
}

#endif // KEYMAPFILES_H

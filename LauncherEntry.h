#pragma once

#include <QList>
#include <QMetaType>
#include <QString>

struct LauncherEntry {
    QString id;
    QString name;
    // Keep the original .lnk path so Windows retains its arguments and working directory.
    QString path;
};

Q_DECLARE_METATYPE(LauncherEntry)
Q_DECLARE_METATYPE(QList<LauncherEntry>)
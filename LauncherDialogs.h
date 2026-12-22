#pragma once
#include "LauncherEntry.h"
class LauncherModel;
class LauncherShell;
class QWidget;
QList<LauncherEntry> chooseLauncherEntries(LauncherModel *model, LauncherShell *shell, QWidget *parent);
bool editLauncherEntry(LauncherModel *model, const QString &id, QWidget *parent, bool chooseLocationOnly = false);

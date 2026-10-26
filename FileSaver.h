#pragma once
#include <QImage>
#include <QWidget>
#include <functional>

namespace FileSaver {
// Empty path and empty error means that the native dialog was cancelled.
void chooseAndSave(QWidget *owner, const QImage &image,
                   std::function<void(QString path, QString error)> finished);
}

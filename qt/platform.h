#pragma once
#include "model.h"
#include <QWidget>
namespace Platform {
void configureApplication();
QByteArray protect(QByteArray clear, QString *error = nullptr);
QByteArray unprotect(QByteArray encrypted, QString *error = nullptr);
QString autoStart(bool enabled, bool testMode);
J inspect(QWidget *window);
J repair(QWidget *window);
void nativeStyle(QWidget *window, bool tool);
bool message(QWidget *owner, QString title, QString message,
             bool confirm = false, QString label = {}, QString detail = {});
} // namespace Platform

// Copyright (C) 2026 ScopeBridge contributors.
// SPDX-License-Identifier: GPL-3.0-only

#include "files.h"

#include <QFile>
#include <QJsonDocument>
#include <QRegularExpression>

namespace scopebridge {

QJsonObject json(const QString &path) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) throw QString("Cannot open %1: %2").arg(path, file.errorString());
    QJsonParseError error;
    auto doc = QJsonDocument::fromJson(file.readAll(), &error);
    if (error.error != QJsonParseError::NoError || !doc.isObject())
        throw QString("Invalid JSON in %1: %2").arg(path, error.errorString());
    return doc.object();
}

void write(const QString &path, const QString &text) {
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate))
        throw QString("Cannot write %1: %2").arg(path, file.errorString());
    if (file.write(text.toUtf8()) < 0) throw QString("Cannot write %1: %2").arg(path, file.errorString());
}

QString safe(QString name) {
    name.replace(QRegularExpression("[^A-Za-z0-9_-]+"), "_");
    name = name.left(70);
    return name.isEmpty() ? "Profile" : name;
}

} // namespace scopebridge

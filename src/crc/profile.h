// Copyright (C) 2026 ScopeBridge contributors.
// SPDX-License-Identifier: GPL-3.0-only

#pragma once

#include <QJsonObject>
#include <QList>
#include <QStringList>

namespace scopebridge {

struct Map {
    QString id, name, source;
    bool selected = false;
};

struct Profile {
    QString name, artcc, path, display, facility;
    QList<Map> maps;
    QStringList warnings;
    QJsonObject view;
};

struct ProfileEntry {
    QString name, artcc, path;
};

QList<ProfileEntry> scanProfiles(const QString &path, QStringList &errors);
Profile inspect(const QString &file, const QString &mapRoot);
QString artccFile(const QString &profileFile, const QString &maps, const QString &artcc);

} // namespace scopebridge

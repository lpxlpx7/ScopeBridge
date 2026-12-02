// Copyright (C) 2026 ScopeBridge contributors.
// SPDX-License-Identifier: GPL-3.0-only

#pragma once

#include <QJsonObject>
#include <QString>

namespace scopebridge {

QJsonObject json(const QString &path);
void write(const QString &path, const QString &text);
QString safe(QString name);

} // namespace scopebridge

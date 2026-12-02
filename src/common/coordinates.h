// Copyright (C) 2026 ScopeBridge contributors.
// SPDX-License-Identifier: GPL-3.0-only

#pragma once

#include <QString>

namespace scopebridge {

QString dms(double value, bool latitude);
bool isDms(const QString &token);
bool parseDms(const QString &token, bool latitude, double &value);

} // namespace scopebridge

// Copyright (C) 2026 ScopeBridge contributors.
// SPDX-License-Identifier: GPL-3.0-only

#pragma once

#include "xplane.h"

#include <QStringList>

namespace scopebridge {

struct Profile;

struct Result {
    int maps = 0, segments = 0;
    QStringList warnings;
};

Result convert(const Profile &p, const QString &dest, const QString &sector,
               const QString &xplane = {}, const XPlaneOptions &navOptions = {});

} // namespace scopebridge

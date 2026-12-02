// Copyright (C) 2026 ScopeBridge contributors.
// SPDX-License-Identifier: GPL-3.0-only

#pragma once

#include <QStringList>

namespace scopebridge {

struct VrcOptions {
    bool freetext = true, sectorLines = true, positions = true;
};

struct VrcResult {
    QString sector, pof;
    QStringList summary, warnings;
};

VrcResult esToVrc(const QString &sectorPath, const QString &extensionPath,
                  const QString &destination, const VrcOptions &options = {});

} // namespace scopebridge

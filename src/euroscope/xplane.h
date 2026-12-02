// Copyright (C) 2026 ScopeBridge contributors.
// SPDX-License-Identifier: GPL-3.0-only

#pragma once

#include <QSet>
#include <QString>

namespace scopebridge {

struct XPlaneOptions {
    bool fixes = false, navaids = false, airways = false, procedures = false;
    bool areaOnly = true;
    double centerLat = 35, centerLon = -90, rangeNm = 100;
};

struct XPlaneNav {
    QString fixes, vors, ndbs, airways, procedures;
    int fixCount = 0, vorCount = 0, ndbCount = 0, airwayCount = 0, procedureCount = 0;
    QSet<QString> regionalIds;
};

XPlaneNav importXPlane(const QString &root, const XPlaneOptions &options);
QString addXPlaneNavigation(QString sector, const XPlaneNav &nav);

} // namespace scopebridge

// Copyright (C) 2026 ScopeBridge contributors.
// SPDX-License-Identifier: GPL-3.0-only

#include "xplane.h"
#include "common/coordinates.h"

#include <QDir>
#include <QFile>
#include <QRegularExpression>
#include <algorithm>
#include <cmath>

namespace scopebridge {

namespace {

bool inNavArea(double lat, double lon, const XPlaneOptions &o) {
    const double latDelta = o.rangeNm / 60.0;
    const double lonDelta = latDelta / std::max(0.25, std::cos(o.centerLat * 3.141592653589793 / 180.0));
    return !o.areaOnly || (lat >= o.centerLat-latDelta && lat <= o.centerLat+latDelta && lon >= o.centerLon-lonDelta && lon <= o.centerLon+lonDelta);
}

QStringList dataLines(const QString &path) {
    QFile f(path); if (!f.open(QIODevice::ReadOnly)) return {};
    return QString::fromUtf8(f.readAll()).split('\n');
}

} // namespace

XPlaneNav importXPlane(const QString &root, const XPlaneOptions &options) {
    XPlaneNav out;
    const QDir dir(root);
    if (!dir.exists()) return out;
    const QRegularExpression coordinate("^-?\\d+(?:\\.\\d+)?$");
    if (options.fixes) for (const auto &line : dataLines(dir.filePath("earth_fix.dat"))) {
        const auto f = line.trimmed().split(QRegularExpression("\\s+"), Qt::SkipEmptyParts);
        if (f.size() < 3 || !coordinate.match(f[0]).hasMatch() || !coordinate.match(f[1]).hasMatch()) continue;
        const double lat = f[0].toDouble(), lon = f[1].toDouble();
        if (lat < -90 || lat > 90 || lon < -180 || lon > 180 || !inNavArea(lat, lon, options)) continue;
        const QString id = f[2]; if (id.isEmpty()) continue;
        out.regionalIds.insert(id);
        out.fixes += id + " " + dms(lat, true) + " " + dms(lon, false) + "\n"; ++out.fixCount;
    }
    if (options.navaids) for (const auto &line : dataLines(dir.filePath("earth_nav.dat"))) {
        const auto f = line.trimmed().split(QRegularExpression("\\s+"), Qt::SkipEmptyParts);
        if (f.size() < 8 || !f[0].toInt() || !coordinate.match(f[1]).hasMatch() || !coordinate.match(f[2]).hasMatch()) continue;
        const int type = f[0].toInt(); const double lat=f[1].toDouble(), lon=f[2].toDouble();
        const QString id=f[7]; if (id.isEmpty() || !inNavArea(lat, lon, options)) continue;
        out.regionalIds.insert(id);
        // X-Plane types 4-9 and 14-16 are ILS/LOC/GS/marker/GLS
        // procedures, not standalone VOR/NDB facilities. Never export them
        // into EuroScope's VOR/NDB sections.
        if (type == 3 || type == 12) { out.vors += id + " " + QString::number(f[4].toDouble()/100.0,'f',2) + " " + dms(lat,true) + " " + dms(lon,false) + "\n"; ++out.vorCount; }
        else if (type == 2 || type == 13) { out.ndbs += id + " " + f[4] + " " + dms(lat,true) + " " + dms(lon,false) + "\n"; ++out.ndbCount; }
        else if (type >= 4 && type <= 9) continue;
        else if (type >= 14 && type <= 16) continue;
    }
    if (options.airways) for (const auto &line : dataLines(dir.filePath("earth_awy.dat"))) {
        const auto f=line.trimmed().split(QRegularExpression("\\s+"),Qt::SkipEmptyParts);
        if (f.size() < 12) continue;
        const QString route=f.last(), from=f[0], to=f[3];
        if (route.isEmpty() || from.isEmpty() || to.isEmpty()) continue;
        if (options.areaOnly && (!out.regionalIds.contains(from) || !out.regionalIds.contains(to))) continue;
        out.airways += route + " " + from + " " + from + " " + to + " " + to + "\n"; ++out.airwayCount;
    }
    const QDir cifp(dir.filePath("CIFP"));
    if (options.procedures && cifp.exists()) {
        for (const auto &file : cifp.entryInfoList({"*.dat"}, QDir::Files | QDir::Readable)) {
            int sid=0, star=0, app=0;
            for (const auto &line : dataLines(file.absoluteFilePath())) {
                if (line.startsWith("SID:")) ++sid; else if (line.startsWith("STAR:")) ++star; else if (line.startsWith("APPCH:")) ++app;
            }
            if (sid || star || app) { out.procedures += "; " + file.baseName() + " SID=" + QString::number(sid) + " STAR=" + QString::number(star) + " APPROACH=" + QString::number(app) + "\n"; out.procedureCount += sid+star+app; }
        }
    }
    return out;
}

QString addXPlaneNavigation(QString sector, const XPlaneNav &nav) {
    auto insertAfter = [&](const QString &section, const QString &content) {
        if (content.isEmpty()) return;
        const QString marker = "[" + section + "]";
        const int pos = sector.indexOf(marker);
        if (pos < 0) { sector += "\n" + marker + "\n" + content; return; }
        const int end = sector.indexOf(QRegularExpression("\\n\\[[^\\]]+\\]"), pos + marker.size());
        sector.insert(end < 0 ? sector.size() : end, "\n" + content);
    };
    insertAfter("VOR", nav.vors); insertAfter("NDB", nav.ndbs); insertAfter("FIXES", nav.fixes);
    insertAfter("LOW AIRWAY", nav.airways); insertAfter("HIGH AIRWAY", nav.airways);
    if (!nav.procedures.isEmpty()) insertAfter("SIDSSTARS", nav.procedures);
    return sector;
}

} // namespace scopebridge

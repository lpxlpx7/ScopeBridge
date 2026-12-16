// Copyright (C) 2026 ScopeBridge contributors.
// SPDX-License-Identifier: GPL-3.0-only

#pragma once

#include <QList>
#include <QStringList>

namespace scopebridge::crc {

struct LatLon { double lat = 0, lon = 0; };
struct NavRunway { QString name; LatLon threshold, end; };
struct NavAirport {
    QString faa, icao, artcc, name;
    double elevation = 0;
    LatLon p;
    QList<NavRunway> runways;
};
struct NavFix { QString name; LatLon p; };            // fixes and navaids alike; CRC does not tell them apart
struct NavRoute { QString name; QStringList fixes; };  // airway

struct NavData {
    QList<NavAirport> airports;
    QList<NavFix> fixes;
    QList<NavRoute> airways;
};

// Reads CRC's NavData.dat (a protobuf message: airports, fixes, airways, DPs, STARs).
// Throws a QString when the file cannot be read or is damaged.
NavData readNavData(const QString &path);

} // namespace scopebridge::crc

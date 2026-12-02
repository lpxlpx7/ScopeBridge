// Copyright (C) 2026 ScopeBridge contributors.
// SPDX-License-Identifier: GPL-3.0-only

#pragma once

#include "vrc/sector.h"

#include <QHash>
#include <QList>
#include <QMap>
#include <QSet>
#include <QStringList>

namespace scopebridge::vatsys {

using Point = vrc::EsToVrc::NavPoint;

struct Navaid { QString name, type, frequency; Point p; };          // type: Fix, VOR or NDB
struct Runway { QString name; Point threshold; };
struct Airport { QString icao, name; Point p; QList<Runway> runways; };
struct Polyline { QString name, color; QList<Point> points; };
struct Label { QString text; Point p; };
struct Region { QString name, color; QList<Point> points; };

struct Position {
    QString callsign, name, frequency, id, prefix;
    QString facility() const;   // CTR, APP, TWR or the raw suffix (GND, DEL, ATIS ...)
};

struct Sector {
    QString name;
    int lower = 0, upper = 0;
    QStringList owners, borders, airports;
    QList<Point> polygon;
};

struct Procedure { bool sid = true; QString airport, runway, name; QStringList route; };

// One EuroScope FIR package, read from its .sct and .ese.
struct EsPackage {
    QString fir, airac, topCallsign;
    QList<Navaid> navaids;
    QList<Airport> airports;
    QMap<QString, QList<Polyline>> lines;        // HIGH AIRWAY, LOW AIRWAY, GEO, ARTCC*, SID, STAR, RUNWAY
    QList<Label> labels;
    QList<Region> regions;
    QMap<QString, QList<Label>> freetext;        // by .ese group
    QList<Position> positions;
    QList<Sector> sectors;
    QList<Procedure> procedures;
    QStringList warnings;

    void loadSector(const QString &text, const QString &fir);
    void loadExtension(const QString &text);

private:
    vrc::EsToVrc nav;
    QHash<QString, QList<Point>> sectorLines;
    void buildPolygons();
};

QString iso(const Point &p);       // +DDMMSS.sss+DDDMMSS.sss
QString decimal(const Point &p);   // +DD.dddddd+DDD.dddddd
QString pointKey(const Point &p);

} // namespace scopebridge::vatsys

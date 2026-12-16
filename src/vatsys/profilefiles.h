// Copyright (C) 2026 ScopeBridge contributors.
// SPDX-License-Identifier: GPL-3.0-only

#pragma once

#include "model.h"

#include <QDate>
#include <QStringList>
#include <algorithm>

// Helpers shared by the converters that write a vatSys profile folder.
namespace scopebridge::vatsys {

inline const QString kHead = "<?xml version=\"1.0\" encoding=\"utf-8\"?>";
inline const QString kMarker = ".scopebridge-vatsys";

struct Box {
    double minLat = 1e9, maxLat = -1e9, minLon = 1e9, maxLon = -1e9;
    void add(const Point &p) {
        minLat = std::min(minLat, p.lat); maxLat = std::max(maxLat, p.lat);
        minLon = std::min(minLon, p.lon); maxLon = std::max(maxLon, p.lon);
    }
    bool valid() const { return minLat <= maxLat; }
    bool contains(const Point &p) const { return p.lat >= minLat && p.lat <= maxLat && p.lon >= minLon && p.lon <= maxLon; }
    Point center() const { return {(minLat + maxLat) / 2, (minLon + maxLon) / 2}; }
};

QString esc(const QString &text);
QString readText(const QString &path);            // UTF-8, BOM removed; empty when missing
QString frequency(const QString &mhz);            // "123.45" -> "123.450"; 199.998 when not a number
QString templateName(const QString &templateDir); // Profile.xml Name attribute
QStringList templateColours(const QString &templateDir);
QString airacCycle(const QDate &date);            // e.g. 2026-11-26 -> "2512"

// Checks the template and the output folder and returns the absolute output path. The output must be
// new, empty or an earlier ScopeBridge output, and never the template itself.
QString checkOutput(const QString &templateDir, const QString &destination);
// Creates the output folder with the ScopeBridge marker; an earlier output loses its Maps and Plugins.
void resetOutput(const QString &target, const QString &source);

// Copies the system files that have no source equivalent (colours, labels, strips, performance ...).
int copyTemplateFiles(const QString &templateDir, const QString &target, const QStringList &files, QStringList &warnings);
const QStringList &systemTemplateFiles();
void writeProfileXml(const QString &templateDir, const QString &target, const QString &name, const QString &airac);
void writeMisc(const QString &templateDir, const QString &target, const QStringList &groundAirports);
// DEM.xml listing the 10-degree tiles that cover `boxes`, using the template's download URL.
void writeDem(const QString &templateDir, const QString &target, const QList<Box> &boxes);

} // namespace scopebridge::vatsys

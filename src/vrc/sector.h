// Copyright (C) 2026 ScopeBridge contributors.
// SPDX-License-Identifier: GPL-3.0-only

#pragma once

#include "converter.h"

#include <QHash>
#include <QSet>

namespace scopebridge::vrc {

extern const QStringList vrcSections;

// Reads a EuroScope text file: UTF-8 when valid, otherwise Latin-1 byte for byte.
QString readSectorText(const QString &path);
QString vrcAscii(const QString &text, bool replace);
QPair<QString, QString> splitComment(const QString &line);
QStringList tokens(const QString &text);

struct EsToVrc {
    struct NavPoint { double lat = 0, lon = 0; };
    struct Segment { QString name, color; QStringList raw; NavPoint a, b; };
    QStringList header, defineOrder, unknownSections, warnings, positions;
    QHash<QString, QString> defineName, defineValue;    // keyed by lower-case color name
    QHash<QString, QStringList> input, output;
    QHash<QString, NavPoint> nav;                       // VOR/NDB/AIRPORT/FIXES by upper-case name
    QSet<QString> missingNames, undefinedColors;
    int dropped = 0;
    bool truncatedNames = false;

    static QString text(const NavPoint &p);
    static const QHash<QString, QString> &standardColors();
    static bool numeric(const QString &t);
    void addDefine(const QString &name, const QString &value);
    bool isColor(const QString &t) const;
    QString color(const QString &token);
    bool resolve(const QString &latToken, const QString &lonToken, NavPoint &p) const;
    void noteMissing(const QStringList &t);
    bool segment(const QStringList &t, Segment &s) const;
    void comment(const QString &section, const QString &note);
    static QString trailing(const QString &note);
    void load(const QString &source);
    void convertInfo();
    void convertNavigation(const QString &section);
    void convertLines(const QString &section);
    void convertDiagrams(const QString &section);
    void convertRegions();
    void convertLabels();
    void convert();
    void loadExtension(const QString &source, const VrcOptions &options);
    QString render(const QString &sourceName) const;
};

} // namespace scopebridge::vrc

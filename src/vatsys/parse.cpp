// Copyright (C) 2026 ScopeBridge contributors.
// SPDX-License-Identifier: GPL-3.0-only

#include "model.h"
#include "common/coordinates.h"

#include <QRegularExpression>
#include <algorithm>
#include <cmath>

namespace scopebridge::vatsys {

namespace {

constexpr double kPi = 3.141592653589793;

bool ascii(const QString &text) {
    for (const QChar c : text) if (c.unicode() < 33 || c.unicode() > 126) return false;
    return !text.isEmpty();
}

double gap(const Point &a, const Point &b) { return std::max(std::abs(a.lat - b.lat), std::abs(a.lon - b.lon)); }

QList<Point> circle(const Point &c, double radiusNm) {
    QList<Point> points;
    const double scale = std::max(0.01, std::cos(c.lat * kPi / 180.0));
    for (int k = 0; k <= 72; ++k) {
        const double angle = k * 2 * kPi / 72;
        points << Point{c.lat + radiusNm / 60.0 * std::cos(angle), c.lon + radiusNm / 60.0 * std::sin(angle) / scale};
    }
    return points;
}

} // namespace

QString iso(const Point &p) {
    auto part = [](double v, int width) {
        const qint64 ms = qRound64(std::abs(v) * 3600000.0);
        return QString("%1%2%3%4").arg(v < 0 ? '-' : '+').arg(ms / 3600000, width, 10, QChar('0'))
            .arg(ms / 60000 % 60, 2, 10, QChar('0')).arg((ms % 60000) / 1000.0, 6, 'f', 3, QChar('0'));
    };
    return part(p.lat, 2) + part(p.lon, 3);
}

QString decimal(const Point &p) { return QString::asprintf("%+.6f%+.6f", p.lat, p.lon); }

QString pointKey(const Point &p) {
    return QString::number(qRound64(p.lat * 1e5)) + "," + QString::number(qRound64(p.lon * 1e5));
}

QString Position::facility() const {
    const QString suffix = callsign.section('_', -1).toUpper();
    if (suffix == "CTR" || suffix == "FSS") return "CTR";
    if (suffix == "APP" || suffix == "DEP") return "APP";
    return suffix;
}

void EsPackage::loadSector(const QString &text, const QString &firCode) {
    fir = firCode;
    nav.load(text);
    static const QRegularExpression airacPattern("AIRAC[^0-9]{0,12}(\\d{4})", QRegularExpression::CaseInsensitiveOption);
    for (const auto &line : nav.header) {
        const auto m = airacPattern.match(line);
        if (m.hasMatch()) { airac = m.captured(1); break; }
    }
    QStringList info;
    for (const auto &line : nav.input.value("INFO")) {
        const QString content = vrc::splitComment(line).first.trimmed();
        if (!content.isEmpty()) info << content;
    }
    topCallsign = info.value(1).toUpper();

    auto rows = [&](const QString &section) {
        QList<QStringList> out;
        for (const auto &line : nav.input.value(section)) {
            const QStringList t = vrc::tokens(vrc::splitComment(line).first);
            if (!t.isEmpty()) out << t;
        }
        return out;
    };
    int skippedNames = 0;
    for (const auto &t : rows("FIXES")) {
        Point p;
        if (t.size() < 3 || !nav.resolve(t[1], t[2], p)) continue;
        if (!ascii(t[0]) || t[0].contains('/')) { ++skippedNames; continue; }
        navaids << Navaid{t[0].toUpper(), "Fix", {}, p};
    }
    for (const QString &type : {"VOR", "NDB"}) {
        for (const auto &t : rows(type)) {
            Point p; bool ok = false;
            if (t.size() < 4 || !nav.resolve(t[2], t[3], p)) continue;
            if (!ascii(t[0]) || t[0].contains('/')) { ++skippedNames; continue; }
            const double frequency = t[1].toDouble(&ok);
            navaids << Navaid{t[0].toUpper(), type, ok ? QString::number(frequency, 'f', 3) : QString("0.000"), p};
        }
    }
    if (skippedNames) warnings << QString("%1 fix/navaid alias(es) with '/' or non-ASCII names were skipped.").arg(skippedNames);

    QHash<QString, int> airportIndex;
    for (const auto &t : rows("AIRPORT")) {
        Point p;
        if (t.size() < 4 || !nav.resolve(t[2], t[3], p) || airportIndex.contains(t[0].toUpper())) continue;
        airportIndex.insert(t[0].toUpper(), airports.size());
        airports << Airport{t[0].toUpper(), {}, p, {}};
    }
    for (const auto &t : rows("RUNWAY")) {
        Point a, b;
        if (t.size() < 9 || !nav.resolve(t[4], t[5], a) || !nav.resolve(t[6], t[7], b)) continue;
        lines["RUNWAY"] << Polyline{t[0] + "/" + t[1], {}, {a, b}};
        const auto it = airportIndex.constFind(t[8].toUpper());
        if (it == airportIndex.cend()) continue;
        Airport &airport = airports[*it];
        if (airport.name.isEmpty() && t.size() > 9) airport.name = vrc::vrcAscii(t.mid(9).join(' '), true).toUpper();
        for (const auto &[name, point] : {qMakePair(t[0], a), qMakePair(t[1], b)}) {
            const bool known = std::any_of(airport.runways.cbegin(), airport.runways.cend(),
                                           [&](const Runway &r) { return r.name == name; });
            if (!known && name != "00" && name != "0") airport.runways << Runway{name, point};
        }
    }

    // Line sections: consecutive segments with the same name and color become one polyline.
    for (const QString &section : {"HIGH AIRWAY", "LOW AIRWAY", "GEO", "ARTCC", "ARTCC HIGH", "ARTCC LOW", "SID", "STAR"}) {
        const bool diagram = section == "SID" || section == "STAR";
        const bool airway = section.endsWith("AIRWAY");
        QString current;
        for (const auto &line : nav.input.value(section)) {
            const QString content = vrc::splitComment(line).first;
            const QStringList t = vrc::tokens(content);
            if (t.isEmpty()) continue;
            vrc::EsToVrc::Segment s;
            if (!nav.segment(t, s)) {
                if (diagram && !content.at(0).isSpace() && t.size() < 4) current = t.join(' ');
                else nav.noteMissing(t);
                continue;
            }
            if (!s.name.isEmpty()) current = s.name;
            auto &list = lines[section];
            const QString name = vrc::vrcAscii(current, true);
            if (!airway && !list.isEmpty() && list.last().name == name && list.last().color == s.color
                && gap(list.last().points.last(), s.a) < 1e-6) {
                list.last().points << s.b;
            } else {
                list << Polyline{name, s.color, {s.a, s.b}};
            }
        }
    }
    static const QRegularExpression labelPattern("^\\s*\"([^\"]*)\"\\s*(.*)$");
    for (const auto &line : nav.input.value("LABELS")) {
        const auto m = labelPattern.match(vrc::splitComment(line).first);
        const QStringList t = vrc::tokens(m.captured(2));
        Point p;
        if (m.hasMatch() && t.size() >= 2 && nav.resolve(t[0], t[1], p)) labels << Label{vrc::vrcAscii(m.captured(1), true), p};
    }
    QString regionName;
    for (const auto &line : nav.input.value("REGIONS")) {
        const QStringList t = vrc::tokens(vrc::splitComment(line).first);
        if (t.isEmpty()) continue;
        if (t.first().compare("REGIONNAME", Qt::CaseInsensitive) == 0) { regionName = vrc::vrcAscii(t.mid(1).join(' '), true); continue; }
        Point p;
        if (t.size() >= 3 && nav.resolve(t[1], t[2], p)) regions << Region{regionName, t[0], {p}};
        else if (t.size() == 2 && !regions.isEmpty() && nav.resolve(t[0], t[1], p)) regions.last().points << p;
    }
}

void EsPackage::loadExtension(const QString &text) {
    QString section, lineId;
    int badCoords = 0;
    for (QString raw : text.split('\n')) {
        raw.remove('\r');
        const QString content = vrc::splitComment(raw).first.trimmed();
        if (content.startsWith('[') && content.indexOf(']') > 1) {
            section = content.mid(1, content.indexOf(']') - 1).trimmed().toUpper();
            lineId.clear();
            continue;
        }
        if (content.isEmpty()) continue;
        QStringList parts = content.split(':');
        for (auto &part : parts) part = part.trimmed();
        Point p;
        if (section == "AIRSPACE") {
            const QString key = parts[0].toUpper();
            if (key == "SECTORLINE") {
                lineId = parts.value(1);
                if (sectorLines.contains(lineId)) warnings << "Duplicate SECTORLINE " + vrc::vrcAscii(lineId, true) + "; the last one is used.";
                sectorLines[lineId].clear();
            } else if (key == "COORD") {
                if (lineId.isEmpty()) continue;
                if (nav.resolve(parts.value(1), parts.value(2), p)) sectorLines[lineId] << p; else ++badCoords;
            } else if (key == "CIRCLE_SECTORLINE") {
                lineId.clear();
                bool ok = false; double radius = 0;
                if (parts.size() >= 5 && nav.resolve(parts[2], parts[3], p)) radius = parts[4].toDouble(&ok);
                else if (parts.size() >= 4 && nav.resolve(parts[2], parts[2], p)) radius = parts[3].toDouble(&ok);
                if (ok && radius > 0) sectorLines[parts[1]] = circle(p, radius); else ++badCoords;
            } else if (key == "SECTOR") {
                lineId.clear();
                Sector s;
                s.name = vrc::vrcAscii(parts.value(1), true);
                s.lower = parts.value(2).toInt(); s.upper = parts.value(3).toInt();
                sectors << s;
            } else if (key == "DISPLAY") {
                continue;
            } else {
                lineId.clear();
                if (sectors.isEmpty()) continue;
                QStringList values;
                for (const auto &v : parts.mid(1)) if (!v.isEmpty()) values << v;
                if (key == "OWNER") sectors.last().owners = values;
                else if (key == "BORDER") sectors.last().borders << values;
                else if (key == "DEPAPT" || key == "ARRAPT") sectors.last().airports << values;
            }
        } else if (section == "POSITIONS") {
            if (parts.size() < 7) continue;
            positions << Position{parts[0].toUpper(), vrc::vrcAscii(parts[1], true), parts[2], parts[3], parts[5].toUpper()};
        } else if (section == "SIDSSTARS") {
            const QString type = parts[0].toUpper();
            if (parts.size() < 5 || (type != "SID" && type != "STAR")) continue;
            QStringList route;
            for (const auto &token : vrc::tokens(parts[4]))
                if (token.compare(parts[1], Qt::CaseInsensitive) != 0) route << token.toUpper();
            procedures << Procedure{type == "SID", parts[1].toUpper(), parts[2].toUpper(), parts[3].toUpper(), route};
        } else if (section == "FREETEXT") {
            if (parts.size() < 4 || !nav.resolve(parts[0], parts[1], p)) continue;
            freetext[vrc::vrcAscii(parts[2], true)] << Label{vrc::vrcAscii(parts.mid(3).join(':'), true), p};
        }
    }
    if (badCoords) warnings << QString("%1 sector line coordinate(s) could not be resolved.").arg(badCoords);
    buildPolygons();
}

// EuroScope sector borders are unordered lists of sector lines, each drawn in
// either direction. They are chained end to end into one closed polygon.
void EsPackage::buildPolygons() {
    QStringList broken, missing;
    for (auto &sector : sectors) {
        QList<QList<Point>> pieces;
        for (const auto &id : sector.borders) {
            const auto it = sectorLines.constFind(id);
            if (it == sectorLines.cend() || it->size() < 2) { missing << id; continue; }
            pieces << *it;
        }
        if (pieces.isEmpty()) { broken << sector.name; continue; }
        QList<Point> polygon = pieces.takeFirst();
        bool gaps = false;
        while (!pieces.isEmpty()) {
            int best = 0; bool reverse = false; double distance = 1e9;
            for (int i = 0; i < pieces.size(); ++i) {
                const double front = gap(polygon.last(), pieces[i].first()), back = gap(polygon.last(), pieces[i].last());
                if (front < distance) { distance = front; best = i; reverse = false; }
                if (back < distance) { distance = back; best = i; reverse = true; }
            }
            QList<Point> piece = pieces.takeAt(best);
            if (reverse) std::reverse(piece.begin(), piece.end());
            if (distance > 0.01) gaps = true;
            if (distance < 1e-6) piece.removeFirst();
            polygon << piece;
        }
        if (gap(polygon.first(), polygon.last()) > 0.01) gaps = true;
        if (gap(polygon.first(), polygon.last()) > 1e-6) polygon << polygon.first();
        if (polygon.size() < 4) { broken << sector.name; continue; }
        if (gaps) broken << sector.name + " (gaps closed)";
        sector.polygon = polygon;
    }
    missing.removeDuplicates();
    if (!missing.isEmpty())
        warnings << "Sector lines used by BORDER but not defined: " + vrc::vrcAscii(missing.mid(0, 15).join(", "), true)
                        + (missing.size() > 15 ? QString(" (+%1 more)").arg(missing.size() - 15) : QString());
    if (!broken.isEmpty())
        warnings << "Sectors whose border did not close cleanly: " + broken.mid(0, 15).join(", ")
                        + (broken.size() > 15 ? QString(" (+%1 more)").arg(broken.size() - 15) : QString());
    if (!nav.missingNames.isEmpty()) {
        QStringList names(nav.missingNames.cbegin(), nav.missingNames.cend());
        names.sort();
        warnings << "Unresolved fix/navaid names: " + vrc::vrcAscii(names.mid(0, 15).join(", "), true)
                        + (names.size() > 15 ? QString(" (+%1 more)").arg(names.size() - 15) : QString());
    }
}

} // namespace scopebridge::vatsys

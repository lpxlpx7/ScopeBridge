// Copyright (C) 2026 ScopeBridge contributors.
// SPDX-License-Identifier: GPL-3.0-only

#include "fromcrc.h"
#include "model.h"
#include "profilefiles.h"
#include "common/files.h"
#include "crc/navdata.h"

#include <QDir>
#include <QFileInfo>
#include <QHash>
#include <QJsonArray>
#include <QJsonObject>
#include <QSet>
#include <algorithm>
#include <cmath>

namespace scopebridge {

namespace {

using namespace vatsys;

struct CrcPosition {
    QString callsign, name, radioName, facility, areaId;
    QString sector;                 // vatSys sector name (the callsign, made unique)
    qint64 hz = 0;
    bool stars = false, eram = false;
};

// One vatSys ASD display: an ERAM geo map group, a STARS area or a tower (cab, ASDE-X, SAID).
struct Display {
    QString name, facility, kind;   // kind: ERAM, STARS or TWR
    Point center;
    bool hasCenter = false;
    int range = 0, visibility = 0;
    QStringList maps;               // CRC video map ids
    QStringList sectors;            // vatSys sector names
};

struct VideoMap {
    QString id, title, owner, file;
    QStringList names;              // the vatSys <Map> names written for it
};

struct Line { QString pattern; QList<Point> points; };

struct MapContent {
    QList<Line> lines;
    QList<QList<Point>> fills;
    QMap<QString, QList<Point>> symbols;   // by vatSys symbol type
    QList<Label> labels;
    bool hasLines() const { return !lines.isEmpty() || !symbols.isEmpty() || !labels.isEmpty(); }
};

Point point(const QJsonObject &o) { return {o.value("lat").toDouble(), o.value("lon").toDouble()}; }
bool hasLatLon(const QJsonObject &o) { return o.value("lat").isDouble() && o.value("lon").isDouble(); }
Point fromNav(const crc::LatLon &l) { return {l.lat, l.lon}; }
bool usable(const Point &p) { return std::abs(p.lat) <= 90 && std::abs(p.lon) <= 180 && !(p.lat == 0 && p.lon == 0); }
QString mhz(qint64 hz) { return hz > 0 ? QString::number(double(hz) / 1e6, 'f', 3) : QString("199.998"); }

QString uniqueName(const QString &wanted, QSet<QString> &used) {
    QString name = wanted;
    for (int n = 2; used.contains(name.toUpper()); ++n) name = wanted + "_" + QString::number(n);
    used.insert(name.toUpper());
    return name;
}

QString symbolType(const QString &style) {
    const QString s = style.toLower();
    if (s.contains("airport") || s.contains("heliport")) return "Reticle";
    if (s.contains("waypoint") || s.contains("intersection")) return "HollowTriangle";
    return "DotFillCircle";
}

QString linePattern(const QString &style) { return style.contains("dash", Qt::CaseInsensitive) ? "Dashed" : "Solid"; }

bool coordinate(const QJsonValue &value, Point &p) {
    const auto a = value.toArray();
    if (a.size() < 2 || !a[0].isDouble() || !a[1].isDouble()) return false;
    p = {a[1].toDouble(), a[0].toDouble()};      // GeoJSON is [lon, lat]
    return std::abs(p.lat) <= 90 && std::abs(p.lon) <= 180;
}

QList<Point> path(const QJsonValue &value) {
    QList<Point> points;
    for (const auto &c : value.toArray()) {
        Point p;
        if (coordinate(c, p)) points << p;
    }
    return points;
}

// GeoJSON features to vatSys elements. CRC's "defaults" features set the style of the features without one.
// Polygons are filled on tower and ASDE-X maps and drawn as outlines elsewhere, as CRC does.
MapContent readGeoJson(const QJsonObject &doc, bool towerMap) {
    MapContent m;
    QString lineStyle, symbolStyle;
    for (const auto &value : doc.value("features").toArray()) {
        const auto feature = value.toObject();
        const auto props = feature.value("properties").toObject();
        const bool lineDefaults = props.value("isLineDefaults").toBool();
        const bool symbolDefaults = props.value("isSymbolDefaults").toBool();
        if (lineDefaults) lineStyle = props.value("style").toString();
        if (symbolDefaults) symbolStyle = props.value("style").toString();
        if (lineDefaults || symbolDefaults || props.value("isTextDefaults").toBool()) continue;

        const auto geometry = feature.value("geometry").toObject();
        const QString type = geometry.value("type").toString();
        const QJsonValue coords = geometry.value("coordinates");
        const QString style = props.value("style").toString();
        const QString pattern = linePattern(style.isEmpty() ? lineStyle : style);
        const bool fill = towerMap || (props.contains("asdex") && !props.value("asdex").isNull());

        auto addLine = [&](const QJsonValue &v) {
            const auto points = path(v);
            if (points.size() >= 2) m.lines << Line{pattern, points};
        };
        auto addPolygon = [&](const QJsonValue &v) {
            const auto rings = v.toArray();
            for (int i = 0; i < rings.size(); ++i) {
                const auto points = path(rings[i]);
                if (!fill) { if (points.size() >= 2) m.lines << Line{pattern, points}; }
                else if (i == 0 && points.size() >= 3) m.fills << points;      // vatSys infills have no holes
            }
        };
        auto addPoint = [&](const QJsonValue &v) {
            Point p;
            if (!coordinate(v, p)) return;
            QString text;
            const QJsonValue t = props.value("text");
            if (t.isArray()) {
                QStringList parts;
                for (const auto &x : t.toArray()) parts << x.toString();
                text = parts.join(' ');
            } else {
                text = t.toString();
            }
            text = text.simplified();
            if (!text.isEmpty()) m.labels << Label{text, p};
            else m.symbols[symbolType(style.isEmpty() ? symbolStyle : style)] << p;
        };

        if (type == "LineString") addLine(coords);
        else if (type == "MultiLineString") for (const auto &l : coords.toArray()) addLine(l);
        else if (type == "Polygon") addPolygon(coords);
        else if (type == "MultiPolygon") for (const auto &poly : coords.toArray()) addPolygon(poly);
        else if (type == "Point") addPoint(coords);
        else if (type == "MultiPoint") for (const auto &pt : coords.toArray()) addPoint(pt);
    }
    return m;
}

QString coordinates(const QList<Point> &points) {
    QStringList out;
    out.reserve(points.size());
    for (const auto &p : points) out << iso(p);
    return out.join("/\n");
}

// One map file: the filled polygons (if any) and the lines, symbols and labels as separate maps,
// so a display can list both and the outlines are drawn over the fills.
QString mapXml(const QString &name, const QString &fillName, const MapContent &m) {
    QStringList out{kHead, "<Maps>"};
    if (!fillName.isEmpty()) {
        out << QString("  <Map Type=\"System\" Name=\"%1\" Priority=\"1\">").arg(esc(fillName));
        for (int i = 0; i < m.fills.size(); ++i)
            out << QString("    <Infill Name=\"%1\">").arg(i + 1) << "      <Point>" << coordinates(m.fills[i])
                << "</Point>" << "    </Infill>";
        out << "  </Map>";
    }
    if (!name.isEmpty()) {
        out << QString("  <Map Type=\"System\" Name=\"%1\" Priority=\"2\">").arg(esc(name));
        for (const auto &l : m.lines)
            out << QString("    <Line Pattern=\"%1\">").arg(l.pattern) << coordinates(l.points) << "    </Line>";
        for (auto it = m.symbols.cbegin(); it != m.symbols.cend(); ++it) {
            out << QString("    <Symbol Type=\"%1\">").arg(it.key());
            for (const auto &p : *it) out << "      <Point>" + iso(p) + "</Point>";
            out << "    </Symbol>";
        }
        if (!m.labels.isEmpty()) {
            out << "    <Label HasLeader=\"False\" Alignment=\"Center\" VerticalAlignment=\"Middle\">";
            for (const auto &l : m.labels) out << QString("      <Point Name=\"%1\">%2</Point>").arg(esc(l.text), iso(l.p));
            out << "    </Label>";
        }
        out << "  </Map>";
    }
    out << "</Maps>";
    return out.join('\n') + '\n';
}

struct CrcWriter {
    QString artcc, artccPath, mapRoot, templateDir, destination, airac;
    CrcVatsysOptions options;
    QJsonObject data, root;
    QList<CrcPosition> positions;
    QList<Display> displays;
    QHash<QString, VideoMap> maps;              // written maps by CRC id
    crc::NavData nav;
    bool haveNav = false;
    QHash<QString, QString> icaoOf;             // FAA id -> ICAO
    Box area;                                   // the ARTCC's core area
    QList<Box> outlying;                        // far-away places the ARTCC also owns
    QStringList summary, warnings;
    QSet<QString> usedSectors, usedDisplays, usedMaps;

    void collect(const QJsonObject &facility, QJsonArray starsMaps, bool top);
    void loadNavData();
    void locate();
    void writeMaps();
    void writeSectors();
    void writePositions();
    void writeAirspace();
    void writeSystemFiles();
    QString mapFile(const QString &id) const {
        const QString nested = QDir(mapRoot).filePath(artcc + "/" + id + ".geojson");
        return QFileInfo::exists(nested) ? nested : QDir(mapRoot).filePath(id + ".geojson");
    }
    void write(const QString &name, const QStringList &lines) const {
        scopebridge::write(QDir(destination).filePath(name), lines.join('\n') + '\n');
    }
};

void CrcWriter::collect(const QJsonObject &f, QJsonArray starsMaps, bool top) {
    const QString id = f.value("id").toString().trimmed().toUpper();
    const auto stars = f.value("starsConfiguration").toObject();
    // A STARS facility without its own map list uses its parent's, as CRC does.
    if (!stars.value("videoMapIds").toArray().isEmpty()) starsMaps = stars.value("videoMapIds").toArray();

    QList<int> own;
    for (const auto &v : f.value("positions").toArray()) {
        const auto o = v.toObject();
        CrcPosition p;
        p.callsign = o.value("callsign").toString().trimmed().toUpper();
        if (p.callsign.isEmpty()) continue;
        p.name = o.value("name").toString().trimmed();
        p.radioName = o.value("radioName").toString().trimmed();
        p.facility = id;
        p.hz = qint64(o.value("frequency").toDouble());
        p.stars = o.contains("starsConfiguration");
        p.areaId = o.value("starsConfiguration").toObject().value("areaId").toString();
        p.eram = o.contains("eramConfiguration");
        p.sector = uniqueName(p.callsign, usedSectors);
        own << positions.size();
        positions << p;
    }
    auto sectorsWhere = [&](auto test) {
        QStringList out;
        for (int i : own) if (test(positions[i])) out << positions[i].sector;
        return out;
    };
    auto ids = [](const QJsonArray &array) {
        QStringList out;
        for (const auto &v : array) if (!v.toString().isEmpty()) out << v.toString();
        out.removeDuplicates();
        return out;
    };
    auto add = [&](Display d) {
        if (d.maps.isEmpty()) return;
        d.name = uniqueName(d.name, usedDisplays);
        displays << d;
    };

    if (top) {
        Box centers;
        for (const auto &v : data.value("visibilityCenters").toArray())
            if (hasLatLon(v.toObject())) centers.add(point(v.toObject()));
        for (const auto &g : f.value("eramConfiguration").toObject().value("geoMaps").toArray()) {
            const auto geo = g.toObject();
            Display d;
            d.kind = "ERAM"; d.facility = id;
            d.name = id + " " + geo.value("name").toString().trimmed();
            d.hasCenter = centers.valid(); d.center = centers.center();
            d.range = 600; d.visibility = 250;
            d.maps = ids(geo.value("videoMapIds").toArray());
            d.sectors = sectorsWhere([](const CrcPosition &) { return true; });
            add(d);
        }
    }

    const auto areas = stars.value("areas").toArray();
    if (!starsMaps.isEmpty())
        for (const auto &a : areas) {
            const auto area = a.toObject();
            const QString areaName = area.value("name").toString().trimmed();
            const QString areaId = area.value("id").toString();
            const bool single = areas.size() == 1;
            Display d;
            d.kind = "STARS"; d.facility = id;
            d.name = id + (areaName.isEmpty() || areaName.compare(id, Qt::CaseInsensitive) == 0 ? QString() : " " + areaName) + " STARS";
            d.hasCenter = hasLatLon(area.value("visibilityCenter").toObject());
            d.center = point(area.value("visibilityCenter").toObject());
            d.range = area.value("surveillanceRange").toInt(60);
            if (d.range <= 0) d.range = 60;
            d.visibility = d.range;
            d.maps = ids(starsMaps);
            d.sectors = sectorsWhere([&](const CrcPosition &p) { return p.stars && (single || p.areaId == areaId); });
            add(d);
        }

    const auto cab = f.value("towerCabConfiguration").toObject();
    const auto asdex = f.value("asdexConfiguration").toObject();
    const auto said = f.value("saidConfiguration").toObject().value("saabConfiguration").toObject();
    Display tower;
    tower.kind = "TWR"; tower.facility = id; tower.name = id + " TWR";
    tower.range = 10; tower.visibility = 30;
    for (const auto &c : {cab, asdex, said}) {
        const QString map = c.value("videoMapId").toString();
        if (!map.isEmpty() && !tower.maps.contains(map)) tower.maps << map;
        const auto location = c.value("towerLocation").toObject();
        if (!tower.hasCenter && hasLatLon(location)) { tower.center = point(location); tower.hasCenter = true; }
    }
    tower.sectors = sectorsWhere([](const CrcPosition &p) { return !p.stars && !p.eram; });
    add(tower);

    for (const auto &child : f.value("childFacilities").toArray()) collect(child.toObject(), starsMaps, false);
}

void CrcWriter::loadNavData() {
    if (!options.navdata) return;
    const QStringList candidates{QFileInfo(artccPath).dir().filePath("../NavData.dat"),
                                 QDir(defaultCrcRoot()).filePath("NavData.dat")};
    for (const auto &path : candidates) {
        if (!QFileInfo::exists(path)) continue;
        try {
            nav = crc::readNavData(path);
        } catch (const QString &e) {
            warnings << e + " Airspace.xml has no airports, fixes or airways.";
            return;
        }
        haveNav = true;
        const QString serial = readText(QFileInfo(path).dir().filePath("NavDataSerial.json")).trimmed();
        const QDate date = QDate::fromString(serial.left(8), "yyyyMMdd");
        if (date.isValid()) airac = airacCycle(date);
        return;
    }
    warnings << "CRC NavData.dat was not found; Airspace.xml has no airports, fixes or airways.";
}

void CrcWriter::locate() {
    QHash<QString, Point> airportAt;
    QList<Point> places;
    for (const auto &a : nav.airports) {
        const Point p = fromNav(a.p);
        if (!usable(p)) continue;
        if (a.artcc.compare(artcc, Qt::CaseInsensitive) == 0) places << p;
        if (!a.faa.isEmpty()) { airportAt.insert(a.faa, p); if (!a.icao.isEmpty()) icaoOf.insert(a.faa, a.icao); }
        if (!a.icao.isEmpty() && !airportAt.contains(a.icao)) airportAt.insert(a.icao, p);
    }
    for (auto &d : displays) {
        if (!d.hasCenter && airportAt.contains(d.facility)) { d.center = airportAt[d.facility]; d.hasCenter = true; }
        if (d.hasCenter) places << d.center;
    }
    // An ARTCC can own far-away places (ZOA: Kwajalein in its oceanic airspace). The core area is what lies
    // around the median position; each outlying place gets a small area of its own.
    if (!places.isEmpty()) {
        QList<double> lats, lons;
        for (const auto &p : places) { lats << p.lat; lons << p.lon; }
        std::sort(lats.begin(), lats.end());
        std::sort(lons.begin(), lons.end());
        const Point median{lats[lats.size() / 2], lons[lons.size() / 2]};
        for (const auto &p : places) {
            if (std::abs(p.lat - median.lat) <= 12 && std::abs(p.lon - median.lon) <= 16) { area.add(p); continue; }
            bool covered = false;
            for (auto &b : outlying)
                if (std::abs(p.lat - b.center().lat) <= 2 && std::abs(p.lon - b.center().lon) <= 2) { b.add(p); covered = true; break; }
            if (!covered) { Box b; b.add(p); outlying << b; }
        }
    }
    QStringList dropped;
    for (auto &d : displays) {
        if (d.hasCenter) continue;
        if (area.valid() && d.kind == "ERAM") { d.center = area.center(); d.hasCenter = true; }
        else dropped << d.name;
    }
    if (!dropped.isEmpty())
        warnings << "No location is known for these displays, so they were left out: " + dropped.join(", ");
}

void CrcWriter::writeMaps() {
    QHash<QString, QJsonObject> meta;
    QStringList metaOrder;
    for (const auto &v : data.value("videoMaps").toArray()) {
        const auto o = v.toObject();
        const QString id = o.value("id").toString();
        if (!id.isEmpty() && !meta.contains(id)) { meta.insert(id, o); metaOrder << id; }
    }
    // Each map belongs to the first facility that displays it; tower maps get filled polygons.
    QStringList order;
    QHash<QString, QString> owner;
    QSet<QString> towerMaps;
    for (const auto &d : displays) {
        if (!d.hasCenter) continue;
        for (const auto &id : d.maps) {
            if (!owner.contains(id)) { owner.insert(id, d.facility); order << id; }
            if (d.kind == "TWR") towerMaps.insert(id);
        }
    }
    if (options.allMaps)
        for (const auto &id : metaOrder) if (!owner.contains(id)) { owner.insert(id, artcc); order << id; }

    int missing = 0, empty = 0, lines = 0, fills = 0, labels = 0;
    QStringList broken;
    for (const auto &id : order) {
        const auto info = meta.value(id);
        QString title = info.value("name").toString().trimmed();
        if (title.isEmpty()) title = info.value("shortName").toString().trimmed();
        if (title.isEmpty()) title = id;
        const QString path = mapFile(id);
        if (!QFileInfo::exists(path)) { ++missing; continue; }
        QJsonObject doc;
        try { doc = json(path); } catch (const QString &) { broken << title; continue; }
        const MapContent content = readGeoJson(doc, towerMaps.contains(id));
        if (!content.hasLines() && content.fills.isEmpty()) { ++empty; continue; }

        VideoMap m;
        m.id = id; m.title = title; m.owner = owner.value(id);
        const int starsId = info.value("starsId").toInt(0);
        const QString base = safe(m.owner) + "_" + (starsId > 0 ? QString("%1_").arg(starsId, 3, 10, QChar('0')) : QString()) + safe(title);
        const QString name = uniqueName(base, usedMaps);
        const QString fillName = content.fills.isEmpty() ? QString() : uniqueName(name + "_FILL", usedMaps);
        if (!fillName.isEmpty()) m.names << fillName;
        if (content.hasLines()) m.names << name;
        m.file = "Maps/CRC/" + safe(m.owner) + "/" + name + ".xml";
        const QString full = QDir(destination).filePath(m.file);
        QDir().mkpath(QFileInfo(full).absolutePath());
        scopebridge::write(full, mapXml(content.hasLines() ? name : QString(), fillName, content));
        maps.insert(id, m);
        lines += content.lines.size(); fills += content.fills.size(); labels += content.labels.size();
    }
    if (missing) warnings << QString("%1 video map(s) were not found in %2.").arg(missing).arg(QDir::toNativeSeparators(mapRoot));
    if (!broken.isEmpty()) warnings << QString("%1 video map(s) are not valid GeoJSON and were skipped: %2").arg(broken.size()).arg(broken.join(", "));
    summary << QString("Maps: %1 (%2 lines, %3 filled areas, %4 labels; %5 empty skipped)")
                   .arg(maps.size()).arg(lines).arg(fills).arg(labels).arg(empty);
}

void CrcWriter::writeSectors() {
    QStringList out{kHead, "<Sectors>"};
    for (const auto &p : positions) {
        const QString full = !p.name.isEmpty() ? p.name : !p.radioName.isEmpty() ? p.radioName : p.callsign;
        out << QString("  <Sector FullName=\"%1\" Frequency=\"%2\" Callsign=\"%3\" Name=\"%4\" />")
                   .arg(esc(full), mhz(p.hz), esc(p.callsign), esc(p.sector));
    }
    out << "</Sectors>";
    write("Sectors.xml", out);
    write("Volumes.xml", {kHead, "<Volumes>", "</Volumes>"});
    summary << QString("Sectors: %1 (no volumes: CRC has no airspace geometry)").arg(positions.size());
}

void CrcWriter::writePositions() {
    QStringList out{kHead, "<Positions>"};
    int count = 0;
    for (const auto &d : displays) {
        if (!d.hasCenter) continue;
        QStringList names;
        for (const auto &id : d.maps) if (maps.contains(id)) names << maps[id].names;
        out << QString("  <Position Name=\"%1\" Type=\"ASD\" DefaultCenter=\"%2\" DefaultRange=\"%3\" VisibilityRange=\"%4\">")
                   .arg(esc(d.name), decimal(d.center)).arg(d.range).arg(d.visibility);
        out << "    <Sectors>";
        for (const auto &s : d.sectors) out << QString("      <Sector Name=\"%1\" />").arg(esc(s));
        out << "    </Sectors>" << "    <ManualVisibility>" << "      <Point>" + decimal(d.center) + "</Point>"
            << "    </ManualVisibility>" << "    <Maps>";
        for (const auto &n : names) out << QString("      <Map Name=\"%1\" />").arg(esc(n));
        out << "    </Maps>" << "    <Strips Mode=\"State\" Sort=\"Alpha\">";
        for (const QString &state : {"Jurisdiction", "Announced", "Preactive", "HandoverIn"})
            out << QString("      <Window Type=\"State\" State=\"%1\" Visible=\"true\" />").arg(state);
        out << "    </Strips>" << "    <ArrivalLists />" << "  </Position>";
        ++count;
    }
    out << "</Positions>";
    write("Positions.xml", out);
    summary << QString("Display positions: %1").arg(count);
}

void CrcWriter::writeAirspace() {
    // NavData covers the whole US; keep what lies around this ARTCC.
    QList<Box> boxes;
    for (Box box : QList<Box>{area} + outlying) {
        if (!box.valid()) continue;
        box.minLat -= 1.5; box.maxLat += 1.5; box.minLon -= 2; box.maxLon += 2;
        boxes << box;
    }
    auto inside = [&](const Point &p) {
        return usable(p) && std::any_of(boxes.cbegin(), boxes.cend(), [&](const Box &b) { return b.contains(p); });
    };

    QHash<QString, Point> fixAt;
    QStringList fixNames;
    QList<const crc::NavAirport *> airports;
    QList<QPair<QString, QStringList>> airways;
    if (haveNav && !boxes.isEmpty()) {
        for (const auto &f : nav.fixes) {
            const Point p = fromNav(f.p);
            if (f.name.isEmpty() || !inside(p) || fixAt.contains(f.name)) continue;
            fixAt.insert(f.name, p);
            fixNames << f.name;
        }
        // vatSys takes one route per airway: the longest run of consecutive fixes inside the area.
        QSet<QString> airwayNames;
        for (const auto &a : nav.airways) {
            if (a.name.isEmpty() || airwayNames.contains(a.name)) continue;
            QStringList best, run;
            for (const auto &f : a.fixes) {
                if (fixAt.contains(f)) { run << f; continue; }
                if (run.size() > best.size()) best = run;
                run.clear();
            }
            if (run.size() > best.size()) best = run;
            if (best.size() < 2) continue;
            airways << qMakePair(a.name, best);
            airwayNames.insert(a.name);
        }
        for (const auto &a : nav.airports)
            if (a.icao.size() == 4 && inside(fromNav(a.p))) airports << &a;
        std::sort(airports.begin(), airports.end(), [](const crc::NavAirport *a, const crc::NavAirport *b) { return a->icao < b->icao; });
        std::sort(fixNames.begin(), fixNames.end());
        std::sort(airways.begin(), airways.end(), [](const auto &a, const auto &b) { return a.first < b.first; });
    }

    QStringList out{kHead, "<Airspace xmlns:xsd=\"http://www.w3.org/2001/XMLSchema\" xmlns:xsi=\"http://www.w3.org/2001/XMLSchema-instance\">"};
    out << "  <SystemRunways>";
    for (const auto *a : airports) {
        if (a->artcc.compare(artcc, Qt::CaseInsensitive) != 0 || a->runways.isEmpty()) continue;
        out << QString("    <Airport Name=\"%1\">").arg(esc(a->icao));
        for (const auto &r : a->runways) out << QString("      <Runway Name=\"%1\" DataRunway=\"%1\" />").arg(esc(r.name));
        out << "    </Airport>";
    }
    out << "  </SystemRunways>" << "  <Airways>";
    for (const auto &a : airways)
        out << QString("    <Airway Name=\"%1\">\n%2\n</Airway>").arg(esc(a.first), esc(a.second.join("/\n")));
    out << "  </Airways>" << "  <Intersections>";
    for (const auto &name : fixNames) out << QString("    <Point Name=\"%1\" Type=\"Fix\">%2</Point>").arg(esc(name), iso(fixAt[name]));
    out << "  </Intersections>" << "  <SIDSTARs>" << "  </SIDSTARs>" << "  <Airports>";
    for (const auto *a : airports) {
        out << QString("    <Airport ICAO=\"%1\" FullName=\"%2\" Position=\"%3\" Elevation=\"%4\">")
                   .arg(esc(a->icao), esc(a->name.isEmpty() ? a->icao : a->name), iso(fromNav(a->p))).arg(qRound(a->elevation));
        for (const auto &r : a->runways)
            if (usable(fromNav(r.threshold)))
                out << QString("      <Runway Name=\"%1\" Position=\"%2\" />").arg(esc(r.name), iso(fromNav(r.threshold)));
        out << "    </Airport>";
    }
    out << "  </Airports>" << "</Airspace>";
    write("Airspace.xml", out);
    summary << QString("Airspace: %1 fixes, %2 airports, %3 airways").arg(fixNames.size()).arg(airports.size()).arg(airways.size());
}

void CrcWriter::writeSystemFiles() {
    const int copied = copyTemplateFiles(templateDir, destination, systemTemplateFiles(), warnings);
    // Jurisdiction rules and restricted areas of the template name its own airspace, so they start empty.
    write("DefaultJurisdiction.xml", {kHead, "<DefaultJurisdiction>", "  <Rules />", "</DefaultJurisdiction>"});
    write("RestrictedAreas.xml", {kHead, "<RestrictedAreas>", "</RestrictedAreas>"});
    writeProfileXml(templateDir, destination, artcc, airac.isEmpty() ? airacCycle(QDate::currentDate()) : airac);

    QStringList ground;
    for (const auto &d : displays)
        if (d.kind == "TWR") {
            const QString icao = icaoOf.value(d.facility);
            if (!icao.isEmpty() && !ground.contains(icao)) ground << icao;
        }
    ground.sort();
    writeMisc(templateDir, destination, ground);
    writeDem(templateDir, destination, QList<Box>{area} + outlying);

    // CRC has no radar sites: an SSR at each ERAM visibility centre and STARS area, a surface radar at each tower.
    QStringList out{kHead, "<Radars>"};
    QSet<QString> radarNames;
    auto radar = [&](const QString &name, const QString &type, int elevation, int range, const Point &p) {
        if (radarNames.contains(name)) return;
        radarNames.insert(name);
        out << QString("  <Radar Name=\"%1\" Type=\"%2\" Elevation=\"%3\" MaxRange=\"%4\">").arg(esc(name), type).arg(elevation).arg(range)
            << QString("    <Lat>%1</Lat>").arg(p.lat, 0, 'f', 6) << QString("    <Long>%1</Long>").arg(p.lon, 0, 'f', 6) << "  </Radar>";
    };
    int n = 0;
    for (const auto &v : data.value("visibilityCenters").toArray())
        if (hasLatLon(v.toObject())) radar(QString("%1 SSR %2").arg(artcc).arg(++n), "SSR_ModeC", 3000, 250, point(v.toObject()));
    if (n == 0 && area.valid()) radar(artcc + " SSR", "SSR_ModeC", 3000, 250, area.center());
    for (const auto &d : displays) {
        if (!d.hasCenter) continue;
        if (d.kind == "STARS") radar(QString(d.name).remove(" STARS") + " SSR", "SSR_ModeC", 1000, std::max(d.range, 60), d.center);
        else if (d.kind == "TWR") radar(d.facility + " SMR", "SMR_ADSB", 100, 5, d.center);
    }
    out << "</Radars>";
    write("Radars.xml", out);

    // Conflict alerts need volumes, which CRC does not have.
    write("AlertParameters.xml", {kHead, "<AlertParameters>", "  <ConflictAlerts />",
        "  <EMG SSRCode=\"7700\" AlertPriority=\"2\"/>", "  <RAD SSRCode=\"7600\" AlertPriority=\"2\"/>",
        "  <RAM WaypointNodeRadius=\"20\" CorridorWidth=\"14\" AirportRadius=\"25\" AlertPriority=\"3\"/>",
        "  <MPR SecondsAfterETO=\"180\" AlertPriority=\"4\"/>", "  <ETO SecondsDifferentFromSystem=\"180\" AlertPriority=\"4\"/>",
        "  <DAIW SecondsLookahead=\"120\" LateralNM=\"1\" AlertPriority=\"1\" />",
        "  <CLAM AltitudeDeviation=\"250\" MinutesMaintaining=\"15\" AlertPriority=\"3\"/>",
        "  <MSAW Height=\"900\" SecondsLookahead=\"30\" AlertPriority=\"1\" />", "</AlertParameters>"});

    summary << QString("Radars: %1 (generated)").arg(radarNames.size()) << QString("Template files copied: %1").arg(copied);
}

} // namespace

QString defaultCrcRoot() { return QDir(qEnvironmentVariable("LOCALAPPDATA")).filePath("CRC"); }

QStringList crcArtccIds(const QString &crcRoot) {
    QStringList ids;
    for (const auto &file : QDir(QDir(crcRoot).filePath("ARTCCs")).entryInfoList({"*.json"}, QDir::Files, QDir::Name))
        ids << file.completeBaseName().toUpper();
    return ids;
}

QString crcArtccFile(const QString &artcc) {
    const QString text = artcc.trimmed();
    if (text.isEmpty()) throw QString("Choose a CRC ARTCC.");
    if (QFileInfo(text).isFile()) return QFileInfo(text).absoluteFilePath();
    const QString path = QDir(defaultCrcRoot()).filePath("ARTCCs/" + text.toUpper() + ".json");
    if (QFileInfo::exists(path)) return path;
    throw QString("CRC data for %1 was not found (%2). Open the ARTCC in CRC once so its data is downloaded.")
        .arg(text, QDir::toNativeSeparators(path));
}

VatsysResult crcToVatsys(const QString &artcc, const QString &videoMaps, const QString &templateProfile,
                         const QString &destination, const CrcVatsysOptions &options) {
    const QString artccPath = crcArtccFile(artcc);
    if (videoMaps.trimmed().isEmpty() || !QFileInfo(videoMaps).isDir())
        throw QString("Choose CRC's VideoMaps folder (usually %1).")
            .arg(QDir::toNativeSeparators(QDir(defaultCrcRoot()).filePath("VideoMaps")));
    const QString target = vatsys::checkOutput(templateProfile, destination);

    CrcWriter w;
    w.artccPath = artccPath;
    w.mapRoot = QFileInfo(videoMaps).absoluteFilePath();
    w.templateDir = templateProfile;
    w.destination = target;
    w.options = options;
    w.data = json(artccPath);
    w.root = w.data.value("facility").toObject();
    w.artcc = w.data.value("id").toString(w.root.value("id").toString()).trimmed().toUpper();
    if (w.artcc.isEmpty() || w.root.isEmpty()) throw QString("%1 is not a CRC ARTCC file.").arg(QDir::toNativeSeparators(artccPath));
    // The map folder may be CRC's VideoMaps or the ARTCC's own folder inside it.
    if (QFileInfo(w.mapRoot).fileName().compare(w.artcc, Qt::CaseInsensitive) == 0) w.mapRoot = QFileInfo(w.mapRoot).absolutePath();

    w.collect(w.root, {}, true);
    if (w.positions.isEmpty() && w.displays.isEmpty()) throw QString("%1 has no positions or displays to convert.").arg(w.artcc);
    w.loadNavData();
    w.locate();

    vatsys::resetOutput(target, artccPath);
    w.writeMaps();
    w.writeSectors();
    w.writePositions();
    w.writeAirspace();
    w.writeSystemFiles();

    VatsysResult result;
    result.profile = target;
    result.summary = w.summary;
    result.warnings = w.warnings;
    result.warnings << "CRC has no airspace volumes: sectors have no jurisdiction area, so conflict alerts are off and "
                       "hand-offs and jurisdiction must be managed manually.";
    return result;
}

} // namespace scopebridge

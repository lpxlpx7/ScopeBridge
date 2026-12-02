// Copyright (C) 2026 ScopeBridge contributors.
// SPDX-License-Identifier: GPL-3.0-only

#include "converter.h"
#include "model.h"
#include "common/files.h"

#include <QDate>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QStandardPaths>
#include <algorithm>
#include <cmath>

namespace scopebridge {

namespace {

using namespace vatsys;

const QString kHead = "<?xml version=\"1.0\" encoding=\"utf-8\"?>";
const QString kMarker = ".scopebridge-vatsys";

// System files EuroScope has no equivalent for; they are copied from the template unchanged.
const QStringList kTemplateFiles = {"ATIS.xml", "CPDLC.xml", "Colours.xml", "Labels.xml", "MET.xml", "Performance.xml",
                                    "SSRAssignment.xml", "Strips.xml", "Tracks.xml", "DefaultJurisdiction.xml",
                                    "RestrictedAreas.xml"};

QString esc(const QString &text) { return text.toHtmlEscaped(); }

QString readText(const QString &path) {
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return {};
    QByteArray bytes = f.readAll();
    if (bytes.startsWith("\xEF\xBB\xBF")) bytes.remove(0, 3);
    return QString::fromUtf8(bytes);
}

QString frequency(const QString &value) {
    bool ok = false;
    const double f = value.toDouble(&ok);
    return ok ? QString::number(f, 'f', 3) : QString("199.998");
}

struct Box {
    double minLat = 1e9, maxLat = -1e9, minLon = 1e9, maxLon = -1e9;
    void add(const Point &p) {
        minLat = std::min(minLat, p.lat); maxLat = std::max(maxLat, p.lat);
        minLon = std::min(minLon, p.lon); maxLon = std::max(maxLon, p.lon);
    }
    bool valid() const { return minLat <= maxLat; }
    Point center() const { return {(minLat + maxLat) / 2, (minLon + maxLon) / 2}; }
};

struct Map { QString file, name, body; };

struct Writer {
    EsPackage es;
    QString templateDir, destination;
    bool sameFir = false;
    VatsysOptions options;
    QStringList colours, summary, warnings;
    QList<Map> maps;
    QHash<QString, int> positionById;
    QString topId;
    QSet<QString> memberIds, includedIds;
    QMap<QString, QStringList> volumesOf;          // position id -> volume names
    QMap<QString, QStringList> responsible;        // position id -> ids it covers when they are offline
    QHash<QString, const Sector *> volume;         // unique volume name -> sector
    QStringList volumeOrder;
    QStringList memberAirports;

    QString colour(const QString &name) const {
        return colours.contains(name) ? QString(" CustomColourName=\"%1\"").arg(name) : QString();
    }
    const Position *position(const QString &id) const {
        const auto it = positionById.constFind(id);
        return it == positionById.cend() ? nullptr : &es.positions.at(*it);
    }
    QString facilityOf(const Sector &s) const {
        if (const Position *p = position(s.owners.value(0))) return p->facility();
        for (const QString &f : {"CTR", "APP", "TWR"}) if (s.name.contains("_" + f)) return f;
        return "CTR";
    }

    void classify();
    void writeVolumes();
    void writeSectors();
    void writeAirspace();
    void buildMaps();
    void writePositions();
    void writeSystemFiles();
    void write(const QString &name, const QStringList &lines) const {
        scopebridge::write(QDir(destination).filePath(name), lines.join('\n') + '\n');
    }
};

void Writer::classify() {
    for (int i = 0; i < es.positions.size(); ++i)
        if (!positionById.contains(es.positions[i].id)) positionById.insert(es.positions[i].id, i);
    for (const auto &p : es.positions) if (p.callsign == es.topCallsign) topId = p.id;
    if (topId.isEmpty()) for (const auto &p : es.positions) if (p.callsign == es.fir + "_CTR") topId = p.id;
    if (topId.isEmpty())
        warnings << "The FIR's own position (" + (es.topCallsign.isEmpty() ? es.fir + "_CTR" : es.topCallsign)
                        + ") is not in [POSITIONS]; every sector was treated as part of this FIR.";
    QSet<QString> used;
    for (const auto &s : es.sectors) {
        if (s.polygon.isEmpty()) continue;
        QString name = s.name;
        for (int n = 2; used.contains(name); ++n) name = s.name + "_" + QString::number(n);
        used.insert(name);
        volume.insert(name, &s); volumeOrder << name;
        const QString owner = s.owners.value(0);
        const bool member = topId.isEmpty() || s.owners.contains(topId);
        if (!position(owner)) continue;
        volumesOf[owner] << name;
        includedIds.insert(owner);
        if (member) {
            memberIds.insert(owner);
            if (facilityOf(s) != "CTR") memberAirports << s.airports;
            // Every position down EuroScope's owner list, up to the FIR's own, belongs to this FIR.
            for (const auto &id : s.owners) {
                if (position(id)) { memberIds.insert(id); includedIds.insert(id); }
                if (id == topId) break;
            }
        }
        // Each owner in EuroScope's list takes over from the one before it when that one is offline.
        QString previous;
        for (const auto &id : s.owners) {
            if (!position(id) || id == previous) continue;
            if (!previous.isEmpty() && !responsible[id].contains(previous)) responsible[id] << previous;
            previous = id;
        }
    }
    QSet<QString> prefixes;
    for (const auto &id : memberIds) prefixes.insert(position(id)->prefix);
    for (const auto &p : es.positions)
        if (!volumesOf.contains(p.id) && prefixes.contains(p.prefix)) { memberIds.insert(p.id); includedIds.insert(p.id); }
    for (const auto &a : es.airports) if (prefixes.contains(a.icao)) memberAirports << a.icao;
    memberAirports.removeDuplicates(); memberAirports.sort();
}

void Writer::writeVolumes() {
    QStringList out{kHead, "<Volumes>"};
    for (const auto &name : volumeOrder) {
        out << QString("  <Boundary Name=\"%1\">").arg(esc(name));
        QStringList coords;
        for (const auto &p : volume[name]->polygon) coords << "    " + decimal(p);
        out << coords.join("/\n") << "  </Boundary>";
    }
    for (const auto &name : volumeOrder) {
        const Sector *s = volume[name];
        out << QString("  <Volume Name=\"%1\" LowerLimit=\"%2\" UpperLimit=\"%3\">").arg(esc(name)).arg(s->lower).arg(s->upper)
            << QString("    <Boundaries>%1</Boundaries>").arg(esc(name)) << "  </Volume>";
    }
    out << "</Volumes>";
    write("Volumes.xml", out);
    summary << QString("Volumes: %1").arg(volumeOrder.size());
}

void Writer::writeSectors() {
    QStringList out{kHead, "<Sectors>"};
    QStringList ids(includedIds.cbegin(), includedIds.cend());
    std::sort(ids.begin(), ids.end(), [&](const QString &a, const QString &b) { return position(a)->callsign < position(b)->callsign; });
    for (const auto &id : ids) {
        const Position *p = position(id);
        QStringList covered;
        for (const auto &other : responsible.value(id)) if (includedIds.contains(other)) covered << other;
        const QString open = QString("  <Sector FullName=\"%1\" Frequency=\"%2\" Callsign=\"%3\" Name=\"%4\"")
                                 .arg(esc(p->name), frequency(p->frequency), esc(p->callsign), esc(p->id));
        if (!volumesOf.contains(id) && covered.isEmpty()) { out << open + " />"; continue; }
        out << open + ">";
        if (volumesOf.contains(id)) out << "    <Volumes>" + esc(volumesOf[id].join(',')) + "</Volumes>";
        if (!covered.isEmpty()) out << "    <ResponsibleSectors>" + esc(covered.join(',')) + "</ResponsibleSectors>";
        out << "  </Sector>";
    }
    out << "</Sectors>";
    write("Sectors.xml", out);
    summary << QString("Sectors: %1 (%2 in %3)").arg(ids.size()).arg(memberIds.size()).arg(es.fir);
}

void Writer::writeAirspace() {
    // Coordinates to point names, for airways. Navaids are written "NAME VOR"/"NAME NDB" as vatSys expects.
    QHash<QString, QString> names;
    for (const auto &n : es.navaids) if (n.type == "Fix" && !names.contains(pointKey(n.p))) names.insert(pointKey(n.p), n.name);
    for (const auto &n : es.navaids) if (n.type != "Fix") names.insert(pointKey(n.p), n.name + " " + n.type);

    QStringList out{kHead, "<Airspace xmlns:xsd=\"http://www.w3.org/2001/XMLSchema\" xmlns:xsi=\"http://www.w3.org/2001/XMLSchema-instance\">"};

    // SystemRunways: SIDs and STARs listed per airport runway.
    QMap<QString, QMap<QString, QList<const Procedure *>>> byRunway;
    QHash<QString, QSet<QString>> runwaysOf;
    for (const auto &a : es.airports) for (const auto &r : a.runways) runwaysOf[a.icao].insert(r.name);
    int unknownRunways = 0;
    for (const auto &p : es.procedures) {
        if (!runwaysOf.value(p.airport).contains(p.runway)) { ++unknownRunways; continue; }
        byRunway[p.airport][p.runway] << &p;
    }
    if (unknownRunways) warnings << QString("%1 SID/STAR entr(ies) name a runway missing from [RUNWAY] and were skipped.").arg(unknownRunways);
    out << "  <SystemRunways>";
    for (auto airport = byRunway.cbegin(); airport != byRunway.cend(); ++airport) {
        out << QString("    <Airport Name=\"%1\">").arg(esc(airport.key()));
        for (auto runway = airport->cbegin(); runway != airport->cend(); ++runway) {
            out << QString("      <Runway Name=\"%1\" DataRunway=\"%1\">").arg(esc(runway.key()));
            QSet<QString> seen;
            for (const bool sid : {true, false})
                for (const Procedure *p : *runway) {
                    const QString key = (sid ? "S" : "A") + p->name;
                    if (p->sid != sid || seen.contains(key)) continue;
                    seen.insert(key);
                    out << QString("        <%1 Name=\"%2\" />").arg(sid ? "SID" : "STAR", esc(p->name));
                }
            out << "      </Runway>";
        }
        out << "    </Airport>";
    }
    out << "  </SystemRunways>";

    // Airways: segments are chained through shared points; a junction or an unnamed point starts a new chain.
    // vatSys keys airways by name, so each airway is written once: chains that meet end to end are
    // joined, and when an airway still has separate pieces (a branch or a gap) the longest one is kept.
    out << "  <Airways>";
    int airwayCount = 0;
    QStringList branched;
    QMap<QString, QList<Polyline>> airways;
    for (const QString &section : {"HIGH AIRWAY", "LOW AIRWAY"})
        for (const auto &segment : es.lines.value(section)) airways[segment.name] << segment;
    QList<Polyline> airwayLines;
    for (auto it = airways.cbegin(); it != airways.cend(); ++it) {
        const auto &segments = it.value();
        QHash<QString, QList<int>> at;
        for (int i = 0; i < segments.size(); ++i) {
            at[pointKey(segments[i].points.first())] << i;
            at[pointKey(segments[i].points.last())] << i;
        }
        QVector<bool> used(segments.size(), false);
        QList<QStringList> pieces;
        auto walk = [&](int first, bool fromStart) {
            QList<Point> chain{fromStart ? segments[first].points.first() : segments[first].points.last()};
            int seg = first;
            while (seg >= 0) {
                used[seg] = true;
                const auto &s = segments[seg];
                const Point next = pointKey(s.points.first()) == pointKey(chain.last()) ? s.points.last() : s.points.first();
                chain << next;
                seg = -1;
                const auto incident = at.value(pointKey(next));
                if (incident.size() != 2) break;
                for (int i : incident) if (!used[i]) seg = i;
            }
            airwayLines << Polyline{it.key(), {}, chain};
            QStringList route;
            auto flush = [&] {
                if (route.size() >= 2) pieces << route;
                route.clear();
            };
            for (const auto &p : chain) {
                const QString name = names.value(pointKey(p));
                if (name.isEmpty()) flush(); else route << name;
            }
            flush();
        };
        for (int i = 0; i < segments.size(); ++i) {
            if (used[i]) continue;
            const bool startOpen = at.value(pointKey(segments[i].points.first())).size() != 2;
            const bool endOpen = at.value(pointKey(segments[i].points.last())).size() != 2;
            if (startOpen || !endOpen) walk(i, true); else walk(i, false);
        }
        auto reversed = [](QStringList list) { std::reverse(list.begin(), list.end()); return list; };
        for (bool joined = true; joined && pieces.size() > 1;) {
            joined = false;
            for (int i = 0; i < pieces.size() && !joined; ++i)
                for (int j = 0; j < pieces.size() && !joined; ++j) {
                    if (i == j) continue;
                    const QStringList b = pieces[j];
                    QStringList &a = pieces[i];
                    if (a.last() == b.first()) a << b.mid(1);
                    else if (a.last() == b.last()) a << reversed(b).mid(1);
                    else continue;
                    pieces.removeAt(j);
                    joined = true;
                }
        }
        if (pieces.isEmpty()) continue;
        const auto longest = std::max_element(pieces.cbegin(), pieces.cend(),
                                              [](const QStringList &a, const QStringList &b) { return a.size() < b.size(); });
        if (pieces.size() > 1) branched << it.key();
        out << QString("    <Airway Name=\"%1\">\n%2\n</Airway>").arg(esc(it.key()), esc(longest->join("/\n")));
        ++airwayCount;
    }
    out << "  </Airways>";
    if (!branched.isEmpty())
        warnings << QString("%1 airway(s) branch or have gaps; vatSys takes one route per airway name, so the longest part "
                            "was kept (the map still draws all of them): %2").arg(branched.size()).arg(branched.mid(0, 15).join(", "));
    es.lines["AIRWAY CHAINS"] = airwayLines;

    out << "  <Intersections>";
    QList<Navaid> sorted = es.navaids;
    std::stable_sort(sorted.begin(), sorted.end(), [](const Navaid &a, const Navaid &b) { return a.name < b.name; });
    for (const auto &n : sorted) {
        if (n.type == "Fix") out << QString("    <Point Name=\"%1\" Type=\"Fix\">%2</Point>").arg(esc(n.name), iso(n.p));
        else out << QString("    <Point Name=\"%1\" Type=\"Navaid\" NavaidType=\"%2\" Frequency=\"%3\">%4</Point>")
                        .arg(esc(n.name), n.type, n.frequency, iso(n.p));
    }
    out << "  </Intersections>";

    out << "  <SIDSTARs>";
    QMap<QString, QList<const Procedure *>> grouped;     // "S|ZSPD|NAME"
    for (const auto &p : es.procedures)
        if (runwaysOf.value(p.airport).contains(p.runway)) grouped[(p.sid ? "S|" : "T|") + p.airport + "|" + p.name] << &p;
    for (auto it = grouped.cbegin(); it != grouped.cend(); ++it) {
        const Procedure *first = it->first();
        QStringList runways;
        for (const auto *p : *it) if (!runways.contains(p->runway)) runways << p->runway;
        const QString tag = first->sid ? "SID" : "STAR";
        out << QString("    <%1 Name=\"%2\" Airport=\"%3\" Runways=\"%4\">").arg(tag, esc(first->name), esc(first->airport), esc(runways.join(',')));
        QSet<QString> seen;
        for (const auto *p : *it) {
            if (seen.contains(p->runway)) continue;
            seen.insert(p->runway);
            out << QString("      <Route Runway=\"%1\">%2</Route>").arg(esc(p->runway), esc(p->route.join('/')));
        }
        out << QString("    </%1>").arg(tag);
    }
    out << "  </SIDSTARs>";

    out << "  <Airports>";
    for (const auto &a : es.airports) {
        out << QString("    <Airport ICAO=\"%1\" FullName=\"%2\" Position=\"%3\" Elevation=\"0\">")
                   .arg(esc(a.icao), esc(a.name.isEmpty() ? a.icao : a.name), iso(a.p));
        for (const auto &r : a.runways) out << QString("      <Runway Name=\"%1\" Position=\"%2\" />").arg(esc(r.name), iso(r.threshold));
        out << "    </Airport>";
    }
    out << "  </Airports>" << "</Airspace>";
    write("Airspace.xml", out);
    summary << QString("Airspace: %1 points, %2 airports, %3 airways, %4 SIDs/STARs")
                   .arg(es.navaids.size()).arg(es.airports.size()).arg(airwayCount).arg(grouped.size());
}

void Writer::buildMaps() {
    auto lineMap = [&](const QString &name, const QString &attributes, const QList<Polyline> &lines, bool comments) {
        if (lines.isEmpty()) return;
        QStringList out{kHead, "<Maps>", QString("  <Map Type=\"System\" Name=\"%1\"%2>").arg(name, attributes)};
        for (const auto &l : lines) {
            QStringList coords;
            for (const auto &p : l.points) coords << "      " + iso(p);
            if (comments) out << "    <Line>" << "      <!--" + esc(l.name).remove("--") + "-->";
            else out << (l.name.isEmpty() ? QString("    <Line>") : QString("    <Line Name=\"%1\">").arg(esc(l.name)));
            out << coords.join("/\n") << "    </Line>";
        }
        out << "  </Map>" << "</Maps>";
        maps << Map{name + ".xml", name, out.join('\n')};
    };
    auto pointMap = [&](const QString &file, const QString &name, const QString &element, const QList<Label> &points) {
        if (points.isEmpty()) return;
        QStringList out{kHead, "<Maps>", QString("  <Map Type=\"System\" Name=\"%1\" Priority=\"2\">").arg(name), "    " + element};
        for (const auto &l : points) out << QString("      <Point Name=\"%1\">%2</Point>").arg(esc(l.text), iso(l.p));
        out << "    " + element.section(' ', 0, 0).replace('<', "</") + ">" << "  </Map>" << "</Maps>";
        maps << Map{file, name, out.join('\n')};
    };

    // Sector boundaries, by facility and by FIR membership.
    QMap<QString, QList<Polyline>> boundaries;
    for (const auto &name : volumeOrder) {
        const Sector *s = volume[name];
        const QString group = !memberIds.contains(s->owners.value(0)) ? "NEIGHBOR" : facilityOf(*s);
        boundaries[group == "CTR" || group == "APP" || group == "TWR" || group == "NEIGHBOR" ? group : "CTR"]
            << Polyline{name, {}, s->polygon};
    }
    lineMap("ES_CTR_BOUNDARIES", " Priority=\"3\" Pattern=\"Solid\"", boundaries.value("CTR"), true);
    lineMap("ES_APP_BOUNDARIES", " Priority=\"2\" Pattern=\"Solid\"" + colour("TMAColor"), boundaries.value("APP"), true);
    lineMap("ES_TWR_BOUNDARIES", " Priority=\"1\" Pattern=\"Solid\"" + colour("TWRColor"), boundaries.value("TWR"), true);
    lineMap("ES_NEIGHBOR_BOUNDARIES", " Priority=\"3\" Pattern=\"Dashed\"", boundaries.value("NEIGHBOR"), true);

    lineMap("ES_AIRWAYS", " Priority=\"2\" Pattern=\"Hash\"", es.lines.value("AIRWAY CHAINS"), false);
    lineMap("ES_RUNWAYS", " Priority=\"1\" Pattern=\"Solid\"" + colour("VeryLightGrey"), es.lines.value("RUNWAY"), false);
    QList<Polyline> artcc;
    for (const QString &s : {"ARTCC", "ARTCC HIGH", "ARTCC LOW"}) artcc << es.lines.value(s);
    lineMap("ES_ARTCC", " Priority=\"3\" Pattern=\"Solid\"", artcc, false);
    lineMap("ES_GEO", " Priority=\"1\" Pattern=\"Solid\"", es.lines.value("GEO"), false);
    if (options.procedures) {
        lineMap("ES_SID", " Priority=\"1\" Pattern=\"Solid\"" + colour("SIDColor"), es.lines.value("SID"), false);
        lineMap("ES_STAR", " Priority=\"1\" Pattern=\"Solid\"" + colour("STARColor"), es.lines.value("STAR"), false);
    }

    QList<Label> fixes, navaids, airports, airportNames;
    for (const auto &n : es.navaids) (n.type == "Fix" ? fixes : navaids) << Label{n.name, n.p};
    for (const auto &a : es.airports) airports << Label{a.icao, a.p};
    pointMap("ES_WAYPOINTS.xml", "ES_WAYPOINTS", "<Symbol Type=\"HollowTriangle\">", fixes);
    pointMap("ES_WAYPOINT_NAMES.xml", "ES_WAYPOINT_NAMES", "<Label HasLeader=\"true\" LabelOrientation=\"SE\">", fixes);
    pointMap("ES_NAVAIDS.xml", "ES_NAVAIDS", "<Symbol Type=\"DotFillCircle\">", navaids);
    pointMap("ES_NAVAID_NAMES.xml", "ES_NAVAID_NAMES", "<Label HasLeader=\"true\" LabelOrientation=\"SE\">", navaids);
    pointMap("ES_AIRPORTS.xml", "ES_AIRPORTS", "<Symbol Type=\"Reticle\">", airports);
    pointMap("ES_AIRPORT_NAMES.xml", "ES_AIRPORT_NAMES", "<Label HasLeader=\"true\" LabelOrientation=\"NE\">", airports);
    pointMap("ES_LABELS.xml", "ES_LABELS", "<Label HasLeader=\"False\" Alignment=\"Center\" VerticalAlignment=\"Middle\">", es.labels);

    // Sector frequencies at the centre of each FIR sector.
    QList<Label> frequencies;
    for (const auto &id : memberIds) {
        const Position *p = position(id);
        if (!volumesOf.contains(id) || p->facility() != "CTR") continue;
        Box box;
        for (const auto &v : volumesOf[id]) for (const auto &pt : volume[v]->polygon) box.add(pt);
        frequencies << Label{p->id + " " + frequency(p->frequency), box.center()};
    }
    std::sort(frequencies.begin(), frequencies.end(), [](const Label &a, const Label &b) { return a.text < b.text; });
    pointMap("ES_SECTOR_FREQS.xml", "ES_SECTOR_FREQS", "<Label HasLeader=\"False\" Alignment=\"Center\" VerticalAlignment=\"Middle\">", frequencies);

    if (!es.regions.isEmpty()) {
        QStringList out{kHead, "<Maps>", "  <Map Type=\"Filled\" Name=\"ES_REGIONS\" Priority=\"1\">"};
        for (const auto &r : es.regions) {
            if (r.points.size() < 3) continue;
            QStringList coords;
            for (const auto &p : r.points) coords << iso(p);
            out << QString("    <Infill Name=\"%1\">").arg(esc(r.name.isEmpty() ? r.color : r.name))
                << "      <Point>" + coords.join("/\n") + "</Point>" << "    </Infill>";
        }
        out << "  </Map>" << "</Maps>";
        maps << Map{"ES_REGIONS.xml", "ES_REGIONS", out.join('\n')};
    }
    if (options.freetext)
        for (auto it = es.freetext.cbegin(); it != es.freetext.cend(); ++it) {
            const QString name = "FREETEXT_" + safe(it.key());
            pointMap("ES_FREETEXT/" + name + ".xml", name, "<Label HasLeader=\"False\" Alignment=\"Center\" VerticalAlignment=\"Middle\">", *it);
        }

    const QString coastline = QDir(templateDir).filePath("Maps/COASTLINE.xml");
    if (sameFir && QFileInfo::exists(coastline)) maps << Map{"COASTLINE.xml", "COASTLINE", readText(coastline)};

    QDir().mkpath(QDir(destination).filePath("Maps"));
    for (const auto &m : maps) {
        const QString path = QDir(destination).filePath("Maps/" + m.file);
        QDir().mkpath(QFileInfo(path).absolutePath());
        scopebridge::write(path, m.body.endsWith('\n') ? m.body : m.body + '\n');
    }
    summary << QString("Maps: %1").arg(maps.size());
}

void Writer::writePositions() {
    QSet<QString> available;
    for (const auto &m : maps) if (!m.file.contains('/')) available.insert(m.name);
    auto mapsFor = [&](const QString &facility) {
        QStringList list;
        if (facility == "CTR") list = {"ES_AIRPORTS", "ES_AIRPORT_NAMES", "ES_NAVAIDS", "ES_NAVAID_NAMES", "ES_AIRWAYS",
                                       "ES_CTR_BOUNDARIES", "ES_APP_BOUNDARIES", "ES_NEIGHBOR_BOUNDARIES", "ES_SECTOR_FREQS",
                                       "ES_ARTCC", "ES_GEO", "ES_REGIONS", "ES_LABELS", "COASTLINE"};
        else if (facility == "APP") list = {"ES_AIRPORTS", "ES_AIRPORT_NAMES", "ES_NAVAIDS", "ES_NAVAID_NAMES", "ES_WAYPOINTS",
                                            "ES_AIRWAYS", "ES_RUNWAYS", "ES_CTR_BOUNDARIES", "ES_APP_BOUNDARIES",
                                            "ES_TWR_BOUNDARIES", "ES_GEO", "ES_REGIONS", "ES_LABELS", "COASTLINE"};
        else list = {"ES_AIRPORTS", "ES_AIRPORT_NAMES", "ES_NAVAIDS", "ES_RUNWAYS", "ES_APP_BOUNDARIES",
                     "ES_TWR_BOUNDARIES", "ES_GEO", "ES_REGIONS", "ES_LABELS", "COASTLINE"};
        QStringList out;
        for (const auto &m : list) if (available.contains(m)) out << m;
        return out;
    };
    QHash<QString, QString> atis;
    for (const auto &p : es.positions) if (p.facility() == "ATIS") atis.insert(p.prefix, frequency(p.frequency));

    // Everything a position covers while the positions below it are offline (followed down the owner lists).
    auto covered = [&](const QString &id) {
        QStringList all{id};
        for (int i = 0; i < all.size(); ++i)
            for (const auto &other : responsible.value(all[i]))
                if (memberIds.contains(other) && !all.contains(other)) all << other;
        return all;
    };
    QList<const Position *> list;
    for (const auto &id : memberIds) {
        const Position *p = position(id);
        if ((volumesOf.contains(id) || responsible.contains(id)) && QStringList{"CTR", "APP", "TWR"}.contains(p->facility())) list << p;
    }
    const QStringList order{"CTR", "APP", "TWR"};
    std::sort(list.begin(), list.end(), [&](const Position *a, const Position *b) {
        const int fa = order.indexOf(a->facility()), fb = order.indexOf(b->facility());
        return fa != fb ? fa < fb : a->callsign < b->callsign;
    });
    QStringList out{kHead, "<Positions>"};
    for (const Position *p : list) {
        const QString facility = p->facility();
        // The display opens on the whole covered area; its default sectors are those of the same level.
        const QStringList area = covered(p->id);
        QStringList sectors;
        for (const auto &id : area)
            if (id == p->id || (volumesOf.contains(id) && position(id)->facility() == facility)) sectors << id;
        Box box;
        for (const auto &id : area) for (const auto &v : volumesOf.value(id)) for (const auto &pt : volume[v]->polygon) box.add(pt);
        if (!box.valid()) continue;
        const int range = facility == "CTR" ? 1500 : facility == "APP" ? 300 : 60;
        const int visibility = facility == "CTR" ? 200 : facility == "APP" ? 100 : 50;
        out << QString("  <Position Name=\"%1\" Type=\"ASD\" DefaultCenter=\"%2\" DefaultRange=\"%3\" VisibilityRange=\"%4\">")
                   .arg(esc(p->callsign), decimal(box.center())).arg(range).arg(visibility);
        out << "    <Sectors>";
        for (const auto &id : sectors) out << QString("      <Sector Name=\"%1\" />").arg(esc(id));
        out << "    </Sectors>" << "    <ManualVisibility>";
        // Visibility points cover the sector: a grid of up to 3x3 points over its bounding box.
        const double cosLat = std::max(0.2, std::cos(box.center().lat * 3.141592653589793 / 180.0));
        const double step = visibility * 1.4 / 60.0;
        const int rows = std::clamp(int(std::ceil((box.maxLat - box.minLat) / step)), 1, 3);
        const int cols = std::clamp(int(std::ceil((box.maxLon - box.minLon) * cosLat / step)), 1, 3);
        for (int r = 0; r < rows; ++r)
            for (int c = 0; c < cols; ++c)
                out << "      <Point>" + decimal(Point{box.minLat + (box.maxLat - box.minLat) * (r + 0.5) / rows,
                                                       box.minLon + (box.maxLon - box.minLon) * (c + 0.5) / cols}) + "</Point>";
        out << "    </ManualVisibility>" << "    <Maps>";
        for (const auto &m : mapsFor(facility)) out << QString("      <Map Name=\"%1\" />").arg(m);
        out << "    </Maps>";
        if (facility == "TWR" && atis.contains(p->prefix))
            out << "    <ATIS>" << QString("      <Editor Airport=\"%1\" Frequency=\"%2\" />").arg(esc(p->prefix), atis[p->prefix]) << "    </ATIS>";
        out << "    <Strips Mode=\"State\" Sort=\"Alpha\">";
        for (const QString &state : {"Jurisdiction", "Announced", "Preactive", "HandoverIn"})
            out << QString("      <Window Type=\"State\" State=\"%1\" Visible=\"true\" />").arg(state);
        out << "    </Strips>" << "    <ArrivalLists />"
            << QString("    <ControllerInfo Callsign=\"%1\">").arg(esc(p->callsign))
            << "      <Line>" + esc(p->name) + "</Line>" << "    </ControllerInfo>" << "  </Position>";
    }
    out << "</Positions>";
    write("Positions.xml", out);
    summary << QString("Display positions: %1").arg(list.size());
}

void Writer::writeSystemFiles() {
    int copied = 0;
    for (const auto &name : kTemplateFiles) {
        const QString source = QDir(templateDir).filePath(name);
        if (!QFileInfo::exists(source)) { warnings << "The template has no " + name + "; vatSys may use its defaults."; continue; }
        const QString target = QDir(destination).filePath(name);
        QFile::remove(target);
        if (!QFile::copy(source, target)) throw QString("Cannot copy %1").arg(source);
        ++copied;
    }

    const QString templateProfile = readText(QDir(templateDir).filePath("Profile.xml"));
    static const QRegularExpression servers("<Servers>.*</Servers>", QRegularExpression::DotMatchesEverythingOption);
    const auto serverMatch = servers.match(templateProfile);
    write("Profile.xml", {kHead,
        QString("<Profile Name=\"%1\" FullName=\"%2\">").arg(esc(es.fir), esc(QFileInfo(destination).fileName())),
        QString("\t<Version AIRAC=\"%1\" Revision=\"ScopeBridge\" PublishDate=\"%2\" />")
            .arg(es.airac, QDate::currentDate().toString("yyyyMMdd")),
        "\t" + (serverMatch.hasMatch() ? serverMatch.captured(0)
                                       : QString("<Servers>\n\t\t<VATSIMStatus url=\"https://status.vatsim.net/\" />\n\t</Servers>")),
        "</Profile>"});

    const QString airportList = memberAirports.join(',');
    QString misc = readText(QDir(templateDir).filePath("Misc.xml"));
    static const QRegularExpression filter("<FilterGroundTracks>[^<]*</FilterGroundTracks>");
    if (misc.isEmpty())
        misc = kHead + "\n<Misc>\n  <RVSMBand Lower=\"29100\" Upper=\"41100\" />\n  <Transition Altitude=\"9800\" />\n"
                       "  <FilterGroundTracks>" + airportList + "</FilterGroundTracks>\n</Misc>\n";
    else if (misc.contains(filter)) misc.replace(filter, "<FilterGroundTracks>" + airportList + "</FilterGroundTracks>");
    else misc.replace("</Misc>", "  <FilterGroundTracks>" + airportList + "</FilterGroundTracks>\n</Misc>");
    scopebridge::write(QDir(destination).filePath("Misc.xml"), misc);

    // Radar coverage and terrain belong to the area: kept from a template of the same FIR, otherwise generated.
    const QString radars = QDir(templateDir).filePath("Radars.xml");
    if (sameFir && QFileInfo::exists(radars)) {
        QFile::remove(QDir(destination).filePath("Radars.xml"));
        QFile::copy(radars, QDir(destination).filePath("Radars.xml"));
    } else {
        QStringList out{kHead, "<Radars>"};
        for (const auto &a : es.airports) {
            if (a.runways.isEmpty()) continue;
            for (const auto &[suffix, type, elevation, range] : {std::tuple{"SSR", "SSR_ModeC", 1000, 250}, std::tuple{"SMR", "SMR_ADSB", 100, 5}})
                out << QString("  <Radar Name=\"%1 %2\" Type=\"%3\" Elevation=\"%4\" MaxRange=\"%5\">").arg(a.icao, suffix, type).arg(elevation).arg(range)
                    << QString("    <Lat>%1</Lat>").arg(a.p.lat, 0, 'f', 6) << QString("    <Long>%1</Long>").arg(a.p.lon, 0, 'f', 6) << "  </Radar>";
        }
        out << "</Radars>";
        write("Radars.xml", out);
        warnings << "Radars.xml was generated (an SSR and a surface radar at each airport with runways); "
                    "use a template of the same FIR to keep real radar sites.";
    }
    const QString dem = QDir(templateDir).filePath("DEM.xml");
    if (sameFir && QFileInfo::exists(dem)) {
        QFile::remove(QDir(destination).filePath("DEM.xml"));
        QFile::copy(dem, QDir(destination).filePath("DEM.xml"));
    } else {
        static const QRegularExpression url("DownloadURL=\"([^\"]*)\"");
        const QString download = url.match(readText(dem)).captured(1);
        Box box;
        for (const auto &id : memberIds) for (const auto &v : volumesOf.value(id)) for (const auto &p : volume[v]->polygon) box.add(p);
        QStringList tiles;     // 10-degree tiles named by their north-west corner
        if (box.valid())
            for (int lon = int(std::floor(box.minLon / 10)) * 10; lon <= box.maxLon; lon += 10)
                for (int lat = int(std::ceil(box.minLat / 10)) * 10; lat - 10 < box.maxLat; lat += 10)
                    tiles << QString("%1%2%3%4").arg(lon < 0 ? 'w' : 'e').arg(std::abs(lon), 3, 10, QChar('0'))
                                 .arg(lat < 0 ? 's' : 'n').arg(std::abs(lat), 2, 10, QChar('0'));
        write("DEM.xml", {kHead, QString("<DEM DownloadURL=\"%1\">").arg(esc(download)),
                          "  <RequiredDataRegions>" + tiles.join(',') + "</RequiredDataRegions>", "</DEM>"});
    }

    // Conflict alerts use the FIR's own approach/tower and en-route volumes.
    QStringList terminal, enroute;
    for (const auto &name : volumeOrder) {
        const Sector *s = volume[name];
        if (!memberIds.contains(s->owners.value(0))) continue;
        (facilityOf(*s) == "CTR" ? enroute : terminal) << name;
    }
    const QString vertical = "      <Vertical LowerLevel=\"0\" UpperLevel=\"27600\" Height=\"600\" HeightWithRVSM=\"600\"/>\n"
                             "      <Vertical LowerLevel=\"27601\" UpperLevel=\"41100\" Height=\"1600\" HeightWithRVSM=\"600\"/>\n"
                             "      <Vertical LowerLevel=\"41101\" UpperLevel=\"99999\" Height=\"1600\" HeightWithRVSM=\"1600\"/>";
    auto alert = [&](const QString &tag, const QString &name, const QString &lateral, int seconds, int priority, const QStringList &volumes) {
        return QString("    <%1 Name=\"%2\" LateralNM=\"%3\" SecondsLookahead=\"%4\" AlertPriority=\"%5\">\n%6\n      <Volumes>%7</Volumes>\n    </%1>")
            .arg(tag, name, lateral).arg(seconds).arg(priority).arg(vertical, esc(volumes.join(',')));
    };
    write("AlertParameters.xml", {kHead, "<AlertParameters>", "  <ConflictAlerts>",
        alert("STCA", "TMA", "2.7", 45, 1, terminal), alert("STCA", "ENR", "5.4", 45, 1, enroute),
        alert("MTCA", "ENR", "5.4", 300, 3, enroute), "  </ConflictAlerts>",
        "  <EMG SSRCode=\"7700\" AlertPriority=\"2\"/>", "  <RAD SSRCode=\"7600\" AlertPriority=\"2\"/>",
        "  <RAM WaypointNodeRadius=\"20\" CorridorWidth=\"14\" AirportRadius=\"25\" AlertPriority=\"3\"/>",
        "  <MPR SecondsAfterETO=\"180\" AlertPriority=\"4\"/>", "  <ETO SecondsDifferentFromSystem=\"180\" AlertPriority=\"4\"/>",
        "  <DAIW SecondsLookahead=\"120\" LateralNM=\"1\" AlertPriority=\"1\" />",
        "  <CLAM AltitudeDeviation=\"250\" MinutesMaintaining=\"15\" AlertPriority=\"3\"/>",
        "  <MSAW Height=\"900\" SecondsLookahead=\"30\" AlertPriority=\"1\" />", "</AlertParameters>"});

    summary << QString("Template files copied: %1").arg(copied);
}

} // namespace

QString defaultVatsysProfiles() {
    return QDir(QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation)).filePath("vatSys Files/Profiles");
}

QString findVatsysTemplate(const QString &profilesDir, const QString &fir) {
    if (fir.isEmpty()) return {};
    static const QRegularExpression nameAttribute("<Profile\\b[^>]*?\\sName=\"([^\"]*)\"");
    const auto entries = QDir(profilesDir).entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name);
    for (const auto &entry : entries) {
        if (QFileInfo::exists(QDir(entry.filePath()).filePath(kMarker))) continue;
        const QString name = nameAttribute.match(readText(QDir(entry.filePath()).filePath("Profile.xml"))).captured(1);
        if (name.compare(fir, Qt::CaseInsensitive) == 0) return entry.filePath();
    }
    for (const auto &entry : entries)
        if (!QFileInfo::exists(QDir(entry.filePath()).filePath(kMarker)) && entry.fileName().startsWith(fir + " ", Qt::CaseInsensitive))
            return entry.filePath();
    return {};
}

VatsysResult esToVatsys(const QString &sectorPath, const QString &extensionPath, const QString &templateProfile,
                        const QString &destination, const VatsysOptions &options) {
    if (sectorPath.trimmed().isEmpty()) throw QString("Choose a EuroScope .sct file first.");
    if (!QFileInfo(sectorPath).isFile()) throw QString("EuroScope sector was not found: %1").arg(sectorPath);
    if (extensionPath.trimmed().isEmpty() || !QFileInfo(extensionPath).isFile())
        throw QString("The EuroScope extension (.ese) is required: vatSys sectors and volumes come from its [AIRSPACE] and [POSITIONS].");
    if (templateProfile.trimmed().isEmpty() || !QFileInfo(templateProfile).isDir())
        throw QString("Choose an existing vatSys profile folder as the template.");
    if (destination.trimmed().isEmpty()) throw QString("Choose an output folder for the vatSys profile.");
    const QString target = QFileInfo(destination).absoluteFilePath();
    if (target.compare(QFileInfo(templateProfile).absoluteFilePath(), Qt::CaseInsensitive) == 0)
        throw QString("The output folder is the template profile. Choose a different output folder.");
    QDir dir(target);
    if (dir.exists() && !dir.isEmpty() && !QFileInfo::exists(dir.filePath(kMarker)))
        throw QString("%1 already exists and was not created by ScopeBridge. Choose an empty or new folder.").arg(target);

    Writer w;
    w.templateDir = templateProfile;
    w.destination = target;
    w.options = options;
    const QString fir = QFileInfo(sectorPath).completeBaseName().toUpper();
    w.es.loadSector(vrc::readSectorText(sectorPath), fir);
    w.es.loadExtension(vrc::readSectorText(extensionPath));
    if (w.es.positions.isEmpty()) throw QString("The .ese has no [POSITIONS]; a vatSys profile needs at least one sector.");

    static const QRegularExpression nameAttribute("<Profile\\b[^>]*?\\sName=\"([^\"]*)\"");
    const QString templateName = nameAttribute.match(readText(QDir(templateProfile).filePath("Profile.xml"))).captured(1);
    w.sameFir = templateName.compare(fir, Qt::CaseInsensitive) == 0;
    static const QRegularExpression colourName("<Name>([^<]+)</Name>");
    for (auto it = colourName.globalMatch(readText(QDir(templateProfile).filePath("Colours.xml"))); it.hasNext();)
        w.colours << it.next().captured(1).trimmed();

    // A previous ScopeBridge output is regenerated. Plugins are never part of a converted profile, so a
    // Plugins folder that an older version copied there is removed as well.
    if (dir.exists(kMarker)) {
        QDir(dir.filePath("Maps")).removeRecursively();
        QDir(dir.filePath("Plugins")).removeRecursively();
    }
    if (!QDir().mkpath(target)) throw QString("Cannot create %1").arg(target);
    scopebridge::write(dir.filePath(kMarker), "Created by ScopeBridge from " + QFileInfo(sectorPath).absoluteFilePath() + "\n");

    w.classify();
    w.writeVolumes();
    w.writeSectors();
    w.writeAirspace();
    w.buildMaps();
    w.writePositions();
    w.writeSystemFiles();

    VatsysResult result;
    result.profile = target;
    result.summary = w.summary;
    result.warnings = w.es.warnings + w.warnings;
    if (!w.sameFir)
        result.warnings << QString("The template profile is %1, not %2: radar sites and coastline were not copied.")
                               .arg(templateName.isEmpty() ? QFileInfo(templateProfile).fileName() : templateName, fir);
    return result;
}

} // namespace scopebridge

// Copyright (C) 2026 ScopeBridge contributors.
// SPDX-License-Identifier: GPL-3.0-only

#include "maplayers.h"
#include "common/coordinates.h"
#include "common/files.h"
#include "crc/profile.h"

#include <QColor>
#include <QMap>
#include <cmath>

namespace scopebridge {

namespace {

QString point(const QJsonValue &v) {
    const auto a = v.toArray();
    if (a.size() < 2 || !a.at(0).isDouble() || !a.at(1).isDouble()) return {};
    const double lon = a.at(0).toDouble(), lat = a.at(1).toDouble();
    if (!std::isfinite(lat) || !std::isfinite(lon) || std::abs(lat) > 90 || std::abs(lon) > 180) return {};
    return dms(lat, true) + " " + dms(lon, false);
}

void lines(const QJsonArray &path, const QString &name, QStringList &out, int &count) {
    Q_UNUSED(name);
    for (int i = 1; i < path.size(); ++i) {
        const auto a = point(path.at(i - 1)), b = point(path.at(i));
        if (!a.isEmpty() && !b.isEmpty() && a != b) {
            out << a + " " + b + " CRCMap";
            ++count;
        }
    }
}

void geometry(const QJsonObject &g, const QString &name, QStringList &out, int &count) {
    const auto type = g.value("type").toString();
    const auto c = g.value("coordinates").toArray();
    if (type == "LineString") lines(c, name, out, count);
    else if (type == "MultiLineString" || type == "Polygon") {
        for (const auto &path : c) lines(path.toArray(), name, out, count);
    } else if (type == "MultiPolygon") {
        for (const auto &polygon : c)
            for (const auto &ring : polygon.toArray()) lines(ring.toArray(), name, out, count);
    } else if (type == "GeometryCollection") {
        for (const auto &part : g.value("geometries").toArray()) geometry(part.toObject(), name, out, count);
    }
}

QJsonArray swapped(const QJsonValue &v) {
    const auto pair = v.toArray();
    if (pair.size() < 2 || !pair.at(0).isDouble() || !pair.at(1).isDouble()) return {};
    const double lon = pair.at(0).toDouble(), lat = pair.at(1).toDouble();
    if (!std::isfinite(lon) || !std::isfinite(lat) || std::abs(lat) > 90 || std::abs(lon) > 180) return {};
    return QJsonArray{lat, lon};
}

void shapes(const QJsonObject &geometry, QJsonArray &lines, QJsonArray &polygons) {
    const QString type = geometry.value("type").toString();
    const QJsonArray coords = geometry.value("coordinates").toArray();
    auto path = [](const QJsonArray &input, int minimum) {
        QJsonArray output;
        for (const auto &point : input) { auto converted = swapped(point); if (!converted.isEmpty()) output.append(converted); }
        return output.size() >= minimum ? output : QJsonArray();
    };
    if (type == "LineString") { auto p = path(coords, 2); if (!p.isEmpty()) lines.append(p); }
    else if (type == "MultiLineString") {
        for (const auto &value : coords) { auto p = path(value.toArray(), 2); if (!p.isEmpty()) lines.append(p); }
    } else if (type == "Polygon" || type == "MultiPolygon") {
        const QJsonArray groups = type == "Polygon" ? QJsonArray{coords} : coords;
        for (const auto &group : groups)
            for (const auto &ring : group.toArray()) { auto p = path(ring.toArray(), 3); if (!p.isEmpty()) polygons.append(p); }
    } else if (type == "GeometryCollection") {
        for (const auto &part : geometry.value("geometries").toArray()) shapes(part.toObject(), lines, polygons);
    }
}

QJsonArray rgb(const QString &hex) {
    const QColor color(hex);
    return QJsonArray{color.red(), color.green(), color.blue()};
}

} // namespace

void buildMapLayers(const Map &map, QJsonArray &world, QJsonObject &colors, QJsonObject &styles) {
    const auto document = json(map.source);
    struct Group { QJsonArray paths; QString kind, style, color; };
    QMap<QString, Group> groups;
    const auto features = document.value("features").toArray();
    for (const auto &entry : features) {
        const auto feature = entry.toObject();
        const auto properties = feature.value("properties").toObject();
        const QString raw = properties.value("color").toString();
        const QColor color(raw);
        const QString hex = color.isValid() ? color.name().mid(1) : "adc1d7";
        QJsonArray strokes, fills;
        shapes(feature.value("geometry").toObject(), strokes, fills);
        for (const auto &kind : {QString("line"), QString("polygon")}) {
            const QJsonArray paths = kind == "line" ? strokes : fills;
            if (paths.isEmpty()) continue;
            const QString key = kind + "_" + hex;
            auto &group = groups[key]; group.kind = kind; group.color = hex;
            group.style = "crc_" + key;
            for (const auto &p : paths) group.paths.append(p);
        }
    }
    int counter = 0;
    for (auto it = groups.cbegin(); it != groups.cend(); ++it) {
        const Group &group = it.value();
        const QString colorName = "crc_color_" + group.color;
        colors.insert(colorName, rgb("#" + group.color));
        if (group.kind == "polygon") styles.insert(group.style, QJsonObject{{"fill", colorName}});
        else styles.insert(group.style, QJsonObject{{"line", colorName}, {"line-width", 1.4}});
        world.append(QJsonObject{{"id", "CRC_" + map.id + "_" + QString::number(++counter)},
                                 {"name", map.name + (groups.size() > 1 ? " " + group.kind + " #" + group.color : "")},
                                 {"style", group.style}, {"kind", group.kind}, {"visible", map.selected},
                                 {"lod", QJsonArray{0, 10000}}, {"geom", group.paths}});
    }
}

} // namespace scopebridge

// Copyright (C) 2026 ScopeBridge contributors.
// SPDX-License-Identifier: GPL-3.0-only

#include "navdata.h"

#include <QFile>
#include <cstring>

namespace scopebridge::crc {

namespace {

// Minimal protobuf wire-format reader. NavData.dat layout (field numbers):
//   1 airport { 1 faa, 2 icao, 3 artcc, 4 name, 5 elevation (double), 6 location, 7 runway* }
//     runway { 1 name, 2 heading (double), 3 length, 4 width, 5 threshold location, 6 end location }
//   2 fix     { 1 name, 2 location }
//   3 airway  { 1 name, 2 fix* }
//   4 DP / 5 STAR (not used: they name no airport or runway)
//   location  { 1 lat (double), 2 lon (double) }
struct Reader {
    const char *p = nullptr, *end = nullptr;

    [[noreturn]] static void damaged() { throw QString("CRC NavData.dat is damaged or has an unknown format."); }
    bool atEnd() const { return p >= end; }
    quint64 varint() {
        quint64 value = 0;
        for (int shift = 0; shift < 64; shift += 7) {
            if (p >= end) damaged();
            const quint8 c = quint8(*p++);
            value |= quint64(c & 0x7f) << shift;
            if (!(c & 0x80)) return value;
        }
        damaged();
    }
    void tag(int &field, int &type) {
        const quint64 key = varint();
        field = int(key >> 3); type = int(key & 7);
    }
    Reader message() {
        const quint64 size = varint();
        if (size > quint64(end - p)) damaged();
        Reader sub{p, p + size};
        p += size;
        return sub;
    }
    QString string() { const Reader r = message(); return QString::fromUtf8(r.p, int(r.end - r.p)); }
    double real() {
        if (end - p < 8) damaged();
        double value;
        std::memcpy(&value, p, 8);    // little-endian, as on every Windows target
        p += 8;
        return value;
    }
    void skip(int type) {
        switch (type) {
        case 0: varint(); break;
        case 1: if (end - p < 8) damaged(); p += 8; break;
        case 2: message(); break;
        case 5: if (end - p < 4) damaged(); p += 4; break;
        default: damaged();
        }
    }
};

LatLon location(Reader r) {
    LatLon l;
    int field, type;
    while (!r.atEnd()) {
        r.tag(field, type);
        if (field == 1 && type == 1) l.lat = r.real();
        else if (field == 2 && type == 1) l.lon = r.real();
        else r.skip(type);
    }
    return l;
}

NavRunway runway(Reader r) {
    NavRunway rw;
    int field, type;
    while (!r.atEnd()) {
        r.tag(field, type);
        if (field == 1 && type == 2) rw.name = r.string();
        else if (field == 5 && type == 2) rw.threshold = location(r.message());
        else if (field == 6 && type == 2) rw.end = location(r.message());
        else r.skip(type);
    }
    return rw;
}

NavAirport airport(Reader r) {
    NavAirport a;
    int field, type;
    while (!r.atEnd()) {
        r.tag(field, type);
        if (type == 2 && field == 1) a.faa = r.string();
        else if (type == 2 && field == 2) a.icao = r.string();
        else if (type == 2 && field == 3) a.artcc = r.string();
        else if (type == 2 && field == 4) a.name = r.string();
        else if (type == 1 && field == 5) a.elevation = r.real();
        else if (type == 2 && field == 6) a.p = location(r.message());
        else if (type == 2 && field == 7) a.runways << runway(r.message());
        else r.skip(type);
    }
    return a;
}

NavFix fix(Reader r) {
    NavFix f;
    int field, type;
    while (!r.atEnd()) {
        r.tag(field, type);
        if (field == 1 && type == 2) f.name = r.string();
        else if (field == 2 && type == 2) f.p = location(r.message());
        else r.skip(type);
    }
    return f;
}

NavRoute route(Reader r) {
    NavRoute a;
    int field, type;
    while (!r.atEnd()) {
        r.tag(field, type);
        if (field == 1 && type == 2) a.name = r.string();
        else if (field == 2 && type == 2) a.fixes << r.string();
        else r.skip(type);
    }
    return a;
}

} // namespace

NavData readNavData(const QString &path) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) throw QString("Cannot open %1: %2").arg(path, file.errorString());
    const QByteArray bytes = file.readAll();
    Reader r{bytes.constData(), bytes.constData() + bytes.size()};
    NavData data;
    int field, type;
    while (!r.atEnd()) {
        r.tag(field, type);
        if (type != 2) { r.skip(type); continue; }
        switch (field) {
        case 1: data.airports << airport(r.message()); break;
        case 2: data.fixes << fix(r.message()); break;
        case 3: data.airways << route(r.message()); break;
        default: r.message(); break;
        }
    }
    return data;
}

} // namespace scopebridge::crc

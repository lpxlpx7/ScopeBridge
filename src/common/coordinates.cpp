// Copyright (C) 2026 ScopeBridge contributors.
// SPDX-License-Identifier: GPL-3.0-only

#include "coordinates.h"

#include <QRegularExpression>
#include <cmath>

namespace scopebridge {

QString dms(double value, bool latitude) {
    const QChar direction = latitude ? (value < 0 ? 'S' : 'N') : (value < 0 ? 'W' : 'E');
    const qint64 millis = qRound64(std::abs(value) * 3600000.0);
    const qint64 degrees = millis / 3600000, minutes = millis / 60000 % 60;
    const double seconds = (millis % 60000) / 1000.0;
    return QString("%1%2.%3.%4").arg(direction).arg(degrees, 3, 10, QChar('0'))
        .arg(minutes, 2, 10, QChar('0')).arg(seconds, 6, 'f', 3, QChar('0'));
}

namespace {

const QRegularExpression &dmsPattern() {
    static const QRegularExpression re("^([NSEW])(\\d{1,3})\\.(\\d{1,2})\\.(\\d{1,2}(?:\\.\\d*)?)$",
                                       QRegularExpression::CaseInsensitiveOption);
    return re;
}

} // namespace

bool isDms(const QString &token) { return dmsPattern().match(token).hasMatch(); }

bool parseDms(const QString &token, bool latitude, double &value) {
    const auto m = dmsPattern().match(token);
    if (!m.hasMatch()) return false;
    const QChar hemisphere = m.captured(1).at(0).toUpper();
    if (latitude != (hemisphere == 'N' || hemisphere == 'S')) return false;
    QString seconds = m.captured(4); if (seconds.endsWith('.')) seconds.chop(1);
    double v = m.captured(2).toInt() + m.captured(3).toInt() / 60.0 + seconds.toDouble() / 3600.0;
    if (hemisphere == 'S' || hemisphere == 'W') v = -v;
    if (std::abs(v) > (latitude ? 90 : 180)) return false;
    value = v;
    return true;
}

} // namespace scopebridge

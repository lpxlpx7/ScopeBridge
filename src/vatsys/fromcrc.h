// Copyright (C) 2026 ScopeBridge contributors.
// SPDX-License-Identifier: GPL-3.0-only

#pragma once

#include "converter.h"

namespace scopebridge {

struct CrcVatsysOptions {
    bool allMaps = false;       // also convert video maps that no display references
    bool navdata = true;        // airports, runways, fixes and airways from CRC NavData.dat
};

// Converts one CRC ARTCC (ARTCCs/<id>.json and its GeoJSON video maps) into a vatSys profile folder.
// `artcc` is an ARTCC id (looked up in %LOCALAPPDATA%/CRC/ARTCCs) or the path to its JSON file;
// `videoMaps` is CRC's VideoMaps folder or the ARTCC's own map folder.
// CRC has no airspace volumes, so the profile has sectors and displays but no Volumes.
VatsysResult crcToVatsys(const QString &artcc, const QString &videoMaps, const QString &templateProfile,
                         const QString &destination, const CrcVatsysOptions &options = {});

QString defaultCrcRoot();                               // %LOCALAPPDATA%/CRC
QStringList crcArtccIds(const QString &crcRoot);        // ids with an ARTCCs/<id>.json
QString crcArtccFile(const QString &artcc);             // id or file -> ARTCC JSON path (throws when missing)

} // namespace scopebridge

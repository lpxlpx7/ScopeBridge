// Copyright (C) 2026 ScopeBridge contributors.
// SPDX-License-Identifier: GPL-3.0-only

#pragma once

#include <QStringList>

namespace scopebridge {

struct VatsysOptions {
    bool copyPlugins = true;    // the template's Plugins folder is copied unchanged
    bool freetext = true;       // .ese [FREETEXT] as label maps
    bool procedures = true;     // .sct [SID]/[STAR] diagrams as maps
};

struct VatsysResult {
    QString profile;
    QStringList summary, warnings;
};

// Converts one EuroScope FIR package (.sct + .ese) into a vatSys profile folder.
// System files that EuroScope has no equivalent for (colours, labels, strips,
// performance, ATIS, CPDLC ...) come unchanged from the template profile.
VatsysResult esToVatsys(const QString &sectorPath, const QString &extensionPath, const QString &templateProfile,
                        const QString &destination, const VatsysOptions &options = {});

// The usual vatSys profiles folder (Documents/vatSys Files/Profiles).
QString defaultVatsysProfiles();
// A profile in `profilesDir` whose Profile.xml Name (or folder name) starts with `fir`.
QString findVatsysTemplate(const QString &profilesDir, const QString &fir);

} // namespace scopebridge

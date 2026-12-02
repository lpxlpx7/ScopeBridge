// Copyright (C) 2026 ScopeBridge contributors.
// SPDX-License-Identifier: GPL-3.0-only

#pragma once

#include <QJsonArray>
#include <QJsonObject>

namespace scopebridge {

struct Map;

void buildMapLayers(const Map &map, QJsonArray &world, QJsonObject &colors, QJsonObject &styles);

} // namespace scopebridge

// Copyright (C) 2026 ScopeBridge contributors.
// SPDX-License-Identifier: GPL-3.0-only

#pragma once

#include <QString>
class QCheckBox;
class QFormLayout;
class QLineEdit;

namespace scopebridge {

QLineEdit *addPathField(const QString &key, const QString &caption, const QString &initial, bool directory,
                        QFormLayout *target, const QString &filter = {}, const QString &placeholder = {});
QCheckBox *savedBox(const QString &key, const QString &text, bool initial);
QFormLayout *makeForm();

} // namespace scopebridge

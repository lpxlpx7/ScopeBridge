// Copyright (C) 2026 ScopeBridge contributors.
// SPDX-License-Identifier: GPL-3.0-only

#pragma once

#include <QString>
class QLabel;
class QFrame;
class QWidget;
class QVBoxLayout;
class QScrollArea;
class QPushButton;

namespace scopebridge {

struct BusyCursor {
    BusyCursor();
    ~BusyCursor();
};

void setStatus(QLabel *label, const QString &text, const char *state = "");
QLabel *sectionTitle(const QString &text);
QLabel *secondary(const QString &text);
QFrame *group(QVBoxLayout *&inner);
QScrollArea *scrollPage(QWidget *content);
void actionBar(QWidget *page, QLabel *statusLabel, QPushButton *primary);

} // namespace scopebridge

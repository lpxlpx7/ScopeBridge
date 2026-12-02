// Copyright (C) 2026 ScopeBridge contributors.
// SPDX-License-Identifier: GPL-3.0-only

#include "pagewidgets.h"

#include <QApplication>
#include <QBoxLayout>
#include <QFrame>
#include <QLabel>
#include <QPushButton>
#include <QScrollArea>
#include <QStyle>

namespace scopebridge {

BusyCursor::BusyCursor() { QApplication::setOverrideCursor(Qt::WaitCursor); }

BusyCursor::~BusyCursor() { QApplication::restoreOverrideCursor(); }

void setStatus(QLabel *label, const QString &text, const char *state) {
    label->setText(text);
    label->setProperty("state", QString::fromLatin1(state));
    label->style()->unpolish(label); label->style()->polish(label);
}

QLabel *sectionTitle(const QString &text) {
    auto *label = new QLabel(text); label->setObjectName("section");
    return label;
}

QLabel *secondary(const QString &text) {
    auto *label = new QLabel(text); label->setObjectName("secondary"); label->setWordWrap(true);
    return label;
}

QFrame *group(QVBoxLayout *&inner) {
    auto *frame = new QFrame; frame->setObjectName("group");
    inner = new QVBoxLayout(frame); inner->setContentsMargins(16, 12, 16, 14); inner->setSpacing(8);
    return frame;
}

QScrollArea *scrollPage(QWidget *content) {
    auto *scroll = new QScrollArea;
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll->setStyleSheet("QScrollArea { background: transparent; }");
    scroll->viewport()->setAutoFillBackground(false);
    content->setAutoFillBackground(false);
    scroll->setWidget(content);
    return scroll;
}

void actionBar(QWidget *page, QLabel *statusLabel, QPushButton *primary) {
    auto *bar = new QHBoxLayout; bar->setSpacing(12);
    bar->addWidget(statusLabel, 1); bar->addWidget(primary);
    primary->setMinimumHeight(26); primary->setMinimumWidth(140);
    auto *outer = qobject_cast<QVBoxLayout *>(page->layout());
    outer->addLayout(bar);
}

} // namespace scopebridge

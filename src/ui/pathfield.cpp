// Copyright (C) 2026 ScopeBridge contributors.
// SPDX-License-Identifier: GPL-3.0-only

#include "pathfield.h"

#include <QApplication>
#include <QCheckBox>
#include <QDir>
#include <QFileDialog>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLineEdit>
#include <QPushButton>
#include <QSettings>

namespace scopebridge {

QLineEdit *addPathField(const QString &key, const QString &caption, const QString &initial, bool directory,
                        QFormLayout *target, const QString &filter, const QString &placeholder) {
    auto *edit = new QLineEdit(QSettings().value("paths/" + key, initial).toString());
    edit->setPlaceholderText(placeholder);
    edit->setClearButtonEnabled(true);
    auto *row = new QWidget; auto *h = new QHBoxLayout(row);
    h->setContentsMargins(0, 0, 0, 0); h->setSpacing(8); h->addWidget(edit, 1);
    auto *browse = new QPushButton("Choose…"); h->addWidget(browse);
    target->addRow(caption, row);
    QObject::connect(browse, &QPushButton::clicked, edit, [=] {
        const QString path = directory ? QFileDialog::getExistingDirectory(edit->window(), caption, edit->text())
            : QFileDialog::getOpenFileName(edit->window(), caption, edit->text(), filter);
        if (!path.isEmpty()) edit->setText(QDir::toNativeSeparators(path));
    });
    QObject::connect(qApp, &QCoreApplication::aboutToQuit, edit, [key, edit] {
        QSettings().setValue("paths/" + key, edit->text().trimmed());
    });
    return edit;
}

QCheckBox *savedBox(const QString &key, const QString &text, bool initial) {
    auto *box = new QCheckBox(text);
    box->setChecked(QSettings().value("options/" + key, initial).toBool());
    QObject::connect(qApp, &QCoreApplication::aboutToQuit, box, [key, box] {
        QSettings().setValue("options/" + key, box->isChecked());
    });
    return box;
}

QFormLayout *makeForm() {
    auto *f = new QFormLayout;
    f->setLabelAlignment(Qt::AlignRight | Qt::AlignVCenter);
    f->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    f->setRowWrapPolicy(QFormLayout::DontWrapRows);
    f->setHorizontalSpacing(10); f->setVerticalSpacing(6);
    return f;
}

} // namespace scopebridge

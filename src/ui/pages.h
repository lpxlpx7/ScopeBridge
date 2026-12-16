// Copyright (C) 2026 ScopeBridge contributors.
// SPDX-License-Identifier: GPL-3.0-only

#pragma once

#include <QWidget>

class QCheckBox;
class QFont;
class QLabel;
class QLineEdit;
class QListWidget;
class QPlainTextEdit;
class QPushButton;
class QTableWidget;

namespace scopebridge {

struct Profile;

class CrcPage : public QWidget {
public:
    explicit CrcPage(const QFont &logFont);
    void focusSearch();

private:
    void connectActions();
    Profile preview();
    void resetProfiles(const QString &message);
    void loadSectors();
    void filterProfiles(const QString &query);

    QLineEdit *profiles, *maps, *sectorDirectory, *xplane, *output, *profileSearch;
    QCheckBox *importFixes, *importNavaids, *importAirways, *importProcedures, *areaOnly;
    QListWidget *profileList, *sectorList;
    QLabel *profileCount, *mapSummary, *status;
    QPushButton *scan, *clearSector, *refresh, *generate;
    QTableWidget *table;
    QPlainTextEdit *log;
};

QWidget *createVrcPage(const QFont &logFont);
QWidget *createVatsysPage(const QFont &logFont);
QWidget *createCrcVatsysPage(const QFont &logFont);

} // namespace scopebridge

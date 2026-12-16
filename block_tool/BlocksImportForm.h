//
// 2026, ООО «ЭНТРО».  ENTRO LLC
//
// Автор: Козлов Д.Б.  Author: Kozlov.D.B.
// e-mail: littlejah@gmail.com
//
// Описание модуля:
// Диалог ENTROTOOLS_BLOCKS_IMPORT.
// Переключатель «Из модели» / «Из файла» выбирает, откуда читать определение.
// В файле может быть несколько именованных блоков: их имена попадают в комбо.
// «Таблица импорта» показывает сырой CSV, заголовки
// переназначаются тем же меню, что у экспорта. «Превью» — полная схема блока:
// незаданный атрибут синий и при вставке не перезаписывается.
// Импорт создаёт вставки, только если назначены хотя бы две координаты X, Y, Z.
//
// Module description:
// ENTROTOOLS_BLOCKS_IMPORT dialog: DWG or drawing block, CSV map and preview.
//

#pragma once
#ifndef BLOCKS_IMPORT_FORM_H
#define BLOCKS_IMPORT_FORM_H

#include "stdafx.h"
#include "block_csv.h"
#include "ui_BlocksImportForm.h"

#include <QDialog>

class QStandardItemModel;

class BlocksImportForm : public QDialog
{
    Q_OBJECT

public:
    explicit BlocksImportForm(const QString& preferredName, QWidget* parent = nullptr);
    ~BlocksImportForm();

public slots:
    void BlockNameChanged(int index);
    void SourceChanged(void);
    void DynPropsToggled(bool checked);
    void DelimiterChanged(void);
    void EncodingChanged(void);
    void CustomSeparatorEdited(void);
    void BrowseDwgClicked(void);
    void ClearDwgClicked(void);
    void BrowseCsvClicked(void);
    void MapHeaderMenu(const QPoint& pos);
    void ImportClicked(void);
    void CloseClicked(void);

private:
    void FillBlocks(const QString& preferredName);
    void FillBlockCombo(const QStringList& names, const QString& preferredName);
    void UpdateSourceUi(void);
    bool FromFile(void) const;
    void ApplyFormat(void);
    void ReloadSchema(void);
    void ReloadCsv(void);
    void RebuildRows(void);
    void FillMap(void);
    void FillPreview(void);
    QString SourceBlockName(void) const;

    Ui::BlocksImportFormClass ui;

    QStandardItemModel* m_mapModel;
    QStandardItemModel* m_previewModel;
    QVector<BlockCsvField> m_fields;
    QVector<QStringList> m_csvRows;
    QVector<BlockCsvImportRow> m_importRows;
    BlockCsvColumnMap m_map;
    QString m_separator;
    QString m_dwgPath;
    bool m_cp1251;
};

#endif

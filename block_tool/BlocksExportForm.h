//
// 2026, ООО «ЭНТРО».  ENTRO LLC
//
// Автор: Козлов Д.Б.  Author: Kozlov.D.B.
// e-mail: littlejah@gmail.com
//
// Описание модуля:
// Диалог ENTROTOOLS_BLOCKS_EXPORT.
// Сверху — блок чертежа, флажок динамических свойств, разделитель и кодировка.
// «Таблица экспорта» — заголовки колонок CSV; правый щелчок переназначает поле,
// «Убрать» выключает колонку, «Сброс колонок» возвращает порядок схемы.
// «Превью» — строки, которые уйдут в файл, только по включённым колонкам.
//
// Module description:
// ENTROTOOLS_BLOCKS_EXPORT dialog: column map and CSV preview.
//

#pragma once
#ifndef BLOCKS_EXPORT_FORM_H
#define BLOCKS_EXPORT_FORM_H

#include "stdafx.h"
#include "block_csv.h"
#include "ui_BlocksExportForm.h"

#include <QDialog>

class QStandardItemModel;

class BlocksExportForm : public QDialog
{
    Q_OBJECT

public:
    explicit BlocksExportForm(const QString& preferredName, QWidget* parent = nullptr);
    ~BlocksExportForm();

public slots:
    void BlockNameChanged(int index);
    void DynPropsToggled(bool checked);
    void DelimiterChanged(void);
    void CustomSeparatorEdited(void);
    void MapHeaderMenu(const QPoint& pos);
    void ExportClicked(void);
    void CloseClicked(void);

private:
    void FillBlocks(const QString& preferredName);
    void Reload(void);
    void ApplyFormat(void);
    void FillMap(void);
    void FillPreview(void);

    Ui::BlocksExportFormClass ui;

    QStandardItemModel* m_mapModel;
    QStandardItemModel* m_previewModel;
    QVector<BlockCsvField> m_fields;
    QVector<BlockCsvInstance> m_instances;
    BlockCsvColumnMap m_map;
    QString m_separator;
    bool m_cp1251;
};

#endif

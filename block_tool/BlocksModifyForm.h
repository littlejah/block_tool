//
// 2025, ООО «ЭНТРО».  ENTRO LLC
//
// Автор: Козлов Д.Б.  Author: Kozlov.D.B.
// e-mail: littlejah@gmail.com
//
// Описание модуля:
// Форма команды ENTRO_BLOCKS_MODIFY: выбор имени блока из выборки и массовое
// изменение параметров вставки, атрибутов и динамических свойств.
//
// Module description:
// ENTRO_BLOCKS_MODIFY form: block name selection and bulk edit of reference
// parameters, attributes and dynamic properties.
//
// Данное программное обеспечение защищено в соответствии с законодательством
// Российской Федерации об интеллектуальной собственности и международными
// правовыми актами.
//
// Используя данное программное обеспечение,  его документацию и
// сопроводительные материалы вы соглашаетесь с условиями использования,
// указанными выше.
//

#pragma once
#ifndef BLOCKS_MODIFY_FORM_H
#define BLOCKS_MODIFY_FORM_H

#include "stdafx.h"
#include "blocks_modify_cmd.h"
#include "ui_BlocksModifyForm.h"

#include <QDialog>
#include <QStyledItemDelegate>

class QStandardItemModel;
class QTableView;

// Делегат колонки «Операция»: список операций зависит от типа поля строки.
class BlockModifyOpDelegate : public QStyledItemDelegate
{
    Q_OBJECT

public:
    explicit BlockModifyOpDelegate(QObject* parent = nullptr);

    QWidget* createEditor(QWidget* parent, const QStyleOptionViewItem& option, const QModelIndex& index) const override;
    void setEditorData(QWidget* editor, const QModelIndex& index) const override;
    void setModelData(QWidget* editor, QAbstractItemModel* model, const QModelIndex& index) const override;
    void updateEditorGeometry(QWidget* editor, const QStyleOptionViewItem& option, const QModelIndex& index) const override;
};

// Делегат колонки «Дельта»: для свойства с фиксированным списком — выбор варианта.
class BlockModifyDeltaDelegate : public QStyledItemDelegate
{
    Q_OBJECT

public:
    explicit BlockModifyDeltaDelegate(QObject* parent = nullptr);

    QWidget* createEditor(QWidget* parent, const QStyleOptionViewItem& option, const QModelIndex& index) const override;
    void setEditorData(QWidget* editor, const QModelIndex& index) const override;
    void setModelData(QWidget* editor, QAbstractItemModel* model, const QModelIndex& index) const override;
    void updateEditorGeometry(QWidget* editor, const QStyleOptionViewItem& option, const QModelIndex& index) const override;
};

// Форма массового изменения вставок блоков.
class BlocksModifyForm : public QDialog
{
    Q_OBJECT

public:
    explicit BlocksModifyForm(QWidget* parent = nullptr);
    ~BlocksModifyForm();

    // Данные по всем именам блоков из выборки (без анонимных).
    void SetGroups(const QVector<BlockModifyGroup>& groups, int anonymousSkipped);

public slots:
    void BlockNameChanged(int index);
    void TableDataChanged(const QModelIndex& topLeft, const QModelIndex& bottomRight);
    void ApplyClicked(void);
    void CloseClicked(void);

private:
    // Заголовки колонок всех таблиц.
    static QStringList Headers(void);

    // Текущая группа (по выбору в комбо).
    BlockModifyGroup* CurrentGroup(void);

    // Наполнение таблицы и чтение операций/дельт обратно.
    void FillTable(QTableView* view, QStandardItemModel* model, QVector<BlockModifyField>& fields);
    bool ReadTable(QStandardItemModel* model, QVector<BlockModifyField>& fields);

    void FillCurrentGroup(void);
    void UpdateInfoLabel(void);

    Ui::BlocksModifyFormClass ui;

    QVector<BlockModifyGroup> m_groups;
    QStandardItemModel* m_refParamsModel;
    QStandardItemModel* m_attributesModel;
    QStandardItemModel* m_dynPropsModel;
    int m_anonymousSkipped;
};

#endif // BLOCKS_MODIFY_FORM_H

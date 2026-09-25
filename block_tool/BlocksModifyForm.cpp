#include "stdafx.h"
#include "BlocksModifyForm.h"

#include <QComboBox>
#include <QHeaderView>
#include <QTableView>

// ---------------------------------------------------------------------------
// Вспомогательные функции формы
// ---------------------------------------------------------------------------
// Дельта редактируется у числового поля с операцией над значением,
// у булева поля и у списка фиксированных значений с операцией «Установить».
static bool block_modify_delta_editable(const BlockModifyField& field)
{
    if (field.readOnly)
        return false;

    if (field.kind == BlockModifyKindNumeric)
        return (field.op == BlockModifyOpAdd) || (field.op == BlockModifyOpSub) || (field.op == BlockModifyOpSet);

    if (field.kind == BlockModifyKindBoolean || field.kind == BlockModifyKindList)
        return field.op == BlockModifyOpSet;

    return false;
}

// Операция задаёт дельту (а не «не менять» и не инверсию).
static bool block_modify_op_needs_delta(int op)
{
    return (op == BlockModifyOpAdd) || (op == BlockModifyOpSub) || (op == BlockModifyOpSet);
}

// ---------------------------------------------------------------------------
// Делегат колонки «Операция»
// ---------------------------------------------------------------------------
BlockModifyOpDelegate::BlockModifyOpDelegate(QObject* parent)
    : QStyledItemDelegate(parent)
{
}

QWidget* BlockModifyOpDelegate::createEditor(QWidget* parent, const QStyleOptionViewItem& option,
                                             const QModelIndex& index) const
{
    Q_UNUSED(option);

    QComboBox* combo = new QComboBox(parent);
    const int mask = index.data(kBlockModifyAllowedOpsRole).toInt();

    for (int op = BlockModifyOpNone; op <= BlockModifyOpInvert; ++op)
    {
        if ((mask & (1 << op)) == 0)
            continue;

        combo->addItem(block_modify_op_text(op), op);
    }

    return combo;
}

void BlockModifyOpDelegate::setEditorData(QWidget* editor, const QModelIndex& index) const
{
    QComboBox* combo = qobject_cast<QComboBox*>(editor);
    if (combo == NULL)
        return;

    const int op = index.data(kBlockModifyOpRole).toInt();
    const int position = combo->findData(op);
    combo->setCurrentIndex(position >= 0 ? position : 0);
}

void BlockModifyOpDelegate::setModelData(QWidget* editor, QAbstractItemModel* model, const QModelIndex& index) const
{
    QComboBox* combo = qobject_cast<QComboBox*>(editor);
    if (combo == NULL)
        return;

    const int op = combo->currentData().toInt();
    model->setData(index, block_modify_op_text(op), Qt::DisplayRole);
    model->setData(index, op, kBlockModifyOpRole);
}

void BlockModifyOpDelegate::updateEditorGeometry(QWidget* editor, const QStyleOptionViewItem& option,
                                                 const QModelIndex& index) const
{
    Q_UNUSED(index);

    if (editor != NULL)
        editor->setGeometry(option.rect);
}

// ---------------------------------------------------------------------------
// Делегат колонки «Дельта»
// ---------------------------------------------------------------------------
BlockModifyDeltaDelegate::BlockModifyDeltaDelegate(QObject* parent)
    : QStyledItemDelegate(parent)
{
}

QWidget* BlockModifyDeltaDelegate::createEditor(QWidget* parent, const QStyleOptionViewItem& option,
                                                const QModelIndex& index) const
{
    const QStringList variants = index.data(kBlockModifyVariantsRole).toStringList();
    if (variants.isEmpty())
        return QStyledItemDelegate::createEditor(parent, option, index);

    QComboBox* combo = new QComboBox(parent);
    combo->addItems(variants);
    return combo;
}

void BlockModifyDeltaDelegate::setEditorData(QWidget* editor, const QModelIndex& index) const
{
    QComboBox* combo = qobject_cast<QComboBox*>(editor);
    if (combo == NULL)
    {
        QStyledItemDelegate::setEditorData(editor, index);
        return;
    }

    const int position = combo->findText(index.data(Qt::DisplayRole).toString());
    combo->setCurrentIndex(position);
}

void BlockModifyDeltaDelegate::setModelData(QWidget* editor, QAbstractItemModel* model, const QModelIndex& index) const
{
    QComboBox* combo = qobject_cast<QComboBox*>(editor);
    if (combo == NULL)
    {
        QStyledItemDelegate::setModelData(editor, model, index);
        return;
    }

    if (combo->currentIndex() >= 0)
        model->setData(index, combo->currentText(), Qt::DisplayRole);
}

void BlockModifyDeltaDelegate::updateEditorGeometry(QWidget* editor, const QStyleOptionViewItem& option,
                                                    const QModelIndex& index) const
{
    Q_UNUSED(index);

    if (editor != NULL)
        editor->setGeometry(option.rect);
}

// ---------------------------------------------------------------------------
// Форма
// ---------------------------------------------------------------------------
BlocksModifyForm::BlocksModifyForm(QWidget* parent)
    : QDialog(parent)
    , m_refParamsModel(NULL)
    , m_attributesModel(NULL)
    , m_dynPropsModel(NULL)
    , m_anonymousSkipped(0)
{
    ui.setupUi(this);

    m_refParamsModel = new QStandardItemModel(this);
    m_attributesModel = new QStandardItemModel(this);
    m_dynPropsModel = new QStandardItemModel(this);

    QTableView* views[3] = { ui.RefParamsView, ui.AttributesView, ui.DynPropsView };
    QStandardItemModel* models[3] = { m_refParamsModel, m_attributesModel, m_dynPropsModel };

    for (int i = 0; i < 3; ++i)
    {
        QTableView* view = views[i];
        QStandardItemModel* model = models[i];

        model->setColumnCount(4);
        model->setHorizontalHeaderLabels(Headers());

        view->setModel(model);
        view->setItemDelegateForColumn(2, new BlockModifyOpDelegate(view));
        view->setItemDelegateForColumn(3, new BlockModifyDeltaDelegate(view));
        view->setSelectionBehavior(QAbstractItemView::SelectRows);
        view->setSelectionMode(QAbstractItemView::SingleSelection);
        view->verticalHeader()->setVisible(false);
        // Ширина колонок — как в остальных таблицах проекта, высота строк — по содержимому.
        view->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
        view->horizontalHeader()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
        view->horizontalHeader()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
        view->horizontalHeader()->setSectionResizeMode(3, QHeaderView::ResizeToContents);
        view->verticalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    }

    connect(ui.BlockNameCombo, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, &BlocksModifyForm::BlockNameChanged);
    connect(ui.ApplyBtn, &QPushButton::clicked, this, &BlocksModifyForm::ApplyClicked);
    connect(ui.CloseBtn, &QPushButton::clicked, this, &BlocksModifyForm::CloseClicked);

    connect(m_refParamsModel, &QStandardItemModel::dataChanged, this, &BlocksModifyForm::TableDataChanged);
    connect(m_attributesModel, &QStandardItemModel::dataChanged, this, &BlocksModifyForm::TableDataChanged);
    connect(m_dynPropsModel, &QStandardItemModel::dataChanged, this, &BlocksModifyForm::TableDataChanged);
}

BlocksModifyForm::~BlocksModifyForm()
{
}

QStringList BlocksModifyForm::Headers(void)
{
    QStringList headers;
    headers << QString::fromStdWString(L"Имя")
            << QString::fromStdWString(L"Значение")
            << QString::fromStdWString(L"Операция")
            << QString::fromStdWString(L"Дельта");
    return headers;
}

void BlocksModifyForm::SetGroups(const QVector<BlockModifyGroup>& groups, int anonymousSkipped)
{
    m_groups = groups;
    m_anonymousSkipped = anonymousSkipped;

    ui.BlockNameCombo->blockSignals(true);
    ui.BlockNameCombo->clear();
    for (int i = 0; i < m_groups.length(); ++i)
        ui.BlockNameCombo->addItem(m_groups.at(i).name, i);
    ui.BlockNameCombo->blockSignals(false);

    if (m_groups.length() > 0)
        ui.BlockNameCombo->setCurrentIndex(0);

    FillCurrentGroup();
}

BlockModifyGroup* BlocksModifyForm::CurrentGroup(void)
{
    const int index = ui.BlockNameCombo->currentIndex();
    if (index < 0 || index >= m_groups.length())
        return NULL;

    return &m_groups[index];
}

void BlocksModifyForm::BlockNameChanged(int index)
{
    Q_UNUSED(index);
    FillCurrentGroup();
}

void BlocksModifyForm::FillCurrentGroup(void)
{
    BlockModifyGroup* group = CurrentGroup();
    if (group == NULL)
        return;

    FillTable(ui.RefParamsView, m_refParamsModel, group->refParams);
    FillTable(ui.AttributesView, m_attributesModel, group->attributes);
    FillTable(ui.DynPropsView, m_dynPropsModel, group->dynProperties);

    UpdateInfoLabel();
}

void BlocksModifyForm::UpdateInfoLabel(void)
{
    BlockModifyGroup* group = CurrentGroup();

    QString text;
    if (group != NULL)
        text = QString::fromStdWString(L"Вставок выбрано: %1").arg(group->refs.length());

    if (m_anonymousSkipped > 0)
    {
        text += QString::fromStdWString(L"; анонимных блоков пропущено: %1")
                    .arg(m_anonymousSkipped);
    }

    ui.InfoLabel->setText(text);
}

void BlocksModifyForm::FillTable(QTableView* view, QStandardItemModel* model, QVector<BlockModifyField>& fields)
{
    model->clear();
    model->setColumnCount(4);
    model->setHorizontalHeaderLabels(Headers());

    for (int i = 0; i < fields.length(); ++i)
    {
        const BlockModifyField& field = fields.at(i);
        const int mask = block_modify_ops_mask(field.kind);

        QString caption = field.name;
        if (field.angular)
            caption += QString::fromStdWString(L", °");

        QStandardItem* nameItem = new QStandardItem(caption);
        nameItem->setEditable(false);

        QStandardItem* valueItem = new QStandardItem(field.valueText);
        valueItem->setEditable(false);

        QStandardItem* opItem = new QStandardItem(block_modify_op_text(field.op));
        opItem->setEditable(!field.readOnly && (mask != (1 << BlockModifyOpNone)));
        opItem->setData(field.op, kBlockModifyOpRole);
        opItem->setData(mask, kBlockModifyAllowedOpsRole);
        opItem->setData(field.kind, kBlockModifyKindRole);

        if (field.readOnly)
        {
            opItem->setForeground(QBrush(Qt::gray));
            valueItem->setForeground(QBrush(Qt::gray));
        }

        QStandardItem* deltaItem = new QStandardItem();
        deltaItem->setData(field.variants, kBlockModifyVariantsRole);
        deltaItem->setEditable(block_modify_delta_editable(field));
        if (deltaItem->isEditable() && field.variants.isEmpty())
            deltaItem->setText(block_modify_number_text(field.delta));
        else if (deltaItem->isEditable())
            deltaItem->setText(field.setText);

        QList<QStandardItem*> row;
        row << nameItem << valueItem << opItem << deltaItem;
        model->appendRow(row);
    }

    // После наполнения подгоняем высоту строк под содержимое.
    view->resizeRowsToContents();
}

bool BlocksModifyForm::ReadTable(QStandardItemModel* model, QVector<BlockModifyField>& fields)
{
    for (int row = 0; row < fields.length() && row < model->rowCount(); ++row)
    {
        BlockModifyField& field = fields[row];

        QStandardItem* opItem = model->item(row, 2);
        QStandardItem* deltaItem = model->item(row, 3);

        field.op = (opItem != NULL) ? opItem->data(kBlockModifyOpRole).toInt() : BlockModifyOpNone;
        field.delta = 0.0;
        field.setText.clear();

        if (field.op == BlockModifyOpNone)
            continue;

        const QString text = (deltaItem != NULL) ? deltaItem->text().trimmed() : QString();

        if (!block_modify_op_needs_delta(field.op))
            continue;

        if (!field.variants.isEmpty())
        {
            if (text.isEmpty())
            {
                QMessageBox::warning(this, QString::fromStdWString(L"Массовое изменение блоков"),
                                     QString::fromStdWString(L"Поле «%1»: не задано значение.")
                                         .arg(field.name));
                return false;
            }

            bool found = false;
            for (int v = 0; v < field.variants.length(); ++v)
            {
                if (QString::compare(field.variants.at(v), text, Qt::CaseInsensitive) == 0)
                {
                    field.setText = field.variants.at(v);
                    found = true;
                    break;
                }
            }

            if (!found)
            {
                QMessageBox::warning(this, QString::fromStdWString(L"Массовое изменение блоков"),
                                     QString::fromStdWString(L"Поле «%1»: значения «%2» нет в списке допустимых.")
                                         .arg(field.name).arg(text));
                return false;
            }

            continue;
        }

        if (text.isEmpty())
        {
            QMessageBox::warning(this, QString::fromStdWString(L"Массовое изменение блоков"),
                                 QString::fromStdWString(L"Поле «%1»: не задано значение.")
                                     .arg(field.name));
            return false;
        }

        double value = 0.0;
        if (!block_modify_parse_number(text, value))
        {
            QMessageBox::warning(this, QString::fromStdWString(L"Массовое изменение блоков"),
                                 QString::fromStdWString(L"Поле «%1»: значение «%2» не является числом.")
                                     .arg(field.name).arg(text));
            return false;
        }

        field.delta = value;
    }

    return true;
}

void BlocksModifyForm::TableDataChanged(const QModelIndex& topLeft, const QModelIndex& bottomRight)
{
    // Реагируем только на изменения колонки «Операция» (2).
    if (topLeft.column() > 2 || bottomRight.column() < 2)
        return;

    QStandardItemModel* model = qobject_cast<QStandardItemModel*>(sender());
    if (model == NULL)
        return;

    for (int row = topLeft.row(); row <= bottomRight.row(); ++row)
    {
        QStandardItem* opItem = model->item(row, 2);
        QStandardItem* deltaItem = model->item(row, 3);
        if (opItem == NULL || deltaItem == NULL)
            continue;

        const int op = opItem->data(kBlockModifyOpRole).toInt();
        const int kind = opItem->data(kBlockModifyKindRole).toInt();

        BlockModifyField field;
        field.op = op;
        field.kind = kind;
        field.readOnly = !opItem->isEditable();

        const bool editable = block_modify_delta_editable(field);
        deltaItem->setEditable(editable);
        if (!editable)
            deltaItem->setText(QString());
    }
}

void BlocksModifyForm::ApplyClicked(void)
{
    BlockModifyGroup* group = CurrentGroup();
    if (group == NULL)
        return;

    if (!ReadTable(m_refParamsModel, group->refParams)
        || !ReadTable(m_attributesModel, group->attributes)
        || !ReadTable(m_dynPropsModel, group->dynProperties))
    {
        return;
    }

    bool hasOperation = false;
    for (int i = 0; i < group->refParams.length() && !hasOperation; ++i)
        hasOperation = (group->refParams.at(i).op != BlockModifyOpNone);
    for (int i = 0; i < group->attributes.length() && !hasOperation; ++i)
        hasOperation = (group->attributes.at(i).op != BlockModifyOpNone);
    for (int i = 0; i < group->dynProperties.length() && !hasOperation; ++i)
        hasOperation = (group->dynProperties.at(i).op != BlockModifyOpNone);

    if (!hasOperation)
    {
        QMessageBox::information(this, QString::fromStdWString(L"Массовое изменение блоков"),
                                 QString::fromStdWString(L"Не выбрана ни одна операция."));
        return;
    }

    int fieldsChanged = 0;
    int skipped = 0;
    const int refsChanged = block_modify_apply_group(*group, fieldsChanged, skipped);

    FillCurrentGroup();

    acutPrintf(L"\nENTRO_BLOCKS_MODIFY: вставок изменено %d, полей изменено %d, полей пропущено %d\n",
               refsChanged, fieldsChanged, skipped);

    // Изменение динамических свойств требует обновления изображения.
    if (acDocManager != NULL && acDocManager->curDocument() != NULL)
        acDocManager->sendStringToExecute(acDocManager->curDocument(), L"_regen\n", false, true);
}

void BlocksModifyForm::CloseClicked(void)
{
    accept();
}

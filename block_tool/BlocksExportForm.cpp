#include "stdafx.h"
#include "BlocksExportForm.h"

#include "acutads.h"

#include <QFileDialog>
#include <QHeaderView>
#include <QStandardItemModel>

namespace
{
    // Общие настройки таблицы: без правки ячеек, заголовки по содержимому.
    // Меню колонок вешается отдельно и только на таблицу назначения, не на превью.
    void block_csv_prepare_view(QTableView* view, QStandardItemModel* model)
    {
        view->setModel(model);
        view->setEditTriggers(QAbstractItemView::NoEditTriggers);
        view->setSelectionBehavior(QAbstractItemView::SelectRows);
        view->setSelectionMode(QAbstractItemView::SingleSelection);
        view->verticalHeader()->setVisible(false);
        view->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
        view->horizontalHeader()->setStretchLastSection(false);
    }

    QStandardItem* block_csv_text_item(const QString& text)
    {
        QStandardItem* item = new QStandardItem(text);
        item->setEditable(false);
        return item;
    }
}

BlocksExportForm::BlocksExportForm(const QString& preferredName, QWidget* parent)
    : QDialog(parent)
    , m_mapModel(NULL)
    , m_previewModel(NULL)
    , m_separator(QLatin1String(";"))
    , m_cp1251(false)
{
    ui.setupUi(this);

    m_mapModel = new QStandardItemModel(this);
    m_previewModel = new QStandardItemModel(this);
    block_csv_prepare_view(ui.MapView, m_mapModel);
    block_csv_prepare_view(ui.PreviewView, m_previewModel);
    ui.MapView->horizontalHeader()->setContextMenuPolicy(Qt::CustomContextMenu);
    ui.MapView->setMinimumHeight(72);
    ui.PreviewView->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);

    ui.ExportBtn->setAutoDefault(false);
    ui.CloseBtn->setAutoDefault(false);

    connect(ui.BlockNameCombo, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, &BlocksExportForm::BlockNameChanged);
    connect(ui.DynPropsCheck, &QCheckBox::toggled, this, &BlocksExportForm::DynPropsToggled);
    connect(ui.SeparatorSemi, &QRadioButton::clicked, this, &BlocksExportForm::DelimiterChanged);
    connect(ui.SeparatorComma, &QRadioButton::clicked, this, &BlocksExportForm::DelimiterChanged);
    connect(ui.SeparatorTab, &QRadioButton::clicked, this, &BlocksExportForm::DelimiterChanged);
    connect(ui.SeparatorSpace, &QRadioButton::clicked, this, &BlocksExportForm::DelimiterChanged);
    connect(ui.SeparatorCustom, &QRadioButton::clicked, this, &BlocksExportForm::DelimiterChanged);
    connect(ui.CustomSepValue, &QLineEdit::editingFinished, this, &BlocksExportForm::CustomSeparatorEdited);
    connect(ui.MapView->horizontalHeader(), &QHeaderView::customContextMenuRequested,
            this, &BlocksExportForm::MapHeaderMenu);
    connect(ui.ExportBtn, &QPushButton::clicked, this, &BlocksExportForm::ExportClicked);
    connect(ui.CloseBtn, &QPushButton::clicked, this, &BlocksExportForm::CloseClicked);

    ApplyFormat();
    FillBlocks(preferredName);
    Reload();
}

BlocksExportForm::~BlocksExportForm()
{
}

// Список блоков чертежа. preferredName — эффективное имя предвыделения;
// сравнение без регистра, потому что getAt в базе тоже не различает регистр.
void BlocksExportForm::FillBlocks(const QString& preferredName)
{
    ui.BlockNameCombo->blockSignals(true);
    ui.BlockNameCombo->clear();

    const QStringList names = block_csv_block_names();
    ui.BlockNameCombo->addItems(names);

    int index = -1;
    for (int i = 0; i < names.size(); ++i)
    {
        if (QString::compare(names.at(i), preferredName, Qt::CaseInsensitive) == 0)
        {
            index = i;
            break;
        }
    }
    if (index < 0 && !names.isEmpty())
        index = 0;

    ui.BlockNameCombo->setCurrentIndex(index);
    ui.BlockNameCombo->blockSignals(false);
}

// Разделитель и кодировка читаются с переключателей. Пустое пользовательское
// значение заменяется на «|», иначе разбор строки развалится на символы.
void BlocksExportForm::ApplyFormat()
{
    ui.CustomSepValue->setEnabled(ui.SeparatorCustom->isChecked());
    if (ui.SeparatorComma->isChecked())
        m_separator = QLatin1String(",");
    else if (ui.SeparatorTab->isChecked())
        m_separator = QLatin1String("\t");
    else if (ui.SeparatorSpace->isChecked())
        m_separator = QLatin1String(" ");
    else if (ui.SeparatorCustom->isChecked())
    {
        m_separator = ui.CustomSepValue->text();
        if (m_separator.isEmpty())
            m_separator = QLatin1String("|");
    }
    else
        m_separator = QLatin1String(";");

    m_cp1251 = ui.EncodingCP1251->isChecked();
}

// Смена блока или флажка свойств заново читает модель и сбрасывает колонки
// в порядок схемы. Ручное переназначение при этом теряется: набор полей другой.
void BlocksExportForm::Reload()
{
    m_fields.clear();
    m_instances.clear();

    const QString name = ui.BlockNameCombo->currentText();
    QString error;
    if (!name.isEmpty())
    {
        if (!block_csv_prepare_export(name, ui.DynPropsCheck->isChecked(), m_fields, m_instances, error))
        {
            acutPrintf(L"\nENTROTOOLS_BLOCKS_EXPORT: %s\n", error.toStdWString().c_str());
        }
        else if (m_instances.isEmpty())
        {
            const std::wstring block = name.toStdWString();
            acutPrintf(L"\nENTROTOOLS_BLOCKS_EXPORT: вставок блока \"%s\" в модели нет\n", block.c_str());
        }
    }

    m_map.reset(m_fields.size(), 0);
    FillMap();
    FillPreview();
}

// Таблица экспорта — только заголовки. Тело пустое: данные показывает превью.
// Выключенная колонка остаётся в этой таблице с номером, но в превью и в файл не идёт.
void BlocksExportForm::FillMap()
{
    m_mapModel->clear();
    m_mapModel->setRowCount(0);
    m_mapModel->setColumnCount(m_map.columnCount());
    for (int i = 0; i < m_map.columnCount(); ++i)
        m_mapModel->setHeaderData(i, Qt::Horizontal, block_csv_column_title(m_map, m_fields, i));
}

// Превью — ровно то, что будет записано: назначенные колонки слева направо,
// по строке на каждую вставку модели. Номер строки считается здесь, в блоке его нет.
void BlocksExportForm::FillPreview()
{
    m_previewModel->clear();
    const QVector<int> columns = m_map.assignedFields();
    m_previewModel->setColumnCount(columns.size());
    for (int i = 0; i < columns.size(); ++i)
    {
        const int field = columns.at(i);
        const QString title = (field >= 0 && field < m_fields.size()) ? m_fields.at(field).title : QString::number(i + 1);
        m_previewModel->setHeaderData(i, Qt::Horizontal, title);
    }

    for (int r = 0; r < m_instances.size(); ++r)
    {
        QList<QStandardItem*> row;
        for (int i = 0; i < columns.size(); ++i)
        {
            const int field = columns.at(i);
            QString text;
            if (field >= 0 && field < m_fields.size())
                text = block_csv_instance_text(m_instances.at(r), m_fields.at(field), r + 1);
            row.append(block_csv_text_item(text));
        }
        m_previewModel->appendRow(row);
    }

    bool hasDyn = false;
    for (int i = 0; i < m_fields.size(); ++i)
    {
        if (m_fields.at(i).kind == BlockCsvFieldDynProp)
            hasDyn = true;
    }

    QString info = QString::fromStdWString(L"Вставок в модели: %1").arg(m_instances.size());
    if (ui.DynPropsCheck->isChecked() && !m_fields.isEmpty() && !hasDyn)
        info += QString::fromStdWString(L". Динамические свойства не найдены");
    ui.InfoLabel->setText(info);
}

void BlocksExportForm::BlockNameChanged(int index)
{
    Q_UNUSED(index);
    Reload();
}

void BlocksExportForm::DynPropsToggled(bool checked)
{
    Q_UNUSED(checked);
    Reload();
}

void BlocksExportForm::DelimiterChanged()
{
    ApplyFormat();
}

void BlocksExportForm::CustomSeparatorEdited()
{
    ApplyFormat();
}

// Щелчок по заголовку не перечитывает чертёж: меняется только карта, затем обе таблицы.
void BlocksExportForm::MapHeaderMenu(const QPoint& pos)
{
    if (!block_csv_header_menu(this, ui.MapView->horizontalHeader(), pos, m_map, m_fields))
        return;
    FillMap();
    FillPreview();
}

// Путь спрашивается здесь, а не при открытии команды: пользователь сначала
// настраивает колонки и смотрит превью. Диалог после записи не закрывается.
void BlocksExportForm::ExportClicked()
{
    if (m_instances.isEmpty())
    {
        QMessageBox::information(this, QString::fromStdWString(L"Экспорт блоков"),
                                 QString::fromStdWString(L"В модели нет вставок выбранного блока."));
        return;
    }
    if (m_map.assignedFields().isEmpty())
    {
        QMessageBox::information(this, QString::fromStdWString(L"Экспорт блоков"),
                                 QString::fromStdWString(L"Не назначена ни одна колонка."));
        return;
    }

    QString path = QFileDialog::getSaveFileName(this, QString::fromStdWString(L"Экспорт блоков"),
                                                QString(), QString::fromStdWString(L"CSV (*.csv)"));
    if (path.isEmpty())
        return;
    if (!path.endsWith(QLatin1String(".csv"), Qt::CaseInsensitive))
        path += QLatin1String(".csv");

    QString error;
    if (!block_csv_write_file(path, m_separator, m_cp1251, m_fields, m_map, m_instances, error))
    {
        QMessageBox::warning(this, QString::fromStdWString(L"Экспорт блоков"), error);
        return;
    }

    const std::wstring file = path.toStdWString();
    acutPrintf(L"\nENTROTOOLS_BLOCKS_EXPORT: записано строк %d в \"%s\"\n", m_instances.size(), file.c_str());
    QMessageBox::information(this, QString::fromStdWString(L"Экспорт блоков"),
                             QString::fromStdWString(L"Записано строк: %1").arg(m_instances.size()));
}

void BlocksExportForm::CloseClicked()
{
    accept();
}

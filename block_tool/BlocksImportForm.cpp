#include "stdafx.h"
#include "BlocksImportForm.h"

#include "acutads.h"

#include <QFileDialog>
#include <QHeaderView>
#include <QStandardItemModel>

namespace
{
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

BlocksImportForm::BlocksImportForm(const QString& preferredName, QWidget* parent)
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
    ui.PreviewView->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);

    ui.ImportBtn->setAutoDefault(false);
    ui.CloseBtn->setAutoDefault(false);
    ui.DwgBrowseBtn->setAutoDefault(false);
    ui.DwgClearBtn->setAutoDefault(false);
    ui.CsvBrowseBtn->setAutoDefault(false);

    connect(ui.BlockNameCombo, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, &BlocksImportForm::BlockNameChanged);
    connect(ui.SourceModel, &QRadioButton::clicked, this, &BlocksImportForm::SourceChanged);
    connect(ui.SourceFile, &QRadioButton::clicked, this, &BlocksImportForm::SourceChanged);
    connect(ui.DynPropsCheck, &QCheckBox::toggled, this, &BlocksImportForm::DynPropsToggled);
    connect(ui.SeparatorSemi, &QRadioButton::clicked, this, &BlocksImportForm::DelimiterChanged);
    connect(ui.SeparatorComma, &QRadioButton::clicked, this, &BlocksImportForm::DelimiterChanged);
    connect(ui.SeparatorTab, &QRadioButton::clicked, this, &BlocksImportForm::DelimiterChanged);
    connect(ui.SeparatorSpace, &QRadioButton::clicked, this, &BlocksImportForm::DelimiterChanged);
    connect(ui.SeparatorCustom, &QRadioButton::clicked, this, &BlocksImportForm::DelimiterChanged);
    connect(ui.EncodingUTF8, &QRadioButton::clicked, this, &BlocksImportForm::EncodingChanged);
    connect(ui.EncodingCP1251, &QRadioButton::clicked, this, &BlocksImportForm::EncodingChanged);
    connect(ui.CustomSepValue, &QLineEdit::editingFinished, this, &BlocksImportForm::CustomSeparatorEdited);
    connect(ui.DwgBrowseBtn, &QPushButton::clicked, this, &BlocksImportForm::BrowseDwgClicked);
    connect(ui.DwgClearBtn, &QPushButton::clicked, this, &BlocksImportForm::ClearDwgClicked);
    connect(ui.CsvBrowseBtn, &QPushButton::clicked, this, &BlocksImportForm::BrowseCsvClicked);
    connect(ui.MapView->horizontalHeader(), &QHeaderView::customContextMenuRequested,
            this, &BlocksImportForm::MapHeaderMenu);
    connect(ui.ImportBtn, &QPushButton::clicked, this, &BlocksImportForm::ImportClicked);
    connect(ui.CloseBtn, &QPushButton::clicked, this, &BlocksImportForm::CloseClicked);

    ApplyFormat();
    UpdateSourceUi();
    FillBlocks(preferredName);
    ReloadSchema();
}

BlocksImportForm::~BlocksImportForm()
{
}

// Комбо блоков текущего чертежа. preferredName — предвыделение или прежний выбор.
void BlocksImportForm::FillBlocks(const QString& preferredName)
{
    const QString current = preferredName.isEmpty() ? ui.BlockNameCombo->currentText() : preferredName;
    FillBlockCombo(block_csv_block_names(), current);
}

// Общее заполнение комбо. Сигналы глушатся, чтобы смена пункта не перечитывала схему дважды.
void BlocksImportForm::FillBlockCombo(const QStringList& names, const QString& preferredName)
{
    ui.BlockNameCombo->blockSignals(true);
    ui.BlockNameCombo->clear();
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

bool BlocksImportForm::FromFile() const
{
    return ui.SourceFile->isChecked();
}

// Поля DWG доступны только в режиме «Из файла». В режиме «Из модели» путь помнится,
// но определение читается из текущего чертежа.
void BlocksImportForm::UpdateSourceUi()
{
    const bool fromFile = FromFile();
    ui.DwgLabel->setEnabled(fromFile);
    ui.DwgPath->setEnabled(fromFile);
    ui.DwgBrowseBtn->setEnabled(fromFile);
    ui.DwgClearBtn->setEnabled(fromFile);
}

void BlocksImportForm::ApplyFormat()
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

// Имя всегда берётся из комбо: в режиме файла комбо заполнен определениями DWG.
QString BlocksImportForm::SourceBlockName() const
{
    return ui.BlockNameCombo->currentText();
}

// Схема заново читается при смене источника, блока, флажка свойств и файла DWG.
// Несколько определений в DWG не ошибка: читается то, что выбрано в комбо.
// CSV перечитывается, чтобы заголовки легли на новый набор полей.
void BlocksImportForm::ReloadSchema()
{
    m_fields.clear();
    QString error;
    const bool dyn = ui.DynPropsCheck->isChecked();
    const QString name = ui.BlockNameCombo->currentText();

    if (FromFile())
    {
        if (!m_dwgPath.isEmpty() && !name.isEmpty()
            && !block_csv_schema_from_dwg(m_dwgPath, name, dyn, m_fields, error))
        {
            QMessageBox::warning(this, QString::fromStdWString(L"Импорт блоков"), error);
        }
    }
    else if (!name.isEmpty())
    {
        block_csv_schema_from_drawing(name, dyn, m_fields, error);
    }

    ReloadCsv();
}

// Перечитать файл текущим разделителем и кодировкой и заново назначить колонки.
// Ручное переназначение при смене разделителя сбрасывается: это уже другой разбор файла.
void BlocksImportForm::ReloadCsv()
{
    const QString path = ui.CsvPath->text();
    if (path.isEmpty())
    {
        m_csvRows.clear();
        m_map.reset(m_fields.size(), 0);
        RebuildRows();
        return;
    }

    QString error;
    if (!block_csv_read_file(path, m_separator, m_cp1251, m_csvRows, error))
    {
        QMessageBox::warning(this, QString::fromStdWString(L"Импорт блоков"), error);
        m_csvRows.clear();
    }

    block_csv_assign_columns(m_csvRows, m_fields, m_map);
    RebuildRows();
}

void BlocksImportForm::RebuildRows()
{
    block_csv_build_import_rows(m_csvRows, m_fields, m_map, m_importRows);
    FillMap();
    FillPreview();
}

void BlocksImportForm::FillMap()
{
    m_mapModel->clear();
    m_mapModel->setColumnCount(m_map.columnCount());
    for (int i = 0; i < m_map.columnCount(); ++i)
        m_mapModel->setHeaderData(i, Qt::Horizontal, block_csv_column_title(m_map, m_fields, i));

    for (int r = 0; r < m_csvRows.size(); ++r)
    {
        QList<QStandardItem*> row;
        const QStringList& cells = m_csvRows.at(r);
        for (int c = 0; c < m_map.columnCount(); ++c)
        {
            const QString text = (c < cells.size()) ? cells.at(c) : QString();
            row.append(block_csv_text_item(text));
        }
        m_mapModel->appendRow(row);
    }
}

// Превью идёт по полной схеме блока, а не по колонкам файла.
// Синие ячейки — атрибуты, которых в CSV нет: при вставке останется текст определения.
void BlocksImportForm::FillPreview()
{
    m_previewModel->clear();
    m_previewModel->setColumnCount(m_fields.size());
    for (int i = 0; i < m_fields.size(); ++i)
        m_previewModel->setHeaderData(i, Qt::Horizontal, m_fields.at(i).title);

    const QBrush blueText(QColor(0, 90, 200));
    const QBrush blueBack(QColor(232, 242, 255));
    int accepted = 0;

    for (int r = 0; r < m_importRows.size(); ++r)
    {
        const BlockCsvImportRow& source = m_importRows.at(r);
        if (source.accepted)
            ++accepted;

        QList<QStandardItem*> row;
        for (int c = 0; c < source.preview.size(); ++c)
        {
            const BlockCsvPreviewCell& cell = source.preview.at(c);
            QStandardItem* item = block_csv_text_item(cell.text);
            if (cell.keepDefault)
            {
                item->setForeground(blueText);
                item->setBackground(blueBack);
            }
            row.append(item);
        }
        m_previewModel->appendRow(row);
    }

    bool hasDyn = false;
    for (int i = 0; i < m_fields.size(); ++i)
    {
        if (m_fields.at(i).kind == BlockCsvFieldDynProp)
            hasDyn = true;
    }

    const QString source = FromFile()
        ? QString::fromStdWString(L"файл, блок %1").arg(ui.BlockNameCombo->currentText())
        : QString::fromStdWString(L"модель, блок %1").arg(ui.BlockNameCombo->currentText());
    const int skipped = m_importRows.size() - accepted;
    QString info = QString::fromStdWString(L"Определение: %1. Строк: %2, к вставке: %3, пропущено: %4. Координат назначено: %5")
                       .arg(source)
                       .arg(m_importRows.size())
                       .arg(accepted)
                       .arg(skipped)
                       .arg(m_map.assignedCoordinateCount(m_fields));
    if (ui.DynPropsCheck->isChecked() && !m_fields.isEmpty() && !hasDyn)
        info += QString::fromStdWString(L". Динамические свойства не найдены");
    ui.InfoLabel->setText(info);
}

// И в модели, и в файле комбо выбирает определение, с которого читаются атрибуты и свойства.
void BlocksImportForm::BlockNameChanged(int index)
{
    Q_UNUSED(index);
    ReloadSchema();
}

// «Из модели» — комбо текущего чертежа, файл не используется.
// «Из файла» — комбо заполняется всеми именованными блоками уже выбранного DWG.
void BlocksImportForm::SourceChanged()
{
    UpdateSourceUi();
    if (FromFile())
    {
        QStringList names;
        if (!m_dwgPath.isEmpty())
        {
            QString error;
            names = block_csv_dwg_block_names(m_dwgPath, error);
            if (names.isEmpty() && !error.isEmpty())
                QMessageBox::warning(this, QString::fromStdWString(L"Импорт блоков"), error);
        }
        FillBlockCombo(names, ui.BlockNameCombo->currentText());
    }
    else
    {
        FillBlocks(ui.BlockNameCombo->currentText());
    }
    ReloadSchema();
}

void BlocksImportForm::DynPropsToggled(bool checked)
{
    Q_UNUSED(checked);
    ReloadSchema();
}

void BlocksImportForm::DelimiterChanged()
{
    ApplyFormat();
    ReloadCsv();
}

void BlocksImportForm::EncodingChanged()
{
    ApplyFormat();
    ReloadCsv();
}

void BlocksImportForm::CustomSeparatorEdited()
{
    if (!ui.SeparatorCustom->isChecked())
        return;
    ApplyFormat();
    ReloadCsv();
}

void BlocksImportForm::BrowseDwgClicked()
{
    const QString path = QFileDialog::getOpenFileName(this, QString::fromStdWString(L"Файл блока"),
                                                      QString(), QString::fromStdWString(L"DWG (*.dwg)"));
    if (path.isEmpty())
        return;

    m_dwgPath = path;
    ui.DwgPath->setText(path);

    QString error;
    const QStringList names = block_csv_dwg_block_names(path, error);
    if (names.isEmpty() && !error.isEmpty())
        QMessageBox::warning(this, QString::fromStdWString(L"Импорт блоков"), error);

    const QString keep = ui.BlockNameCombo->currentText();
    FillBlockCombo(names, keep);
    ReloadSchema();
}

void BlocksImportForm::ClearDwgClicked()
{
    m_dwgPath.clear();
    ui.DwgPath->clear();
    FillBlockCombo(QStringList(), QString());
    ReloadSchema();
}

void BlocksImportForm::BrowseCsvClicked()
{
    const QString path = QFileDialog::getOpenFileName(this, QString::fromStdWString(L"Файл CSV"),
                                                      QString(), QString::fromStdWString(L"CSV (*.csv)"));
    if (path.isEmpty())
        return;

    ui.CsvPath->setText(path);
    ReloadCsv();
}

void BlocksImportForm::MapHeaderMenu(const QPoint& pos)
{
    if (!block_csv_header_menu(this, ui.MapView->horizontalHeader(), pos, m_map, m_fields))
        return;
    RebuildRows();
}

// Сначала проверка карты (две координаты назначены), затем разбор строк.
// REGEN после вставок нужен, чтобы динамические свойства сразу перерисовались.
// Диалог остаётся открытым.
void BlocksImportForm::ImportClicked()
{
    if (m_fields.isEmpty() || SourceBlockName().isEmpty())
    {
        QMessageBox::warning(this, QString::fromStdWString(L"Импорт блоков"),
                             QString::fromStdWString(L"Не выбран блок."));
        return;
    }
    if (m_map.assignedCoordinateCount(m_fields) < 2)
    {
        QMessageBox::warning(this, QString::fromStdWString(L"Импорт блоков"),
                             QString::fromStdWString(L"Импорт возможен, если назначены хотя бы две координаты."));
        return;
    }

    int inserted = 0;
    int skipped = 0;
    QString error;
    const QString dwg = FromFile() ? m_dwgPath : QString();
    if (!block_csv_insert_rows(SourceBlockName(), dwg, m_importRows, inserted, skipped, error))
    {
        QMessageBox::warning(this, QString::fromStdWString(L"Импорт блоков"), error);
        return;
    }

    acutPrintf(L"\nENTROTOOLS_BLOCKS_IMPORT: вставок создано %d, строк пропущено %d\n", inserted, skipped);
    QMessageBox::information(this, QString::fromStdWString(L"Импорт блоков"),
                             QString::fromStdWString(L"Вставок создано: %1, строк пропущено: %2")
                                 .arg(inserted)
                                 .arg(skipped));

    if (acDocManager != NULL && acDocManager->curDocument() != NULL)
        acDocManager->sendStringToExecute(acDocManager->curDocument(), L"_regen\n", false, true);

    if (!FromFile())
        FillBlocks(SourceBlockName());
}

void BlocksImportForm::CloseClicked()
{
    accept();
}

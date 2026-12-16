//
// 2026, ООО «ЭНТРО».  ENTRO LLC
//
// Автор: Козлов Д.Б.  Author: Kozlov.D.B.
// e-mail: littlejah@gmail.com
//
// Описание модуля:
// Общая часть команд ENTROTOOLS_BLOCKS_EXPORT и ENTROTOOLS_BLOCKS_IMPORT.
// Здесь схема полей блока, назначение колонок CSV (то же меню, что у импорта
// элементов: правый щелчок по заголовку, «Убрать», «Сброс»), чтение и запись
// файла и создание вставок в пространстве модели.
//
// Координаты и поворот хранятся в мировой системе координат. Поворот и угловые
// динамические свойства на форме и в CSV — в градусах, в блоке поворот и углы
// свойств — в радианах. Масштаб — три независимых коэффициента.
//
// Module description:
// Shared CSV schema, column map and block reference read/write for
// ENTROTOOLS_BLOCKS_EXPORT and ENTROTOOLS_BLOCKS_IMPORT.
//

#pragma once
#ifndef BLOCK_CSV_H
#define BLOCK_CSV_H

#include "stdafx.h"

// Вид поля схемы. Первые восемь — геометрия вставки, они есть у любого блока
// и всегда стоят в начале схемы. Дальше идут атрибуты определения (включая
// скрытые и константные), затем динамические свойства, если флажок включён.
enum BlockCsvFieldKind
{
    BlockCsvFieldIndex = 0,   // порядковый номер строки, в блок не записывается
    BlockCsvFieldX,            // координата X вставки, МСК
    BlockCsvFieldY,            // координата Y вставки, МСК
    BlockCsvFieldZ,            // координата Z вставки, МСК
    BlockCsvFieldScaleX,
    BlockCsvFieldScaleY,
    BlockCsvFieldScaleZ,
    BlockCsvFieldRotation,     // градусы; в AcDbBlockReference хранится в радианах
    BlockCsvFieldAttribute,    // key — тег атрибута
    BlockCsvFieldDynProp       // key — имя динамического свойства
};

// Одно поле схемы: либо фиксированная геометрия, либо атрибут, либо свойство.
struct BlockCsvField
{
    BlockCsvField()
        : kind(BlockCsvFieldIndex)
        , constant(false)
        , invisible(false)
        , angular(false)
        , readOnly(false)
    {
    }

    int kind;              // BlockCsvFieldKind
    QString key;           // тег атрибута или имя свойства; у геометрии пусто
    QString title;         // подпись колонки на форме и в заголовке CSV
    QString defaultText;   // значение из определения, если ячейка CSV пустая
    bool constant;         // константный атрибут: экспортируется, в ссылку не пишется
    bool invisible;        // скрытый атрибут всё равно входит в схему
    bool angular;          // угловое свойство: в блоке радианы, в CSV градусы
    bool readOnly;         // свойство только для чтения, при импорте не меняется
};

// Снимок одной вставки для экспорта. Атрибуты и свойства лежат по тегу и имени,
// чтобы колонки можно было переставлять, не перечитывая чертёж.
struct BlockCsvInstance
{
    BlockCsvInstance()
        : x(0.0)
        , y(0.0)
        , z(0.0)
        , sx(1.0)
        , sy(1.0)
        , sz(1.0)
        , rotation(0.0)
    {
    }

    double x;       // МСК
    double y;
    double z;
    double sx;      // 1, если в CSV масштаба не было
    double sy;
    double sz;
    double rotation; // градусы
    QHash<QString, QString> attributes; // тег -> текст атрибута вставки
    QHash<QString, QString> dynValues;  // имя свойства -> текст, углы уже в градусах
};

// Ячейка превью импорта. keepDefault — атрибут не задан в CSV: показать значение
// определения и подсветить синим, при вставке текст атрибута не перезаписывать.
struct BlockCsvPreviewCell
{
    BlockCsvPreviewCell()
        : keepDefault(false)
    {
    }

    QString text;
    bool keepDefault;
};

// Одна строка данных CSV после разбора по текущей карте колонок.
// accepted — в строке разобрались хотя бы две координаты из X, Y, Z.
// В attributes и dynValues попадают только те поля, которые реально надо записать.
struct BlockCsvImportRow
{
    BlockCsvImportRow()
        : accepted(false)
        , x(0.0)
        , y(0.0)
        , z(0.0)
        , sx(1.0)
        , sy(1.0)
        , sz(1.0)
        , rotation(0.0)
    {
    }

    bool accepted;  // можно создавать вставку
    double x;       // незаданная координата остаётся 0
    double y;
    double z;
    double sx;      // незаданный масштаб остаётся 1
    double sy;
    double sz;
    double rotation; // незаданный поворот остаётся 0, градусы
    QHash<QString, QString> attributes; // только неконстантные атрибуты с непустой ячейкой
    QHash<QString, QString> dynValues;  // только записываемые свойства с непустой ячейкой
    QVector<BlockCsvPreviewCell> preview; // параллельно схеме блока, а не колонкам CSV
};

// Какая колонка таблицы каким полем схемы является.
// m_columns[i] — индекс BlockCsvField либо -1, если колонку выключили («Убрать»).
// Одно поле не может стоять в двух колонках: assign переносит его.
class BlockCsvColumnMap
{
public:
    // columnCount <= 0 — колонок столько же, сколько полей (экспорт и пустой CSV).
    // Иначе ширина равна CSV: первые поля получают колонки слева направо,
    // лишние колонки файла остаются выключенными.
    void reset(int fieldCount, int columnCount);
    void setColumns(const QVector<int>& columns);

    int columnCount() const;
    int fieldAt(int column) const;       // -1, если колонка выключена или индекс вне диапазона
    int columnOfField(int fieldIndex) const; // -1, если поле никуда не назначено
    void assign(int column, int fieldIndex); // снять поле с прежней колонки и поставить сюда
    void remove(int column);             // колонка остаётся, но в файл и во вставку не идёт

    // Сколько из X, Y, Z сейчас назначено на колонки. Импорт разрешён при значении >= 2.
    int assignedCoordinateCount(const QVector<BlockCsvField>& fields) const;
    // Индексы полей слева направо, без выключенных колонок. Это порядок CSV и превью экспорта.
    QVector<int> assignedFields() const;

private:
    QVector<int> m_columns;
};

// Имена блоков текущего чертежа для комбо: без анонимных (*U, *D, имя с «*») и без листов.
// Сортировка без учёта регистра. Пространство модели и листы в список не входят.
QStringList block_csv_block_names();

// Имя блока первой вставки из предварительного выделения (pickfirst).
// Для динамического блока возвращается имя определения, не анонимное *U.
// Пустая строка — выделения нет или в нём нет обычной вставки блока.
QString block_csv_pickfirst_name();

// Схема выбранного блока и все его вставки в пространстве модели.
// withDyn добавляет динамические свойства. Бумажное пространство не читается.
// Ошибка — блока нет в чертеже или модель не открылась.
bool block_csv_prepare_export(const QString& blockName, bool withDyn,
                              QVector<BlockCsvField>& fields, QVector<BlockCsvInstance>& instances,
                              QString& error);

// Та же схема, но без обхода вставок: атрибуты из определения, динамические
// свойства — с временной вставки во вспомогательной базе (чертёж пользователя не меняется).
bool block_csv_schema_from_drawing(const QString& blockName, bool withDyn,
                                   QVector<BlockCsvField>& fields, QString& error);

// Имена неанонимных блоков внешнего DWG, без листов. Пустой список и error —
// файл не открылся или именованных определений нет. В чертёж ничего не копируется.
QStringList block_csv_dwg_block_names(const QString& path, QString& error);

// Схема блока blockName во внешнем DWG. Анонимные определения и листы не ищутся.
// Файл только читается; копирование в чертёж делает block_csv_insert_rows.
bool block_csv_schema_from_dwg(const QString& path, const QString& blockName, bool withDyn,
                               QVector<BlockCsvField>& fields, QString& error);

// Прочитать CSV целиком. cp1251 — Windows-1251, иначе UTF-8 (метка BOM снимается).
// Пустые строки выбрасываются. Кавычки и удвоенная кавычка внутри поля разбираются.
bool block_csv_read_file(const QString& path, const QString& separator, bool cp1251,
                         QVector<QStringList>& rows, QString& error);

// Назначить колонки по файлу. Первая строка считается заголовком, если в ней
// узнаны хотя бы два поля схемы (подписи, теги или синонимы вроде «координата x»).
// Такая строка из rows удаляется и вставкой не становится. Иначе колонка i
// получает поле i, лишние колонки файла остаются выключенными.
void block_csv_assign_columns(QVector<QStringList>& rows, const QVector<BlockCsvField>& fields,
                              BlockCsvColumnMap& map);

// Подпись заголовка: имя поля либо номер колонки с 1, если она выключена.
QString block_csv_column_title(const BlockCsvColumnMap& map, const QVector<BlockCsvField>& fields, int column);

// Текст поля одной вставки. rowNumber — порядковый номер с 1. Если атрибута на
// вставке нет (константный), берётся текст определения.
QString block_csv_instance_text(const BlockCsvInstance& instance, const BlockCsvField& field, int rowNumber);

// Контекстное меню заголовка, как в ImportElementsDialog.
// Пункт поля переносит это поле на колонку под курсором и снимает его с прежней.
// «Убрать» выключает колонку, «Сброс колонок» возвращает назначение слева направо.
// Возвращает true, только если пользователь что-то выбрал.
bool block_csv_header_menu(QWidget* parent, QHeaderView* header, const QPoint& pos,
                           BlockCsvColumnMap& map, const QVector<BlockCsvField>& fields);

// Разобрать уже прочитанные строки данных (без строки заголовка) в превью и параметры вставки.
// Превью идёт по полной схеме, а не по колонкам файла. Незаданный атрибут помечается keepDefault.
void block_csv_build_import_rows(const QVector<QStringList>& rows, const QVector<BlockCsvField>& fields,
                                 const BlockCsvColumnMap& map, QVector<BlockCsvImportRow>& result);

// Записать превью экспорта: строка заголовков и по строке на вставку.
// В файл попадают только назначенные колонки, слева направо. UTF-8 пишется с BOM,
// чтобы Excel открыл кириллицу. Поля с разделителем, кавычкой или переводом строки берутся в кавычки.
bool block_csv_write_file(const QString& path, const QString& separator, bool cp1251,
                          const QVector<BlockCsvField>& fields, const BlockCsvColumnMap& map,
                          const QVector<BlockCsvInstance>& instances, QString& error);

// Создать принятые строки как вставки в пространстве модели.
// dwgPath пустой — блок уже должен быть в чертеже. Иначе, если такого имени ещё нет,
// определение клонируется из файла (kDrcIgnore: существующее не заменяется).
// inserted — созданные вставки, skipped — строки без двух координат и сбойные вставки.
// false и error — нет годных строк, блока или не открылась модель. Частичный успех возвращает true.
bool block_csv_insert_rows(const QString& blockName, const QString& dwgPath,
                           const QVector<BlockCsvImportRow>& rows,
                           int& inserted, int& skipped, QString& error);

#endif

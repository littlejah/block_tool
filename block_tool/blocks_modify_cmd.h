//
// 2025, ООО «ЭНТРО».  ENTRO LLC
//
// Автор: Козлов Д.Б.  Author: Kozlov.D.B.
// e-mail: littlejah@gmail.com
//
// Описание модуля:
// Команда ENTRO_BLOCKS_MODIFY: массовое изменение выделенных вставок блоков.
// Правятся параметры вставки (позиция в текущей ПСК, поворот, масштаб), числовые
// атрибуты блока и числовые динамические свойства: прибавление/вычитание дельты,
// установка значения. Булевы атрибуты и свойства инвертируются либо устанавливаются:
// дельта 0 — ложь, отличное от 0 — истина. Динамическое свойство с фиксированным
// списком значений устанавливается выбором варианта из этого списка.
// Угловое динамическое свойство показывается и задаётся в градусах
// (в блоке значение хранится в радианах).
//
// Module description:
// ENTRO_BLOCKS_MODIFY command: bulk edit of selected block references
// (reference parameters, numeric attributes, numeric dynamic properties).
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
#ifndef BLOCKS_MODIFY_CMD_H
#define BLOCKS_MODIFY_CMD_H

#include "stdafx.h"

// Точность записи чисел — 4 знака после запятой.
const int kBlockModifyPrecision = 4;

// Параметры вставки блока (таблица «Параметры вставки»).
enum BlockModifyParam
{
    BlockModifyParamPosX = 0,
    BlockModifyParamPosY,
    BlockModifyParamPosZ,
    BlockModifyParamRotation,
    BlockModifyParamScaleX,
    BlockModifyParamScaleY,
    BlockModifyParamScaleZ,
    BlockModifyParamCount
};

// Операция над полем.
enum BlockModifyOp
{
    BlockModifyOpNone = 0,   // не менять
    BlockModifyOpAdd,        // прибавить дельту
    BlockModifyOpSub,        // вычесть дельту
    BlockModifyOpSet,        // установить значение; для булева поля 0 — ложь, иначе истина
    BlockModifyOpInvert      // инвертировать (только булевы поля)
};

// Тип поля.
enum BlockModifyKind
{
    BlockModifyKindNumeric = 0,  // числовое
    BlockModifyKindBoolean,      // булево (пара значений)
    BlockModifyKindList,         // фиксированный список значений динамического свойства
    BlockModifyKindText          // произвольный текст — не меняется
};

// Источник поля.
enum BlockModifyTarget
{
    BlockModifyTargetReferenceParam = 0,  // параметр вставки
    BlockModifyTargetAttribute,           // атрибут блока
    BlockModifyTargetDynProperty          // динамическое свойство
};

// Роли модели формы.
const int kBlockModifyOpRole = Qt::UserRole;              // int — текущая операция
const int kBlockModifyAllowedOpsRole = Qt::UserRole + 1;  // int — маска допустимых операций
const int kBlockModifyKindRole = Qt::UserRole + 2;        // int — тип поля
const int kBlockModifyVariantsRole = Qt::UserRole + 3;    // QStringList — фиксированные значения свойства

// Строка таблицы формы.
struct BlockModifyField
{
    BlockModifyField()
        : target(BlockModifyTargetReferenceParam)
        , refParam(BlockModifyParamPosX)
        , kind(BlockModifyKindNumeric)
        , readOnly(false)
        , allowedList(false)
        , angular(false)
        , op(BlockModifyOpNone)
        , delta(0.0)
    {
    }

    int target;         // BlockModifyTarget
    int refParam;       // BlockModifyParam, если target == BlockModifyTargetReferenceParam
    QString name;       // подпись параметра / тег атрибута / имя динамического свойства
    QString valueText;  // значение по выборке или «различные»
    int kind;           // BlockModifyKind
    bool readOnly;      // константный атрибут или свойство только для чтения
    bool allowedList;   // свойство задано списком допустимых значений
    bool angular;       // угловое динамическое свойство: на форме значение в градусах
    QString boolFirst;  // первое значение булевой пары
    QString boolSecond; // второе значение булевой пары
    QStringList variants; // фиксированные значения динамического свойства
    QString setText;    // выбранный вариант при установке из списка
    int op;             // BlockModifyOp
    double delta;       // дельта; для числового Set — новое значение, для булева Set без списка 0 — ложь, иначе истина
};

// Вставки одного имени блока и их поля.
struct BlockModifyGroup
{
    QString name;
    AcDbObjectIdArray refs;
    QVector<BlockModifyField> refParams;
    QVector<BlockModifyField> attributes;
    QVector<BlockModifyField> dynProperties;
};

// Маска допустимых операций для типа поля.
int block_modify_ops_mask(int kind);

// Подпись операции для формы.
QString block_modify_op_text(int op);

// Текст числа: не более 4 знаков после запятой, без хвостовых нулей.
QString block_modify_number_text(double value);

// Разбор числа из строки (поддерживается запятая как разделитель и пробелы между разрядами).
bool block_modify_parse_number(const QString& text, double& value);

// Сбор выделенных вставок блоков: сначала предварительное выделение (pickfirst),
// при пустом — интерактивный запрос выбора. Возвращает false, если ничего не выбрано.
bool block_modify_collect_selection(AcDbObjectIdArray& refs);

// Группировка вставок по имени блока со сбором полей.
// Анонимные блоки (*U, *D и прочие технические) пропускаются, их число вернётся в anonymousSkipped.
bool block_modify_build_groups(const AcDbObjectIdArray& refs, QVector<BlockModifyGroup>& groups, int& anonymousSkipped);

// Применение операций одной группы. Возвращает число изменённых вставок,
// fieldsChanged — число изменённых полей, skipped — число пропущенных полей.
int block_modify_apply_group(BlockModifyGroup& group, int& fieldsChanged, int& skipped);

// Команда ENTRO_BLOCKS_MODIFY.
void blocks_modify_cmd(void);

#endif // BLOCKS_MODIFY_CMD_H

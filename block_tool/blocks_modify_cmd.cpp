#include "stdafx.h"
#include "blocks_modify_cmd.h"
#include "BlocksModifyForm.h"
#include "resbufutils.h"

#include <rxregsvc.h>
#include <aced.h>
#include <dbents.h>
#include <dbsymtb.h>
#include <adslib.h>
#include "acutads.h"

#include <QtMath>
#include <algorithm>

// ---------------------------------------------------------------------------
// Локальные константы и вспомогательные типы
// ---------------------------------------------------------------------------
namespace
{
    // Булевы пары значений: инверсия меняет первое значение на второе и наоборот.
    struct BlockModifyBoolPair
    {
        const wchar_t* first;
        const wchar_t* second;
    };

    const BlockModifyBoolPair kBlockModifyBoolPairs[] =
    {
        { L"0",       L"1" },
        { L"Нет",     L"Да" },
        { L"Ложь",    L"Истина" },
        { L"Выкл",    L"Вкл" },
        { L"Невидим", L"Видим" },
        { L"False",   L"True" },
        { L"Off",     L"On" },
        { L"No",      L"Yes" },
        { L"-",       L"+" }
    };

    const int kBlockModifyBoolPairCount = sizeof(kBlockModifyBoolPairs) / sizeof(kBlockModifyBoolPairs[0]);

    // Допуск сравнения чисел по выборке.
    const double kBlockModifyEqualTolerance = 1e-9;

    // Текущая ПСК: дельты позиции задаются вдоль её осей.
    struct BlockModifyUcs
    {
        BlockModifyUcs()
            : origin(0.0, 0.0, 0.0)
            , xAxis(1.0, 0.0, 0.0)
            , yAxis(0.0, 1.0, 0.0)
            , zAxis(0.0, 0.0, 1.0)
        {
        }

        AcGePoint3d origin;
        AcGeVector3d xAxis;
        AcGeVector3d yAxis;
        AcGeVector3d zAxis;
    };

    // Значение одного поля у одной вставки (для сборки сводки по выборке).
    struct BlockModifySample
    {
        BlockModifySample()
            : exists(false)
            , numeric(false)
            , boolean(false)
            , allowedList(false)
            , readOnly(false)
            , angular(false)
            , number(0.0)
        {
        }

        bool exists;
        bool numeric;
        bool boolean;
        bool allowedList;
        bool readOnly;
        bool angular;
        double number;
        QString text;
        QString boolFirst;
        QString boolSecond;
        QStringList variants;
    };

    // Описание динамического свойства одной вставки.
    struct BlockModifyPropertyInfo
    {
        BlockModifyPropertyInfo()
            : exists(false)
            , readOnly(false)
            , allowedList(false)
            , numeric(false)
            , boolean(false)
            , angular(false)
            , number(0.0)
        {
        }

        bool exists;
        bool readOnly;
        bool allowedList;
        bool numeric;
        bool boolean;
        bool angular;
        double number;
        QString text;
        QString boolFirst;
        QString boolSecond;
        QStringList variants;
    };
}

// ---------------------------------------------------------------------------
// Числа
// ---------------------------------------------------------------------------
QString block_modify_number_text(double value)
{
    QString text = QString::number(value, 'f', kBlockModifyPrecision);
    if (text.contains(QLatin1Char('.')))
    {
        while (text.endsWith(QLatin1Char('0')))
            text.chop(1);
        if (text.endsWith(QLatin1Char('.')))
            text.chop(1);
    }
    if (text == QLatin1String("-0"))
        text = QLatin1String("0");
    return text;
}

bool block_modify_parse_number(const QString& source, double& value)
{
    QString text = source.trimmed();
    if (text.isEmpty())
        return false;

    text.replace(QLatin1Char(','), QLatin1Char('.'));
    text.remove(QLatin1Char(' '));
    text.remove(QChar(0x00A0));

    bool ok = false;
    value = text.toDouble(&ok);
    return ok;
}

// Округление значения до точности записи.
static double block_modify_round(double value)
{
    return QString::number(value, 'f', kBlockModifyPrecision).toDouble();
}

// ---------------------------------------------------------------------------
// Операции
// ---------------------------------------------------------------------------
int block_modify_ops_mask(int kind)
{
    if (kind == BlockModifyKindNumeric)
    {
        return (1 << BlockModifyOpNone) | (1 << BlockModifyOpAdd)
             | (1 << BlockModifyOpSub) | (1 << BlockModifyOpSet);
    }
    if (kind == BlockModifyKindBoolean)
    {
        return (1 << BlockModifyOpNone) | (1 << BlockModifyOpSet)
             | (1 << BlockModifyOpInvert);
    }
    if (kind == BlockModifyKindList)
        return (1 << BlockModifyOpNone) | (1 << BlockModifyOpSet);

    return (1 << BlockModifyOpNone);
}

QString block_modify_op_text(int op)
{
    switch (op)
    {
    case BlockModifyOpAdd:
        return QString::fromStdWString(L"Прибавить");
    case BlockModifyOpSub:
        return QString::fromStdWString(L"Вычесть");
    case BlockModifyOpSet:
        return QString::fromStdWString(L"Установить");
    case BlockModifyOpInvert:
        return QString::fromStdWString(L"Инвертировать");
    default:
        return QString::fromStdWString(L"Не менять");
    }
}

// ---------------------------------------------------------------------------
// Булевы значения
// ---------------------------------------------------------------------------
// Поиск булевой пары по значению (без учёта регистра).
static bool block_modify_find_bool_pair(const QString& value, QString& first, QString& second)
{
    for (int i = 0; i < kBlockModifyBoolPairCount; ++i)
    {
        const QString pairFirst = QString::fromWCharArray(kBlockModifyBoolPairs[i].first);
        const QString pairSecond = QString::fromWCharArray(kBlockModifyBoolPairs[i].second);
        if (QString::compare(value, pairFirst, Qt::CaseInsensitive) == 0
            || QString::compare(value, pairSecond, Qt::CaseInsensitive) == 0)
        {
            first = pairFirst;
            second = pairSecond;
            return true;
        }
    }
    return false;
}

// Подгонка регистра заменяющего значения под исходное («ДА» -> «НЕТ»).
static QString block_modify_text_with_case_like(const QString& sample, const QString& value)
{
    bool hasLetter = false;
    bool allUpper = true;
    bool allLower = true;

    for (int i = 0; i < sample.length(); ++i)
    {
        const QChar symbol = sample.at(i);
        if (!symbol.isLetter())
            continue;

        hasLetter = true;
        if (symbol.isLower())
            allUpper = false;
        if (symbol.isUpper())
            allLower = false;
    }

    if (!hasLetter)
        return value;
    if (allUpper)
        return value.toUpper();
    if (allLower)
        return value.toLower();
    return value;
}

// Противоположное булево значение с сохранением регистра исходного.
// Если значение не совпало с парой группы (у вставок разные пары), берётся пара самого значения.
static QString block_modify_bool_counterpart(const QString& value, const QString& first, const QString& second)
{
    QString pairFirst = first;
    QString pairSecond = second;

    if (QString::compare(value, pairFirst, Qt::CaseInsensitive) != 0
        && QString::compare(value, pairSecond, Qt::CaseInsensitive) != 0)
    {
        if (!block_modify_find_bool_pair(value, pairFirst, pairSecond))
            return value;
    }

    const QString target = (QString::compare(value, pairFirst, Qt::CaseInsensitive) == 0) ? pairSecond : pairFirst;
    return block_modify_text_with_case_like(value, target);
}

// Ложь и истина пары. Известная пара (первое — ложь) важнее порядка списка допустимых значений.
// Если пара неизвестна и оба значения числовые, 0 — ложь. Иначе первое — ложь, второе — истина.
static bool block_modify_bool_poles(const QString& value, const QString& first, const QString& second,
                                    QString& falseText, QString& trueText)
{
    QString pairFirst;
    QString pairSecond;
    if (block_modify_find_bool_pair(value, pairFirst, pairSecond)
        || block_modify_find_bool_pair(first, pairFirst, pairSecond)
        || block_modify_find_bool_pair(second, pairFirst, pairSecond))
    {
        falseText = pairFirst;
        trueText = pairSecond;
        return true;
    }

    if (first.isEmpty() && second.isEmpty())
        return false;

    falseText = first;
    trueText = second;

    double numberFirst = 0.0;
    double numberSecond = 0.0;
    if (block_modify_parse_number(first, numberFirst) && block_modify_parse_number(second, numberSecond))
    {
        const bool firstIsFalse = qAbs(numberFirst) <= kBlockModifyEqualTolerance;
        const bool secondIsFalse = qAbs(numberSecond) <= kBlockModifyEqualTolerance;
        if (!firstIsFalse && secondIsFalse)
        {
            falseText = second;
            trueText = first;
        }
    }

    return !falseText.isEmpty() || !trueText.isEmpty();
}

// Абсолютная установка булева значения: wantTrue — истина, иначе ложь.
// Регистр подгоняется под исходное значение.
static QString block_modify_bool_absolute(const QString& value, const QString& first, const QString& second, bool wantTrue)
{
    QString falseText;
    QString trueText;
    if (!block_modify_bool_poles(value, first, second, falseText, trueText))
        return value;

    const QString target = wantTrue ? trueText : falseText;
    return block_modify_text_with_case_like(value, target);
}

// Текст значения AcDbEvalVariant.
static QString block_modify_eval_variant_text(const AcDbEvalVariant& value)
{
    CString dxfCode;
    CString valueText;
    dxfToStr(&value, dxfCode, valueText);
    return QString::fromWCharArray(valueText);
}

// Угловое динамическое свойство: в блоке радианы, на форме — градусы.
static bool block_modify_property_angular(const AcDbDynBlockReferenceProperty& property)
{
    return property.unitsType() == AcDbDynBlockReferenceProperty::kAngular;
}

// Число из AcDbEvalVariant без потери точности форматирования.
static bool block_modify_eval_variant_number(const AcDbEvalVariant& value, double& number)
{
    // NcDbEvalVariant::getValue в nanoCAD не реализован — читаем resbuf напрямую.
    switch (dxfCodeToDataType(value.restype))
    {
    case RTREAL:
        number = value.resval.rreal;
        return true;
    case RTSHORT:
        number = value.resval.rint;
        return true;
    case RTLONG:
        number = value.resval.rlong;
        return true;
    default:
        return block_modify_parse_number(block_modify_eval_variant_text(value), number);
    }
}

// Текст значения. Для угла — градусы с точностью формы.
static QString block_modify_property_value_text(const AcDbEvalVariant& value, bool angular)
{
    if (angular)
    {
        double radians = 0.0;
        if (block_modify_eval_variant_number(value, radians))
            return block_modify_number_text(qRadiansToDegrees(radians));
    }

    return block_modify_eval_variant_text(value);
}

// ---------------------------------------------------------------------------
// Текущая ПСК
// ---------------------------------------------------------------------------
static BlockModifyUcs block_modify_current_ucs(void)
{
    BlockModifyUcs ucs;
    AcGeMatrix3d matrix;
    if (acedGetCurrentUCS(matrix) == Acad::eOk)
        matrix.getCoordSystem(ucs.origin, ucs.xAxis, ucs.yAxis, ucs.zAxis);
    return ucs;
}

static AcGePoint3d block_modify_wcs_to_ucs(const BlockModifyUcs& ucs, const AcGePoint3d& point)
{
    const AcGeVector3d delta = point - ucs.origin;
    return AcGePoint3d(delta.dotProduct(ucs.xAxis), delta.dotProduct(ucs.yAxis), delta.dotProduct(ucs.zAxis));
}

static AcGePoint3d block_modify_ucs_to_wcs(const BlockModifyUcs& ucs, const AcGePoint3d& point)
{
    return ucs.origin + ucs.xAxis * point.x + ucs.yAxis * point.y + ucs.zAxis * point.z;
}

// ---------------------------------------------------------------------------
// Имя блока вставки
// ---------------------------------------------------------------------------
// Имя вставки и признак анонимного (технического) блока.
static bool block_modify_reference_name(AcDbObjectId id, QString& name, bool& anonymous)
{
    anonymous = false;

    AcDbObjectPointer<AcDbBlockReference> pRef(id, AcDb::kForRead);
    if (pRef.openStatus() != Acad::eOk)
        return false;

    AcDbDynBlockReference dynRef(id);
    AcDbObjectId btrId = pRef->blockTableRecord();
    if (dynRef.isDynamicBlock())
        btrId = dynRef.dynamicBlockTableRecord();

    AcDbBlockTableRecordPointer pBtr(btrId, AcDb::kForRead);
    if (pBtr.openStatus() != Acad::eOk)
        return false;

    const ACHAR* blkName = NULL;
    if (pBtr->getName(blkName) != Acad::eOk || blkName == NULL)
        return false;

    name = QString::fromWCharArray(blkName);
    anonymous = pBtr->isAnonymous() || name.startsWith(QLatin1Char('*'));
    return true;
}

// Подпись параметра вставки.
static QString block_modify_param_name(int param)
{
    switch (param)
    {
    case BlockModifyParamPosX:
        return QString::fromStdWString(L"Позиция X (ПСК)");
    case BlockModifyParamPosY:
        return QString::fromStdWString(L"Позиция Y (ПСК)");
    case BlockModifyParamPosZ:
        return QString::fromStdWString(L"Позиция Z (ПСК)");
    case BlockModifyParamRotation:
        return QString::fromStdWString(L"Поворот, °");
    case BlockModifyParamScaleX:
        return QString::fromStdWString(L"Масштаб X");
    case BlockModifyParamScaleY:
        return QString::fromStdWString(L"Масштаб Y");
    case BlockModifyParamScaleZ:
        return QString::fromStdWString(L"Масштаб Z");
    default:
        return QString::fromStdWString(L"Параметр");
    }
}

// ---------------------------------------------------------------------------
// Чтение и запись параметров вставки
// ---------------------------------------------------------------------------
static double block_modify_read_param(AcDbBlockReference* pRef, const BlockModifyUcs& ucs, int param, bool& ok)
{
    ok = true;

    switch (param)
    {
    case BlockModifyParamPosX:
    case BlockModifyParamPosY:
    case BlockModifyParamPosZ:
    {
        const AcGePoint3d point = block_modify_wcs_to_ucs(ucs, pRef->position());
        if (param == BlockModifyParamPosX)
            return point.x;
        if (param == BlockModifyParamPosY)
            return point.y;
        return point.z;
    }
    case BlockModifyParamRotation:
        return qRadiansToDegrees(pRef->rotation());
    case BlockModifyParamScaleX:
    case BlockModifyParamScaleY:
    case BlockModifyParamScaleZ:
    {
        const NcGeScale3d scale = pRef->scaleFactors();
        if (param == BlockModifyParamScaleX)
            return scale.sx;
        if (param == BlockModifyParamScaleY)
            return scale.sy;
        return scale.sz;
    }
    default:
        ok = false;
        return 0.0;
    }
}

static bool block_modify_write_param(AcDbBlockReference* pRef, const BlockModifyUcs& ucs, int param, double value)
{
    switch (param)
    {
    case BlockModifyParamPosX:
    case BlockModifyParamPosY:
    case BlockModifyParamPosZ:
    {
        AcGePoint3d point = block_modify_wcs_to_ucs(ucs, pRef->position());
        if (param == BlockModifyParamPosX)
            point.x = value;
        else if (param == BlockModifyParamPosY)
            point.y = value;
        else
            point.z = value;

        return pRef->setPosition(block_modify_ucs_to_wcs(ucs, point)) == Acad::eOk;
    }
    case BlockModifyParamRotation:
        return pRef->setRotation(qDegreesToRadians(value)) == Acad::eOk;
    case BlockModifyParamScaleX:
    case BlockModifyParamScaleY:
    case BlockModifyParamScaleZ:
    {
        NcGeScale3d scale = pRef->scaleFactors();
        if (param == BlockModifyParamScaleX)
            scale.sx = value;
        else if (param == BlockModifyParamScaleY)
            scale.sy = value;
        else
            scale.sz = value;

        return pRef->setScaleFactors(scale) == Acad::eOk;
    }
    default:
        return false;
    }
}

// ---------------------------------------------------------------------------
// Атрибуты
// ---------------------------------------------------------------------------
// Теги атрибутов вставки в порядке появления.
static void block_modify_collect_attribute_tags(AcDbObjectId id, QVector<QString>& tags)
{
    AcDbObjectPointer<AcDbBlockReference> pRef(id, AcDb::kForRead);
    if (pRef.openStatus() != Acad::eOk)
        return;

    AcDbObjectIterator* pIterator = pRef->attributeIterator();
    if (pIterator == NULL)
        return;

    for (; !pIterator->done(); pIterator->step())
    {
        AcDbObjectPointer<AcDbAttribute> pAttribute(pIterator->objectId(), AcDb::kForRead);
        if (pAttribute.openStatus() != Acad::eOk)
            continue;

        const QString tag = QString::fromWCharArray(pAttribute->tag());
        if (!tag.isEmpty() && !tags.contains(tag))
            tags.append(tag);
    }

    delete pIterator;
}

// Идентификатор атрибута вставки по тегу.
static AcDbObjectId block_modify_find_attribute(AcDbBlockReference* pRef, const QString& tag)
{
    AcDbObjectIterator* pIterator = pRef->attributeIterator();
    if (pIterator == NULL)
        return AcDbObjectId::kNull;

    const std::wstring tagText = tag.toStdWString();
    AcDbObjectId result = AcDbObjectId::kNull;

    for (; !pIterator->done(); pIterator->step())
    {
        AcDbObjectPointer<AcDbAttribute> pAttribute(pIterator->objectId(), AcDb::kForRead);
        if (pAttribute.openStatus() != Acad::eOk)
            continue;

        if (tagText == pAttribute->tag())
        {
            result = pIterator->objectId();
            break;
        }
    }

    delete pIterator;
    return result;
}

// Значение атрибута по тегу; readOnly — константный атрибут.
static bool block_modify_read_attribute(AcDbBlockReference* pRef, const QString& tag, QString& value, bool& readOnly)
{
    readOnly = false;

    const AcDbObjectId attributeId = block_modify_find_attribute(pRef, tag);
    if (attributeId == AcDbObjectId::kNull)
        return false;

    AcDbObjectPointer<AcDbAttribute> pAttribute(attributeId, AcDb::kForRead);
    if (pAttribute.openStatus() != Acad::eOk)
        return false;

    value = QString::fromWCharArray(pAttribute->textString());
    readOnly = (pAttribute->isConstant() == Adesk::kTrue);
    return true;
}

// Запись значения атрибута по тегу.
static bool block_modify_write_attribute(AcDbBlockReference* pRef, const QString& tag, const QString& value)
{
    const AcDbObjectId attributeId = block_modify_find_attribute(pRef, tag);
    if (attributeId == AcDbObjectId::kNull)
        return false;

    AcDbObjectPointer<AcDbAttribute> pAttribute(attributeId, AcDb::kForWrite);
    if (pAttribute.openStatus() != Acad::eOk)
        return false;

    const std::wstring text = value.toStdWString();
    return pAttribute->setTextString(text.c_str()) == Acad::eOk;
}

// Значение атрибута как образец для сводки по выборке.
static void block_modify_read_attribute_sample(AcDbBlockReference* pRef, const QString& tag, BlockModifySample& sample)
{
    QString value;
    bool readOnly = false;
    if (!block_modify_read_attribute(pRef, tag, value, readOnly))
        return;

    sample.exists = true;
    sample.readOnly = readOnly;
    sample.text = value;

    double number = 0.0;
    if (block_modify_parse_number(value, number))
    {
        sample.numeric = true;
        sample.number = number;
        return;
    }

    QString first;
    QString second;
    if (block_modify_find_bool_pair(value, first, second))
    {
        sample.boolean = true;
        sample.boolFirst = first;
        sample.boolSecond = second;
    }
}

// ---------------------------------------------------------------------------
// Динамические свойства
// ---------------------------------------------------------------------------
// Имена динамических свойств вставки в порядке появления.
static void block_modify_collect_dyn_names(AcDbObjectId id, QVector<QString>& names)
{
    AcDbDynBlockReference dynRef(id);
    if (!dynRef.isDynamicBlock())
        return;

    AcDbDynBlockReferencePropertyArray properties;
    dynRef.getBlockProperties(properties);

    for (int i = 0; i < properties.length(); ++i)
    {
        const AcDbDynBlockReferenceProperty property = properties.at(i);
        const QString name = QString::fromWCharArray(property.propertyName());
        if (!name.isEmpty() && !names.contains(name))
            names.append(name);
    }
}

// Поиск динамического свойства по имени.
static bool block_modify_find_dyn_property(AcDbDynBlockReference& dynRef, const QString& name,
                                           AcDbDynBlockReferenceProperty& property)
{
    AcDbDynBlockReferencePropertyArray properties;
    dynRef.getBlockProperties(properties);

    for (int i = 0; i < properties.length(); ++i)
    {
        if (QString::fromWCharArray(properties.at(i).propertyName()) == name)
        {
            property = properties.at(i);
            return true;
        }
    }
    return false;
}

// Разбор значения динамического свойства одной вставки.
static BlockModifyPropertyInfo block_modify_read_property_info(AcDbDynBlockReference& dynRef, const QString& name)
{
    BlockModifyPropertyInfo info;

    AcDbDynBlockReferenceProperty property;
    if (!block_modify_find_dyn_property(dynRef, name, property))
        return info;

    info.exists = true;
    info.readOnly = property.readOnly();
    info.angular = block_modify_property_angular(property);

    // Фиксированный список значений (переключатель, видимость, справочник).
    AcDbEvalVariantArray allowedValues;
    if (property.getAllowedValues(allowedValues) == Acad::eOk && allowedValues.length() >= 2)
    {
        info.allowedList = true;
        for (int i = 0; i < allowedValues.length(); ++i)
            info.variants.append(block_modify_property_value_text(allowedValues.at(i), info.angular));

        // Ровно два значения — булево свойство, его можно ещё и инвертировать.
        if (info.variants.length() == 2)
        {
            info.boolean = true;
            info.boolFirst = info.variants.at(0);
            info.boolSecond = info.variants.at(1);
        }
    }

    const AcDbEvalVariant currentValue = property.value();
    info.text = block_modify_property_value_text(currentValue, info.angular);

    double number = 0.0;
    bool parsed = false;
    if (info.angular)
    {
        double radians = 0.0;
        if (block_modify_eval_variant_number(currentValue, radians))
        {
            number = qRadiansToDegrees(radians);
            parsed = true;
        }
    }
    else
    {
        parsed = block_modify_parse_number(info.text, number);
    }

    const NcDbEvalVariant::Type type = property.propertyType();
    if (type == NcDbEvalVariant::kDouble || type == NcDbEvalVariant::kLong || type == NcDbEvalVariant::kShort)
    {
        info.numeric = parsed;
        info.number = number;
    }
    else if (type == NcDbEvalVariant::kString)
    {
        if (parsed)
        {
            info.numeric = true;
            info.number = number;
        }
        else if (!info.boolean)
        {
            QString first;
            QString second;
            if (block_modify_find_bool_pair(info.text, first, second))
            {
                info.boolean = true;
                info.boolFirst = first;
                info.boolSecond = second;
            }
        }
    }

    return info;
}

// Запись числового значения динамического свойства.
static bool block_modify_write_dyn_property_number(AcDbDynBlockReference& dynRef, const QString& name, double value)
{
    AcDbDynBlockReferenceProperty property;
    if (!block_modify_find_dyn_property(dynRef, name, property))
        return false;

    double stored = value;
    if (block_modify_property_angular(property) && property.propertyType() == NcDbEvalVariant::kDouble)
        stored = qDegreesToRadians(value);
    else if (property.propertyType() == NcDbEvalVariant::kDouble)
        stored = block_modify_round(value);

    switch (property.propertyType())
    {
    case NcDbEvalVariant::kDouble:
        return property.setValue(stored) == Acad::eOk;
    case NcDbEvalVariant::kLong:
        return property.setValue((long)qRound(value)) == Acad::eOk;
    case NcDbEvalVariant::kShort:
        return property.setValue((short)qRound(value)) == Acad::eOk;
    case NcDbEvalVariant::kString:
    {
        const std::wstring text = block_modify_number_text(value).toStdWString();
        return property.setValue(text.c_str()) == Acad::eOk;
    }
    default:
        return false;
    }
}

// Запись одного значения из фиксированного списка динамического свойства.
static bool block_modify_write_dyn_property_variant(AcDbDynBlockReference& dynRef, const QString& name, const QString& target)
{
    AcDbDynBlockReferenceProperty property;
    if (!block_modify_find_dyn_property(dynRef, name, property) || property.readOnly())
        return false;

    const bool angular = block_modify_property_angular(property);

    AcDbEvalVariantArray allowedValues;
    if (property.getAllowedValues(allowedValues) != Acad::eOk)
        return false;

    for (int i = 0; i < allowedValues.length(); ++i)
    {
        const AcDbEvalVariant allowed = allowedValues.at(i);
        if (QString::compare(block_modify_property_value_text(allowed, angular), target, Qt::CaseInsensitive) == 0)
            return property.setValue(allowed) == Acad::eOk;
    }

    return false;
}

// Запись булева динамического свойства: инверсия либо установка по дельте (0 — ложь, иначе истина).
static bool block_modify_write_dyn_property_bool(AcDbDynBlockReference& dynRef, const QString& name,
                                                 const QString& first, const QString& second,
                                                 int op, double delta)
{
    AcDbDynBlockReferenceProperty property;
    if (!block_modify_find_dyn_property(dynRef, name, property))
        return false;

    const bool angular = block_modify_property_angular(property);
    const QString current = block_modify_property_value_text(property.value(), angular);
    const bool wantTrue = qAbs(delta) > kBlockModifyEqualTolerance;
    const QString target = (op == BlockModifyOpSet)
        ? block_modify_bool_absolute(current, first, second, wantTrue)
        : block_modify_bool_counterpart(current, first, second);

    AcDbEvalVariantArray allowedValues;
    if (property.getAllowedValues(allowedValues) == Acad::eOk && allowedValues.length() > 0)
    {
        for (int i = 0; i < allowedValues.length(); ++i)
        {
            const AcDbEvalVariant allowed = allowedValues.at(i);
            if (QString::compare(block_modify_property_value_text(allowed, angular), target, Qt::CaseInsensitive) == 0)
                return property.setValue(allowed) == Acad::eOk;
        }

        // При инверсии, если точного соответствия нет, берём первое значение, отличное от текущего.
        if (op != BlockModifyOpSet)
        {
            for (int i = 0; i < allowedValues.length(); ++i)
            {
                const AcDbEvalVariant allowed = allowedValues.at(i);
                if (QString::compare(block_modify_property_value_text(allowed, angular), current, Qt::CaseInsensitive) != 0)
                    return property.setValue(allowed) == Acad::eOk;
            }
        }

        return false;
    }

    // Список недоступен: булево значение в числовом или строковом свойстве.
    const NcDbEvalVariant::Type type = property.propertyType();
    if (type == NcDbEvalVariant::kDouble || type == NcDbEvalVariant::kLong || type == NcDbEvalVariant::kShort)
    {
        double number = 0.0;
        if (!block_modify_parse_number(target, number))
            return false;
        return block_modify_write_dyn_property_number(dynRef, name, number);
    }

    const std::wstring text = target.toStdWString();
    return property.setValue(text.c_str()) == Acad::eOk;
}

// ---------------------------------------------------------------------------
// Сводка по выборке
// ---------------------------------------------------------------------------
// Строка поля по образцам значений всех вставок группы.
static BlockModifyField block_modify_make_field(int target, int refParam, const QString& name,
                                                const QVector<BlockModifySample>& samples)
{
    BlockModifyField field;
    field.target = target;
    field.refParam = refParam;
    field.name = name;

    int presentCount = 0;
    bool allNumeric = true;
    bool allBoolean = true;
    bool allAllowedList = true;
    bool allReadOnly = true;
    bool allAngular = true;
    bool sameText = true;
    bool sameNumber = true;
    bool sameVariants = true;
    bool firstNumberSet = false;
    double firstNumber = 0.0;
    QString firstText;
    QString boolFirst;
    QString boolSecond;
    QStringList variants;

    for (int i = 0; i < samples.length(); ++i)
    {
        const BlockModifySample& sample = samples.at(i);
        if (!sample.exists)
            continue;

        ++presentCount;
        if (!sample.numeric)
            allNumeric = false;
        if (!sample.boolean)
            allBoolean = false;
        if (!sample.allowedList)
            allAllowedList = false;
        if (sample.variants.length() < 2)
            allAllowedList = false;
        if (!sample.readOnly)
            allReadOnly = false;
        if (!sample.angular)
            allAngular = false;

        if (presentCount == 1)
        {
            firstText = sample.text;
            boolFirst = sample.boolFirst;
            boolSecond = sample.boolSecond;
            variants = sample.variants;
            firstNumber = sample.number;
            firstNumberSet = sample.numeric;
        }
        else
        {
            if (sample.text != firstText)
                sameText = false;
            if (sample.variants != variants)
                sameVariants = false;
            if (!sample.numeric || !firstNumberSet || qAbs(sample.number - firstNumber) > kBlockModifyEqualTolerance)
                sameNumber = false;
        }
    }

    if (presentCount == 0)
    {
        field.kind = BlockModifyKindText;
        field.valueText = QString::fromStdWString(L"нет значений");
        field.readOnly = true;
        return field;
    }

    field.readOnly = allReadOnly;
    field.angular = allAngular;

    if (allAllowedList && sameVariants && variants.length() >= 2)
    {
        field.allowedList = true;
        field.variants = variants;
        field.valueText = sameText ? firstText : QString::fromStdWString(L"различные");
        if (variants.length() == 2)
        {
            // Два фиксированных значения — булево, его можно инвертировать.
            field.kind = BlockModifyKindBoolean;
            field.boolFirst = variants.at(0);
            field.boolSecond = variants.at(1);
        }
        else
        {
            field.kind = BlockModifyKindList;
        }
    }
    else if (allNumeric)
    {
        field.kind = BlockModifyKindNumeric;
        field.valueText = sameNumber ? block_modify_number_text(firstNumber) : QString::fromStdWString(L"различные");
    }
    else if (allBoolean)
    {
        field.kind = BlockModifyKindBoolean;
        field.boolFirst = boolFirst;
        field.boolSecond = boolSecond;
        field.valueText = sameText ? firstText : QString::fromStdWString(L"различные");
    }
    else
    {
        // Произвольный текст не меняем.
        field.kind = BlockModifyKindText;
        field.valueText = sameText ? firstText : QString::fromStdWString(L"различные");
        field.readOnly = true;
    }

    return field;
}

// Сбор полей группы по текущему состоянию вставок.
static void block_modify_fill_group(BlockModifyGroup& group)
{
    const BlockModifyUcs ucs = block_modify_current_ucs();

    // --- Параметры вставки
    group.refParams.clear();
    for (int param = 0; param < BlockModifyParamCount; ++param)
    {
        QVector<BlockModifySample> samples;
        for (int i = 0; i < group.refs.length(); ++i)
        {
            BlockModifySample sample;

            AcDbObjectPointer<AcDbBlockReference> pRef(group.refs.at(i), AcDb::kForRead);
            if (pRef.openStatus() == Acad::eOk)
            {
                bool ok = false;
                const double value = block_modify_read_param(pRef.object(), ucs, param, ok);
                if (ok)
                {
                    sample.exists = true;
                    sample.numeric = true;
                    sample.number = value;
                    sample.text = block_modify_number_text(value);
                }
            }

            samples.append(sample);
        }

        group.refParams.append(block_modify_make_field(BlockModifyTargetReferenceParam, param,
                                                       block_modify_param_name(param), samples));
    }

    // --- Атрибуты
    QVector<QString> tags;
    for (int i = 0; i < group.refs.length(); ++i)
        block_modify_collect_attribute_tags(group.refs.at(i), tags);

    group.attributes.clear();
    for (int t = 0; t < tags.length(); ++t)
    {
        QVector<BlockModifySample> samples;
        for (int i = 0; i < group.refs.length(); ++i)
        {
            BlockModifySample sample;

            AcDbObjectPointer<AcDbBlockReference> pRef(group.refs.at(i), AcDb::kForRead);
            if (pRef.openStatus() == Acad::eOk)
                block_modify_read_attribute_sample(pRef.object(), tags.at(t), sample);

            samples.append(sample);
        }

        group.attributes.append(block_modify_make_field(BlockModifyTargetAttribute, -1, tags.at(t), samples));
    }

    // --- Динамические свойства
    QVector<QString> propertyNames;
    for (int i = 0; i < group.refs.length(); ++i)
        block_modify_collect_dyn_names(group.refs.at(i), propertyNames);

    group.dynProperties.clear();
    for (int p = 0; p < propertyNames.length(); ++p)
    {
        QVector<BlockModifySample> samples;
        for (int i = 0; i < group.refs.length(); ++i)
        {
            BlockModifySample sample;

            AcDbDynBlockReference dynRef(group.refs.at(i));
            if (dynRef.isDynamicBlock())
            {
                const BlockModifyPropertyInfo info = block_modify_read_property_info(dynRef, propertyNames.at(p));
                if (info.exists)
                {
                    sample.exists = true;
                    sample.numeric = info.numeric;
                    sample.boolean = info.boolean;
                    sample.allowedList = info.allowedList;
                    sample.readOnly = info.readOnly;
                    sample.angular = info.angular;
                    sample.number = info.number;
                    sample.text = info.text;
                    sample.boolFirst = info.boolFirst;
                    sample.boolSecond = info.boolSecond;
                    sample.variants = info.variants;
                }
            }

            samples.append(sample);
        }

        group.dynProperties.append(block_modify_make_field(BlockModifyTargetDynProperty, -1,
                                                           propertyNames.at(p), samples));
    }
}

// ---------------------------------------------------------------------------
// Выделение
// ---------------------------------------------------------------------------
// Сбор вставок блоков из набора, полученного acedSSGet.
static bool block_modify_collect_from_set(const ACHAR* mode, AcDbObjectIdArray& refs)
{
    ads_name sset;
    if (acedSSGet(mode, NULL, NULL, NULL, sset) != RTNORM)
        return false;

    NRX::Int32 length = 0;
    acedSSLength(sset, &length);

    for (NRX::Int32 i = 0; i < length; ++i)
    {
        ads_name ename;
        if (acedSSName(sset, i, ename) != RTNORM)
            continue;

        AcDbObjectId entId;
        if (acdbGetObjectId(entId, ename) != Acad::eOk)
            continue;

        AcDbObjectPointer<AcDbBlockReference> pBlk(entId, AcDb::kForRead);
        if (pBlk.openStatus() == Acad::eOk)
            refs.append(entId);
    }

    acedSSFree(sset);
    return true;
}

bool block_modify_collect_selection(AcDbObjectIdArray& refs)
{
    // Сначала предварительное выделение (pickfirst), затем интерактивный выбор.
    if (block_modify_collect_from_set(_T("_I"), refs) && refs.length() > 0)
        return true;

    return block_modify_collect_from_set(NULL, refs) && refs.length() > 0;
}

// ---------------------------------------------------------------------------
// Группировка по имени блока
// ---------------------------------------------------------------------------
bool block_modify_build_groups(const AcDbObjectIdArray& refs, QVector<BlockModifyGroup>& groups, int& anonymousSkipped)
{
    groups.clear();
    anonymousSkipped = 0;

    for (int i = 0; i < refs.length(); ++i)
    {
        QString name;
        bool anonymous = false;
        if (!block_modify_reference_name(refs.at(i), name, anonymous))
            continue;

        if (anonymous)
        {
            ++anonymousSkipped;
            continue;
        }

        int index = -1;
        for (int g = 0; g < groups.length(); ++g)
        {
            if (groups.at(g).name == name)
            {
                index = g;
                break;
            }
        }

        if (index < 0)
        {
            BlockModifyGroup group;
            group.name = name;
            groups.append(group);
            index = groups.length() - 1;
        }

        groups[index].refs.append(refs.at(i));
    }

    std::sort(groups.begin(), groups.end(), [](const BlockModifyGroup& left, const BlockModifyGroup& right)
        {
            return QString::compare(left.name, right.name, Qt::CaseInsensitive) < 0;
        });

    for (int g = 0; g < groups.length(); ++g)
        block_modify_fill_group(groups[g]);

    return groups.length() > 0;
}

// ---------------------------------------------------------------------------
// Применение операций
// ---------------------------------------------------------------------------
// Числовой результат операции над текущим значением.
static bool block_modify_apply_numeric_op(const BlockModifyField& field, double current, double& result)
{
    switch (field.op)
    {
    case BlockModifyOpAdd:
        result = current + field.delta;
        break;
    case BlockModifyOpSub:
        result = current - field.delta;
        break;
    case BlockModifyOpSet:
        result = field.delta;
        break;
    default:
        return false;
    }

    result = block_modify_round(result);
    return true;
}

int block_modify_apply_group(BlockModifyGroup& group, int& fieldsChanged, int& skipped)
{
    fieldsChanged = 0;
    skipped = 0;

    const BlockModifyUcs ucs = block_modify_current_ucs();

    QVector<BlockModifyField> fields;
    fields += group.refParams;
    fields += group.attributes;
    fields += group.dynProperties;

    int refsChanged = 0;

    for (int i = 0; i < group.refs.length(); ++i)
    {
        const AcDbObjectId id = group.refs.at(i);

        AcDbObjectPointer<AcDbBlockReference> pRef(id, AcDb::kForWrite);
        if (pRef.openStatus() != Acad::eOk)
            continue;

        bool refChanged = false;

        for (int f = 0; f < fields.length(); ++f)
        {
            const BlockModifyField& field = fields.at(f);
            if (field.op == BlockModifyOpNone || field.readOnly)
                continue;

            bool changed = false;

            switch (field.target)
            {
            case BlockModifyTargetReferenceParam:
            {
                bool ok = false;
                const double current = block_modify_read_param(pRef.object(), ucs, field.refParam, ok);
                if (!ok)
                {
                    ++skipped;
                    break;
                }

                double result = 0.0;
                if (!block_modify_apply_numeric_op(field, current, result))
                    break;

                if (block_modify_write_param(pRef.object(), ucs, field.refParam, result))
                    changed = true;
                else
                    ++skipped;
                break;
            }
            case BlockModifyTargetAttribute:
            {
                QString value;
                bool readOnly = false;
                if (!block_modify_read_attribute(pRef.object(), field.name, value, readOnly) || readOnly)
                {
                    ++skipped;
                    break;
                }

                if (field.kind == BlockModifyKindBoolean)
                {
                    const bool wantTrue = qAbs(field.delta) > kBlockModifyEqualTolerance;
                    const QString target = (field.op == BlockModifyOpSet)
                        ? block_modify_bool_absolute(value, field.boolFirst, field.boolSecond, wantTrue)
                        : block_modify_bool_counterpart(value, field.boolFirst, field.boolSecond);
                    if (block_modify_write_attribute(pRef.object(), field.name, target))
                        changed = true;
                    else
                        ++skipped;
                }
                else
                {
                    double current = 0.0;
                    if (!block_modify_parse_number(value, current))
                    {
                        ++skipped;
                        break;
                    }

                    double result = 0.0;
                    if (!block_modify_apply_numeric_op(field, current, result))
                        break;

                    if (block_modify_write_attribute(pRef.object(), field.name, block_modify_number_text(result)))
                        changed = true;
                    else
                        ++skipped;
                }
                break;
            }
            case BlockModifyTargetDynProperty:
            {
                AcDbDynBlockReference dynRef(id);
                if (!dynRef.isDynamicBlock())
                {
                    ++skipped;
                    break;
                }

                if (field.op == BlockModifyOpSet && !field.variants.isEmpty())
                {
                    if (block_modify_write_dyn_property_variant(dynRef, field.name, field.setText))
                        changed = true;
                    else
                        ++skipped;
                }
                else if (field.kind == BlockModifyKindBoolean)
                {
                    if (block_modify_write_dyn_property_bool(dynRef, field.name, field.boolFirst, field.boolSecond,
                                                         field.op, field.delta))
                        changed = true;
                    else
                        ++skipped;
                }
                else
                {
                    const BlockModifyPropertyInfo info = block_modify_read_property_info(dynRef, field.name);
                    if (!info.exists || info.readOnly || !info.numeric)
                    {
                        ++skipped;
                        break;
                    }

                    double result = 0.0;
                    if (!block_modify_apply_numeric_op(field, info.number, result))
                        break;

                    if (block_modify_write_dyn_property_number(dynRef, field.name, result))
                        changed = true;
                    else
                        ++skipped;
                }
                break;
            }
            default:
                break;
            }

            if (changed)
            {
                ++fieldsChanged;
                refChanged = true;
            }
        }

        if (refChanged)
            ++refsChanged;
    }

    // Значения в форме пересчитываются, операции сбрасываются.
    block_modify_fill_group(group);

    return refsChanged;
}

// ---------------------------------------------------------------------------
// Команда
// ---------------------------------------------------------------------------
void blocks_modify_cmd(void)
{
    AcDbObjectIdArray refs;
    if (!block_modify_collect_selection(refs))
    {
        acutPrintf(L"\nENTRO_BLOCKS_MODIFY: вставки блоков не выбраны\n");
        return;
    }

    QVector<BlockModifyGroup> groups;
    int anonymousSkipped = 0;
    if (!block_modify_build_groups(refs, groups, anonymousSkipped))
    {
        acutPrintf(L"\nENTRO_BLOCKS_MODIFY: в выборке нет вставок блоков (анонимных пропущено: %d)\n", anonymousSkipped);
        return;
    }

    if (anonymousSkipped > 0)
        acutPrintf(L"\nENTRO_BLOCKS_MODIFY: анонимных блоков пропущено: %d\n", anonymousSkipped);

    QWinWidget win(ndsw_ncadMainWnd());
    BlocksModifyForm form(&win);
    form.SetGroups(groups, anonymousSkipped);
    win.showCentered();
    form.exec();
}

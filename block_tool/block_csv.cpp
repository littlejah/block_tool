#include "stdafx.h"
#include "block_csv.h"
#include "blocks_modify_cmd.h"
#include "resbufutils.h"

#include <dbents.h>
#include <dbsymtb.h>
#include <adslib.h>
#include "acutads.h"

#include <QtMath>
#include <QFile>
#include <QMenu>
#include <QHeaderView>
#include <QSet>
#include <QTextCodec>

#include <algorithm>
#include <share.h>

// ---------------------------------------------------------------------------
// Карта колонок
// ---------------------------------------------------------------------------
// Нулевая или отрицательная ширина означает «колонок столько же, сколько полей»:
// так устроена таблица экспорта и импорт, пока файл ещё не выбран.
void BlockCsvColumnMap::reset(int fieldCount, int columnCount)
{
    int columns = columnCount;
    if (columns <= 0)
        columns = fieldCount;
    if (columns < 0)
        columns = 0;

    m_columns.resize(columns);
    for (int i = 0; i < columns; ++i)
        m_columns[i] = (i < fieldCount) ? i : -1;
}

void BlockCsvColumnMap::setColumns(const QVector<int>& columns)
{
    m_columns = columns;
}

int BlockCsvColumnMap::columnCount() const
{
    return m_columns.size();
}

int BlockCsvColumnMap::fieldAt(int column) const
{
    if (column < 0 || column >= m_columns.size())
        return -1;
    return m_columns.at(column);
}

int BlockCsvColumnMap::columnOfField(int fieldIndex) const
{
    for (int i = 0; i < m_columns.size(); ++i)
    {
        if (m_columns.at(i) == fieldIndex)
            return i;
    }
    return -1;
}

// Поле сначала снимается со всех колонок, затем ставится на выбранную.
// Прежняя роль этой колонки при этом теряется — её нужно назначить заново или сбросить карту.
void BlockCsvColumnMap::assign(int column, int fieldIndex)
{
    if (column < 0 || column >= m_columns.size() || fieldIndex < 0)
        return;

    for (int i = 0; i < m_columns.size(); ++i)
    {
        if (m_columns.at(i) == fieldIndex)
            m_columns[i] = -1;
    }
    m_columns[column] = fieldIndex;
}

void BlockCsvColumnMap::remove(int column)
{
    if (column < 0 || column >= m_columns.size())
        return;
    m_columns[column] = -1;
}

int BlockCsvColumnMap::assignedCoordinateCount(const QVector<BlockCsvField>& fields) const
{
    int count = 0;
    for (int i = 0; i < fields.size(); ++i)
    {
        const int kind = fields.at(i).kind;
        if (kind != BlockCsvFieldX && kind != BlockCsvFieldY && kind != BlockCsvFieldZ)
            continue;
        if (columnOfField(i) >= 0)
            ++count;
    }
    return count;
}

QVector<int> BlockCsvColumnMap::assignedFields() const
{
    QVector<int> result;
    for (int i = 0; i < m_columns.size(); ++i)
    {
        if (m_columns.at(i) >= 0)
            result.append(m_columns.at(i));
    }
    return result;
}

// ---------------------------------------------------------------------------
// Локальные помощники чертежа и CSV
// ---------------------------------------------------------------------------
namespace
{
    // NcString::kwszPtr может быть пустым указателем у пустой строки.
    QString block_csv_from_nc(const NcString& text)
    {
        const wchar_t* ptr = text.kwszPtr();
        if (ptr == NULL)
            return QString();
        return QString::fromWCharArray(ptr);
    }

    bool block_csv_has_field(const QVector<BlockCsvField>& fields, int kind, const QString& key)
    {
        for (int i = 0; i < fields.size(); ++i)
        {
            if (fields.at(i).kind == kind && fields.at(i).key == key)
                return true;
        }
        return false;
    }

    int block_csv_field_index(const QVector<BlockCsvField>& fields, int kind)
    {
        for (int i = 0; i < fields.size(); ++i)
        {
            if (fields.at(i).kind == kind)
                return i;
        }
        return -1;
    }

    // Фиксированное начало любой схемы. Порядок совпадает с порядком колонок по умолчанию.
    void block_csv_append_geometry(QVector<BlockCsvField>& fields)
    {
        struct Item
        {
            int kind;
            const wchar_t* title;
        };

        const Item items[] =
        {
            { BlockCsvFieldIndex, L"№" },
            { BlockCsvFieldX, L"X" },
            { BlockCsvFieldY, L"Y" },
            { BlockCsvFieldZ, L"Z" },
            { BlockCsvFieldScaleX, L"Масштаб X" },
            { BlockCsvFieldScaleY, L"Масштаб Y" },
            { BlockCsvFieldScaleZ, L"Масштаб Z" },
            { BlockCsvFieldRotation, L"Поворот" }
        };

        for (int i = 0; i < (int)(sizeof(items) / sizeof(items[0])); ++i)
        {
            BlockCsvField field;
            field.kind = items[i].kind;
            field.title = QString::fromWCharArray(items[i].title);
            fields.append(field);
        }
    }

    bool block_csv_find_block(AcDbDatabase* pDb, const QString& name, AcDbObjectId& id)
    {
        if (pDb == NULL || name.isEmpty())
            return false;

        AcDbBlockTablePointer pTable(pDb, AcDb::kForRead);
        if (pTable.openStatus() != Acad::eOk)
            return false;

        const std::wstring key = name.toStdWString();
        return pTable->getAt(key.c_str(), id) == Acad::eOk;
    }

    // Эффективное имя вставки. У динамического блока это имя определения,
    // а не анонимная оболочка *U, в которую nanoCAD превращает вставку.
    bool block_csv_reference_name(AcDbBlockReference* pRef, QString& name, AcDbObjectId& definitionId, bool& anonymous)
    {
        anonymous = false;
        definitionId = pRef->blockTableRecord();

        AcDbDynBlockReference dynRef(pRef->objectId());
        if (dynRef.isDynamicBlock())
            definitionId = dynRef.dynamicBlockTableRecord();

        AcDbBlockTableRecordPointer pBtr(definitionId, AcDb::kForRead);
        if (pBtr.openStatus() != Acad::eOk)
            return false;

        NcString ncName;
        if (pBtr->getName(ncName) != Acad::eOk)
            return false;

        name = block_csv_from_nc(ncName);
        anonymous = pBtr->isAnonymous() || name.startsWith(QLatin1Char('*'));
        return !name.isEmpty();
    }

    // Число из AcDbEvalVariant. getValue в nanoCAD не реализован, поэтому читаем resbuf,
    // а если код не числовой — текст через dxfToStr и разбор с запятой и пробелами.
    bool block_csv_variant_number(const AcDbEvalVariant& value, double& number)
    {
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
            break;
        }

        CString code;
        CString text;
        dxfToStr(&value, code, text);
        return block_modify_parse_number(QString::fromWCharArray(text), number);
    }

    // Текст значения для CSV и превью. Угол переводится из радиан в градусы.
    // Прочие числа пишутся с точностью block_modify_number_text (до 4 знаков, без хвостовых нулей).
    QString block_csv_variant_text(const AcDbEvalVariant& value, bool angular, int type)
    {
        double number = 0.0;
        if (block_csv_variant_number(value, number))
        {
            if (angular)
                return block_modify_number_text(qRadiansToDegrees(number));
            if (type == NcDbEvalVariant::kDouble || type == NcDbEvalVariant::kLong || type == NcDbEvalVariant::kShort)
                return block_modify_number_text(number);
        }

        CString code;
        CString text;
        dxfToStr(&value, code, text);
        return QString::fromWCharArray(text);
    }

    QString block_csv_property_text(const AcDbDynBlockReferenceProperty& property)
    {
        const bool angular = property.unitsType() == AcDbDynBlockReferenceProperty::kAngular;
        return block_csv_variant_text(property.value(), angular, property.propertyType());
    }

    // Имена динамических свойств одной вставки, в порядке getBlockProperties.
    // Повтор имени пропускается: у разных вставок набор обычно одинаковый, но порядок обхода может разойтись.
    void block_csv_append_dyn_fields(AcDbObjectId refId, QVector<BlockCsvField>& fields)
    {
        AcDbDynBlockReference dynRef(refId);
        if (!dynRef.isDynamicBlock())
            return;

        AcDbDynBlockReferencePropertyArray properties;
        dynRef.getBlockProperties(properties);
        for (int i = 0; i < properties.length(); ++i)
        {
            const AcDbDynBlockReferenceProperty property = properties.at(i);
            const QString name = block_csv_from_nc(property.propertyName());
            if (name.isEmpty() || block_csv_has_field(fields, BlockCsvFieldDynProp, name))
                continue;

            BlockCsvField field;
            field.kind = BlockCsvFieldDynProp;
            field.key = name;
            field.title = name;
            field.defaultText = block_csv_property_text(property);
            field.angular = property.unitsType() == AcDbDynBlockReferenceProperty::kAngular;
            field.readOnly = property.readOnly();
            fields.append(field);
        }
    }

    // Атрибуты определения в порядке следования в блоке, включая скрытые и константные.
    // tagConst/textStringConst не требуют освобождения, в отличие от tag()/textString().
    // Пустой тег и повтор тега пропускаются.
    void block_csv_read_attributes(AcDbObjectId btrId, QVector<BlockCsvField>& fields)
    {
        AcDbBlockTableRecordPointer pBtr(btrId, AcDb::kForRead);
        if (pBtr.openStatus() != Acad::eOk)
            return;

        AcDbBlockTableRecordIterator* pIterator = NULL;
        if (pBtr->newIterator(pIterator) != Acad::eOk || pIterator == NULL)
            return;

        for (; !pIterator->done(); pIterator->step())
        {
            AcDbEntity* pEnt = NULL;
            if (pIterator->getEntity(pEnt, AcDb::kForRead) != Acad::eOk || pEnt == NULL)
                continue;

            AcDbAttributeDefinition* pDef = AcDbAttributeDefinition::cast(pEnt);
            if (pDef != NULL)
            {
                const ACHAR* tag = pDef->tagConst();
                const QString key = (tag != NULL) ? QString::fromWCharArray(tag) : QString();
                if (!key.isEmpty() && !block_csv_has_field(fields, BlockCsvFieldAttribute, key))
                {
                    BlockCsvField field;
                    field.kind = BlockCsvFieldAttribute;
                    field.key = key;
                    field.title = key;
                    const ACHAR* text = pDef->textStringConst();
                    field.defaultText = (text != NULL) ? QString::fromWCharArray(text) : QString();
                    field.constant = (pDef->isConstant() == Adesk::kTrue);
                    field.invisible = (pDef->isInvisible() == Adesk::kTrue);
                    fields.append(field);
                }
            }
            pEnt->close();
        }

        delete pIterator;
    }

    // Вставка принадлежит определению, в том числе если это динамический блок и
    // blockTableRecord указывает на анонимную оболочку, а не на исходное определение.
    bool block_csv_same_definition(AcDbBlockReference* pRef, AcDbObjectId btrId)
    {
        AcDbObjectId id = pRef->blockTableRecord();
        AcDbDynBlockReference dynRef(pRef->objectId());
        if (dynRef.isDynamicBlock())
            id = dynRef.dynamicBlockTableRecord();
        return id == btrId;
    }

    // Свойства динамического блока читаются только со вставки, не с определения.
    // Вставка создаётся во временной базе и сразу стирается: значения — это значения новой вставки,
    // а не уже стоящего в чертеже блока. Вызывающий передаёт базу, которую можно менять.
    bool block_csv_sample_reference(AcDbDatabase* pDb, AcDbObjectId btrId, QVector<BlockCsvField>& fields)
    {
        AcDbBlockTableRecordPointer pModel(ACDB_MODEL_SPACE, pDb, AcDb::kForWrite);
        if (pModel.openStatus() != Acad::eOk)
            return false;

        AcDbBlockReference* pRef = new AcDbBlockReference(AcGePoint3d::kOrigin, btrId);
        AcDbObjectId refId;
        if (pModel->appendAcDbEntity(refId, pRef) != Acad::eOk)
        {
            delete pRef;
            return false;
        }

        block_csv_append_dyn_fields(refId, fields);
        pRef->erase();
        pRef->close();
        return true;
    }

    // Запасной путь, если временную вставку создать не удалось: имена и текущие значения
    // берутся с первой уже существующей вставки этого блока в модели. Это не значения
    // «по умолчанию», но набор свойств тот же.
    bool block_csv_dyn_from_existing(AcDbDatabase* pDb, AcDbObjectId btrId, QVector<BlockCsvField>& fields)
    {
        const int before = fields.size();
        AcDbBlockTableRecordPointer pModel(ACDB_MODEL_SPACE, pDb, AcDb::kForRead);
        if (pModel.openStatus() != Acad::eOk)
            return false;

        AcDbBlockTableRecordIterator* pIterator = NULL;
        if (pModel->newIterator(pIterator) != Acad::eOk || pIterator == NULL)
            return false;

        for (; !pIterator->done(); pIterator->step())
        {
            AcDbEntity* pEnt = NULL;
            if (pIterator->getEntity(pEnt, AcDb::kForRead) != Acad::eOk || pEnt == NULL)
                continue;

            AcDbBlockReference* pRef = AcDbBlockReference::cast(pEnt);
            if (pRef != NULL && block_csv_same_definition(pRef, btrId))
            {
                block_csv_append_dyn_fields(pRef->objectId(), fields);
                pEnt->close();
                break;
            }
            pEnt->close();
        }

        delete pIterator;
        return fields.size() > before;
    }

    // Определение клонируется во вспомогательную базу (no_doc), чтобы не помечать
    // чертёж пользователя изменённым и не писать внешний DWG. kDrcIgnore не затирает
    // одноимённые записи временной базы. Если клон без графа вычислений не дал свойств,
    // читается уже существующая вставка исходной базы.
    bool block_csv_read_dyn_fields(AcDbDatabase* source, AcDbObjectId sourceBtr, QVector<BlockCsvField>& fields)
    {
        const int before = fields.size();
        AcDbDatabase temp(true, true);
        AcDbObjectIdArray ids;
        ids.append(sourceBtr);
        AcDbIdMapping mapping;
        AcDbObjectId owner = temp.blockTableId();
        if (temp.wblockCloneObjects(ids, owner, mapping, AcDb::kDrcIgnore, false) == Acad::eOk)
        {
            AcDbIdPair pair;
            pair.setKey(sourceBtr);
            if (mapping.compute(pair) && !pair.value().isNull())
                block_csv_sample_reference(&temp, pair.value(), fields);
        }

        if (fields.size() == before)
            block_csv_dyn_from_existing(source, sourceBtr, fields);
        return fields.size() > before;
    }

    // Схема: геометрия, затем атрибуты определения, затем динамические свойства.
    // withDyn == false — свойства в схему не входят, даже если блок динамический.
    void block_csv_fill_schema(AcDbDatabase* pDb, AcDbObjectId btrId, bool withDyn, QVector<BlockCsvField>& fields)
    {
        fields.clear();
        block_csv_append_geometry(fields);
        block_csv_read_attributes(btrId, fields);
        if (withDyn)
            block_csv_read_dyn_fields(pDb, btrId, fields);
    }

    // Геометрия вставки в МСК, поворот в градусах. Атрибуты — как они стоят на ссылке.
    // Если у какой-то вставки свойство встретилось впервые, оно дописывается в конец схемы,
    // чтобы экспорт не потерял колонку из-за разного порядка обхода.
    void block_csv_read_instance(AcDbBlockReference* pRef, bool withDyn, BlockCsvInstance& instance, QVector<BlockCsvField>& fields)
    {
        const AcGePoint3d position = pRef->position();
        instance.x = position.x;
        instance.y = position.y;
        instance.z = position.z;

        const NcGeScale3d scale = pRef->scaleFactors();
        instance.sx = scale.sx;
        instance.sy = scale.sy;
        instance.sz = scale.sz;
        instance.rotation = qRadiansToDegrees(pRef->rotation());

        AcDbObjectIterator* pIterator = pRef->attributeIterator();
        if (pIterator != NULL)
        {
            for (; !pIterator->done(); pIterator->step())
            {
                AcDbObjectPointer<AcDbAttribute> pAttribute(pIterator->objectId(), AcDb::kForRead);
                if (pAttribute.openStatus() != Acad::eOk)
                    continue;

                const ACHAR* tag = pAttribute->tagConst();
                const QString key = (tag != NULL) ? QString::fromWCharArray(tag) : QString();
                if (key.isEmpty())
                    continue;

                const ACHAR* text = pAttribute->textStringConst();
                instance.attributes.insert(key, (text != NULL) ? QString::fromWCharArray(text) : QString());
            }
            delete pIterator;
        }

        if (!withDyn)
            return;

        AcDbDynBlockReference dynRef(pRef->objectId());
        if (!dynRef.isDynamicBlock())
            return;

        AcDbDynBlockReferencePropertyArray properties;
        dynRef.getBlockProperties(properties);
        for (int i = 0; i < properties.length(); ++i)
        {
            const AcDbDynBlockReferenceProperty property = properties.at(i);
            const QString name = block_csv_from_nc(property.propertyName());
            if (name.isEmpty())
                continue;

            instance.dynValues.insert(name, block_csv_property_text(property));
            if (!block_csv_has_field(fields, BlockCsvFieldDynProp, name))
            {
                BlockCsvField field;
                field.kind = BlockCsvFieldDynProp;
                field.key = name;
                field.title = name;
                field.defaultText = instance.dynValues.value(name);
                field.angular = property.unitsType() == AcDbDynBlockReferenceProperty::kAngular;
                field.readOnly = property.readOnly();
                fields.append(field);
            }
        }
    }

    // Пустая база без документа, затем чтение файла. _SH_DENYNO не требует
    // исключительной блокировки: файл может быть открыт в другом окне nanoCAD.
    // Вызывающий обязан удалить pDb.
    bool block_csv_open_dwg(const QString& path, AcDbDatabase*& pDb, QString& error)
    {
        pDb = new AcDbDatabase(Adesk::kFalse);
        const std::wstring file = path.toStdWString();
        if (pDb->readDwgFile(file.c_str(), _SH_DENYNO) != Acad::eOk)
        {
            delete pDb;
            pDb = NULL;
            error = QString::fromStdWString(L"Не удалось открыть файл DWG.");
            return false;
        }
        return true;
    }

    // Имена определений базы: без анонимных, без листов и без технических имён на «*».
    QStringList block_csv_collect_block_names(AcDbDatabase* pDb)
    {
        QStringList names;
        if (pDb == NULL)
            return names;

        AcDbBlockTablePointer pTable(pDb, AcDb::kForRead);
        if (pTable.openStatus() != Acad::eOk)
            return names;

        AcDbBlockTableIterator* pIterator = NULL;
        if (pTable->newIterator(pIterator) != Acad::eOk || pIterator == NULL)
            return names;

        for (; !pIterator->done(); pIterator->step())
        {
            AcDbBlockTableRecord* pRecord = NULL;
            if (pIterator->getRecord(pRecord, AcDb::kForRead) != Acad::eOk || pRecord == NULL)
                continue;

            NcString ncName;
            const bool hasName = (pRecord->getName(ncName) == Acad::eOk);
            const QString name = hasName ? block_csv_from_nc(ncName) : QString();
            const bool skip = pRecord->isAnonymous() || pRecord->isLayout() || name.startsWith(QLatin1Char('*'));
            if (!skip && hasName)
                names.append(name);
            pRecord->close();
        }

        delete pIterator;

        std::sort(names.begin(), names.end(), [](const QString& left, const QString& right)
            {
                return QString::compare(left, right, Qt::CaseInsensitive) < 0;
            });
        return names;
    }

    // Ячейка строки, назначенная полю. Пустая строка — поле выключено, колонка
    // короче этой строки или в ячейке одни пробелы.
    QString block_csv_cell(const QStringList& row, const BlockCsvColumnMap& map, int fieldIndex)
    {
        const int column = map.columnOfField(fieldIndex);
        if (column < 0 || column >= row.size())
            return QString();
        return row.at(column).trimmed();
    }

    // Запись динамического свойства из текста CSV.
    // Список допустимых значений (два и больше) сравнивается с тем же текстом, что показывается
    // в превью, без учёта регистра; произвольное число в такой список не подставляется.
    // Угловой double переводится из градусов в радианы. Свойство только для чтения не меняется.
    bool block_csv_set_dyn_text(AcDbDynBlockReference& dynRef, const QString& name, const QString& text)
    {
        AcDbDynBlockReferencePropertyArray properties;
        dynRef.getBlockProperties(properties);
        for (int i = 0; i < properties.length(); ++i)
        {
            AcDbDynBlockReferenceProperty property = properties.at(i);
            if (block_csv_from_nc(property.propertyName()) != name)
                continue;
            if (property.readOnly())
                return false;

            const bool angular = property.unitsType() == AcDbDynBlockReferenceProperty::kAngular;
            const QString wanted = text.trimmed();
            AcDbEvalVariantArray allowed;
            if (property.getAllowedValues(allowed) == Acad::eOk && allowed.length() >= 2)
            {
                for (int a = 0; a < allowed.length(); ++a)
                {
                    const AcDbEvalVariant variant = allowed.at(a);
                    const QString shown = block_csv_variant_text(variant, angular, property.propertyType());
                    if (QString::compare(shown, wanted, Qt::CaseInsensitive) == 0)
                        return property.setValue(variant) == Acad::eOk;
                }
                return false;
            }

            double number = 0.0;
            const bool numeric = block_modify_parse_number(wanted, number);
            const int type = property.propertyType();
            if (angular && numeric && type == NcDbEvalVariant::kDouble)
                return property.setValue(qDegreesToRadians(number)) == Acad::eOk;
            if (type == NcDbEvalVariant::kDouble && numeric)
                return property.setValue(number) == Acad::eOk;
            if (type == NcDbEvalVariant::kLong && numeric)
                return property.setValue((long)qRound(number)) == Acad::eOk;
            if (type == NcDbEvalVariant::kShort && numeric)
                return property.setValue((short)qRound(number)) == Acad::eOk;

            const std::wstring value = wanted.toStdWString();
            return property.setValue(value.c_str()) == Acad::eOk;
        }
        return false;
    }

    // Найти определение в текущем чертеже. Если его нет и задан DWG — клонировать одно
    // определение. kDrcIgnore оставлен на случай гонки: уже существующее имя не заменяется,
    // чтобы не переписать блоки, которые уже стоят в чертеже.
    bool block_csv_ensure_block(const QString& name, const QString& dwgPath, AcDbObjectId& btrId, QString& error)
    {
        AcDbDatabase* pDoc = acdbHostApplicationServices()->workingDatabase();
        if (pDoc == NULL)
        {
            error = QString::fromStdWString(L"Нет текущего чертежа.");
            return false;
        }

        if (block_csv_find_block(pDoc, name, btrId))
            return true;

        if (dwgPath.isEmpty())
        {
            error = QString::fromStdWString(L"Блок не найден в чертеже.");
            return false;
        }

        AcDbDatabase* pSource = NULL;
        if (!block_csv_open_dwg(dwgPath, pSource, error))
            return false;

        AcDbObjectId sourceId;
        if (!block_csv_find_block(pSource, name, sourceId))
        {
            delete pSource;
            error = QString::fromStdWString(L"В файле нет блока «") + name + QString::fromStdWString(L"».");
            return false;
        }

        AcDbObjectIdArray ids;
        ids.append(sourceId);
        AcDbIdMapping mapping;
        AcDbObjectId owner = pDoc->blockTableId();
        const Acad::ErrorStatus status = pDoc->wblockCloneObjects(ids, owner, mapping, AcDb::kDrcIgnore, false);
        delete pSource;

        if (status != Acad::eOk || !block_csv_find_block(pDoc, name, btrId))
        {
            error = QString::fromStdWString(L"Не удалось загрузить определение блока из файла.");
            return false;
        }
        return true;
    }

    // Синонимы заголовка, когда точного совпадения с подписью поля нет.
    // «X» сюда не входит: его ловит сравнение с title. Так атрибут с тегом X не
    // перехватывается синонимом раньше точного совпадения, а однобуквенный заголовок
    // всё равно находится по title геометрии.
    int block_csv_match_kind(const QString& lower)
    {
        if (lower == QString::fromStdWString(L"№") || lower == QLatin1String("#")
            || lower == QLatin1String("n") || lower == QLatin1String("no")
            || lower == QString::fromStdWString(L"номер") || lower == QString::fromStdWString(L"п/п"))
            return BlockCsvFieldIndex;
        if (lower == QString::fromStdWString(L"координата x") || lower == QString::fromStdWString(L"координата_x")
            || lower == QLatin1String("coord x") || lower == QLatin1String("coord_x"))
            return BlockCsvFieldX;
        if (lower == QString::fromStdWString(L"координата y") || lower == QString::fromStdWString(L"координата_y")
            || lower == QLatin1String("coord y") || lower == QLatin1String("coord_y"))
            return BlockCsvFieldY;
        if (lower == QString::fromStdWString(L"координата z") || lower == QString::fromStdWString(L"координата_z")
            || lower == QLatin1String("coord z") || lower == QLatin1String("coord_z"))
            return BlockCsvFieldZ;
        if (lower == QString::fromStdWString(L"масштаб x") || lower == QString::fromStdWString(L"масштаб_x")
            || lower == QLatin1String("scale x") || lower == QLatin1String("scale_x") || lower == QLatin1String("sx"))
            return BlockCsvFieldScaleX;
        if (lower == QString::fromStdWString(L"масштаб y") || lower == QString::fromStdWString(L"масштаб_y")
            || lower == QLatin1String("scale y") || lower == QLatin1String("scale_y") || lower == QLatin1String("sy"))
            return BlockCsvFieldScaleY;
        if (lower == QString::fromStdWString(L"масштаб z") || lower == QString::fromStdWString(L"масштаб_z")
            || lower == QLatin1String("scale z") || lower == QLatin1String("scale_z") || lower == QLatin1String("sz"))
            return BlockCsvFieldScaleZ;
        if (lower == QString::fromStdWString(L"поворот") || lower == QLatin1String("rotation")
            || lower == QLatin1String("rot") || lower == QString::fromStdWString(L"угол")
            || lower == QLatin1String("angle"))
            return BlockCsvFieldRotation;
        return -1;
    }

    // Какое поле схемы означает ячейка заголовка. Сначала точное имя или тег,
    // затем синоним. used не даёт назначить одно поле двум колонкам.
    int block_csv_match_field(const QString& cell, const QVector<BlockCsvField>& fields, const QSet<int>& used)
    {
        const QString text = cell.trimmed();
        if (text.isEmpty())
            return -1;

        for (int i = 0; i < fields.size(); ++i)
        {
            if (used.contains(i))
                continue;
            if (QString::compare(fields.at(i).title, text, Qt::CaseInsensitive) == 0)
                return i;
            if (!fields.at(i).key.isEmpty() && QString::compare(fields.at(i).key, text, Qt::CaseInsensitive) == 0)
                return i;
        }

        const int kind = block_csv_match_kind(text.toLower());
        if (kind < 0)
            return -1;

        for (int i = 0; i < fields.size(); ++i)
        {
            if (!used.contains(i) && fields.at(i).kind == kind)
                return i;
        }
        return -1;
    }

    // Кавычки по RFC-подобному правилу: поле берётся в кавычки, если в нём есть
    // разделитель, кавычка или перевод строки. Кавычка внутри удваивается.
    QString block_csv_escape(const QString& value, const QString& separator)
    {
        bool quote = value.contains(separator) || value.contains(QLatin1Char('"'))
            || value.contains(QLatin1Char('\n')) || value.contains(QLatin1Char('\r'));
        if (!quote)
            return value;

        QString escaped = value;
        escaped.replace(QLatin1String("\""), QLatin1String("\"\""));
        return QLatin1Char('"') + escaped + QLatin1Char('"');
    }

    // Разбор одной строки. Разделитель может быть длиннее одного символа
    // (пользовательское поле на форме). Кавычка открывает поле только в его начале.
    QStringList block_csv_split(const QString& line, const QString& separator)
    {
        QStringList cells;
        if (separator.isEmpty())
        {
            cells.append(line);
            return cells;
        }

        QString current;
        bool quoted = false;
        for (int i = 0; i < line.size(); ++i)
        {
            const QChar symbol = line.at(i);
            if (quoted)
            {
                if (symbol == QLatin1Char('"'))
                {
                    if (i + 1 < line.size() && line.at(i + 1) == QLatin1Char('"'))
                    {
                        current.append(QLatin1Char('"'));
                        ++i;
                    }
                    else
                    {
                        quoted = false;
                    }
                }
                else
                {
                    current.append(symbol);
                }
                continue;
            }

            if (symbol == QLatin1Char('"') && current.isEmpty())
            {
                quoted = true;
                continue;
            }

            if (line.mid(i, separator.size()) == separator)
            {
                cells.append(current);
                current.clear();
                i += separator.size() - 1;
                continue;
            }
            current.append(symbol);
        }

        cells.append(current);
        return cells;
    }

    // UTF-8: снимаются байты EF BB BF и символ U+FEFF, если он остался в тексте.
    // Windows-1251 берётся из кодека Qt; если кодека нет — локальная кодировка процесса.
    QString block_csv_decode(const QByteArray& bytes, bool cp1251)
    {
        QByteArray data = bytes;
        if (!cp1251 && data.size() >= 3
            && (unsigned char)data.at(0) == 0xEF
            && (unsigned char)data.at(1) == 0xBB
            && (unsigned char)data.at(2) == 0xBF)
        {
            data.remove(0, 3);
        }

        if (cp1251)
        {
            QTextCodec* codec = QTextCodec::codecForName("Windows-1251");
            if (codec != NULL)
                return codec->toUnicode(data);
            return QString::fromLocal8Bit(data);
        }

        QString text = QString::fromUtf8(data);
        if (text.startsWith(QChar(0xFEFF)))
            text.remove(0, 1);
        return text;
    }

    QByteArray block_csv_encode(const QString& text, bool cp1251)
    {
        if (cp1251)
        {
            QTextCodec* codec = QTextCodec::codecForName("Windows-1251");
            if (codec != NULL)
                return codec->fromUnicode(text);
            return text.toLocal8Bit();
        }
        return text.toUtf8();
    }
}

// ---------------------------------------------------------------------------
// Чертёж
// ---------------------------------------------------------------------------
// Комбо форм. Листы (модель, бумага) и технические имена на «*» не показываются.
QStringList block_csv_block_names()
{
    QStringList names;
    AcDbDatabase* pDb = acdbHostApplicationServices()->workingDatabase();
    if (pDb == NULL)
        return names;

    AcDbBlockTablePointer pTable(pDb, AcDb::kForRead);
    if (pTable.openStatus() != Acad::eOk)
        return names;

    AcDbBlockTableIterator* pIterator = NULL;
    if (pTable->newIterator(pIterator) != Acad::eOk || pIterator == NULL)
        return names;

    for (; !pIterator->done(); pIterator->step())
    {
        AcDbBlockTableRecord* pRecord = NULL;
        if (pIterator->getRecord(pRecord, AcDb::kForRead) != Acad::eOk || pRecord == NULL)
            continue;

        NcString ncName;
        const bool hasName = (pRecord->getName(ncName) == Acad::eOk);
        const QString name = hasName ? block_csv_from_nc(ncName) : QString();
        if (hasName && !pRecord->isAnonymous() && !pRecord->isLayout() && !name.startsWith(QLatin1Char('*')))
            names.append(name);
        pRecord->close();
    }

    delete pIterator;

    std::sort(names.begin(), names.end(), [](const QString& left, const QString& right)
        {
            return QString::compare(left, right, Qt::CaseInsensitive) < 0;
        });
    return names;
}

// Первая обычная вставка из набора pickfirst. Остальные примитивы в выделении пропускаются.
// Имя нужно только чтобы выбрать пункт комбо: экспорт всё равно берёт все вставки модели.
QString block_csv_pickfirst_name()
{
    ads_name sset;
    if (acedSSGet(_T("_I"), NULL, NULL, NULL, sset) != RTNORM)
        return QString();

    NRX::Int32 length = 0;
    acedSSLength(sset, &length);
    QString name;

    for (NRX::Int32 i = 0; i < length; ++i)
    {
        ads_name ename;
        if (acedSSName(sset, i, ename) != RTNORM)
            continue;

        AcDbObjectId id;
        if (acdbGetObjectId(id, ename) != Acad::eOk)
            continue;

        AcDbObjectPointer<AcDbBlockReference> pRef(id, AcDb::kForRead);
        if (pRef.openStatus() != Acad::eOk)
            continue;

        AcDbObjectId definitionId;
        bool anonymous = false;
        QString blockName;
        if (block_csv_reference_name(pRef.object(), blockName, definitionId, anonymous) && !anonymous)
        {
            name = blockName;
            break;
        }
    }

    acedSSFree(sset);
    return name;
}

// Схема строится до обхода, чтобы колонки были и при нуле вставок.
// Обход потом может дописать свойство, которого не было на временной вставке.
bool block_csv_prepare_export(const QString& blockName, bool withDyn,
                              QVector<BlockCsvField>& fields, QVector<BlockCsvInstance>& instances,
                              QString& error)
{
    fields.clear();
    instances.clear();

    AcDbDatabase* pDb = acdbHostApplicationServices()->workingDatabase();
    AcDbObjectId btrId;
    if (!block_csv_find_block(pDb, blockName, btrId))
    {
        error = QString::fromStdWString(L"Блок не найден в чертеже.");
        return false;
    }

    block_csv_fill_schema(pDb, btrId, withDyn, fields);

    AcDbBlockTableRecordPointer pModel(ACDB_MODEL_SPACE, pDb, AcDb::kForRead);
    if (pModel.openStatus() != Acad::eOk)
    {
        error = QString::fromStdWString(L"Не удалось открыть пространство модели.");
        return false;
    }

    AcDbBlockTableRecordIterator* pIterator = NULL;
    if (pModel->newIterator(pIterator) != Acad::eOk || pIterator == NULL)
    {
        error = QString::fromStdWString(L"Не удалось прочитать пространство модели.");
        return false;
    }

    for (; !pIterator->done(); pIterator->step())
    {
        AcDbEntity* pEnt = NULL;
        if (pIterator->getEntity(pEnt, AcDb::kForRead) != Acad::eOk || pEnt == NULL)
            continue;

        AcDbBlockReference* pRef = AcDbBlockReference::cast(pEnt);
        if (pRef == NULL || !block_csv_same_definition(pRef, btrId))
        {
            pEnt->close();
            continue;
        }

        BlockCsvInstance instance;
        block_csv_read_instance(pRef, withDyn, instance, fields);
        instances.append(instance);
        pEnt->close();
    }

    delete pIterator;
    return true;
}

bool block_csv_schema_from_drawing(const QString& blockName, bool withDyn,
                                   QVector<BlockCsvField>& fields, QString& error)
{
    fields.clear();
    AcDbDatabase* pDb = acdbHostApplicationServices()->workingDatabase();
    AcDbObjectId btrId;
    if (!block_csv_find_block(pDb, blockName, btrId))
    {
        error = QString::fromStdWString(L"Блок не найден в чертеже.");
        return false;
    }

    block_csv_fill_schema(pDb, btrId, withDyn, fields);
    return true;
}

// Список для комбо в режиме «Из файла». Несколько определений — нормальный случай.
QStringList block_csv_dwg_block_names(const QString& path, QString& error)
{
    error.clear();
    AcDbDatabase* pDb = NULL;
    if (!block_csv_open_dwg(path, pDb, error))
        return QStringList();

    const QStringList names = block_csv_collect_block_names(pDb);
    delete pDb;
    if (names.isEmpty())
        error = QString::fromStdWString(L"В файле нет именованного определения блока.");
    return names;
}

// Файл только читается. Копирование выбранного определения в чертёж происходит
// позже, в insert, и только если такого имени в чертеже ещё нет.
bool block_csv_schema_from_dwg(const QString& path, const QString& blockName, bool withDyn,
                               QVector<BlockCsvField>& fields, QString& error)
{
    fields.clear();
    if (blockName.isEmpty())
    {
        error = QString::fromStdWString(L"Не выбран блок файла.");
        return false;
    }

    AcDbDatabase* pDb = NULL;
    if (!block_csv_open_dwg(path, pDb, error))
        return false;

    AcDbObjectId btrId;
    if (!block_csv_find_block(pDb, blockName, btrId))
    {
        delete pDb;
        error = QString::fromStdWString(L"В файле нет блока «") + blockName + QString::fromStdWString(L"».");
        return false;
    }

    block_csv_fill_schema(pDb, btrId, withDyn, fields);
    delete pDb;
    return true;
}

// ---------------------------------------------------------------------------
// CSV
// ---------------------------------------------------------------------------
// Файл читается целиком и режется по \n и \r\n. Пустая строка не становится
// пустой вставкой. Кавычки разбирает block_csv_split, простой split по разделителю
// сломал бы атрибут, внутри которого есть точка с запятой.
bool block_csv_read_file(const QString& path, const QString& separator, bool cp1251,
                         QVector<QStringList>& rows, QString& error)
{
    rows.clear();
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
    {
        error = QString::fromStdWString(L"Не удалось открыть CSV.");
        return false;
    }

    const QString text = block_csv_decode(file.readAll(), cp1251);
    file.close();

    QString line;
    for (int i = 0; i <= text.size(); ++i)
    {
        const bool end = (i == text.size());
        const QChar symbol = end ? QChar() : text.at(i);
        if (!end && symbol != QLatin1Char('\n') && symbol != QLatin1Char('\r'))
        {
            line.append(symbol);
            continue;
        }

        if (symbol == QLatin1Char('\r') && i + 1 < text.size() && text.at(i + 1) == QLatin1Char('\n'))
            ++i;

        if (!line.isEmpty())
            rows.append(block_csv_split(line, separator));
        line.clear();
        if (end)
            break;
    }
    return true;
}

// Два и больше узнанных заголовка — порог как в ImportElementsDialog::DetectHeader:
// одного случайного совпадения («X» в данных) недостаточно, чтобы съесть первую строку.
// Ширина карты после заголовка не уже самой широкой строки файла, иначе хвост CSV пропадёт.
void block_csv_assign_columns(QVector<QStringList>& rows, const QVector<BlockCsvField>& fields, BlockCsvColumnMap& map)
{
    int width = 0;
    for (int i = 0; i < rows.size(); ++i)
        width = qMax(width, rows.at(i).size());

    if (rows.isEmpty())
    {
        map.reset(fields.size(), 0);
        return;
    }

    QSet<int> used;
    QVector<int> detected(rows.first().size(), -1);
    int matches = 0;
    for (int column = 0; column < rows.first().size(); ++column)
    {
        const int field = block_csv_match_field(rows.first().at(column), fields, used);
        if (field < 0)
            continue;
        detected[column] = field;
        used.insert(field);
        ++matches;
    }

    if (matches >= 2)
    {
        rows.removeFirst();
        while (detected.size() < width)
            detected.append(-1);
        map.setColumns(detected);
        return;
    }

    map.reset(fields.size(), width > 0 ? width : 0);
}

// Выключенная колонка показывает свой номер, как необработанная колонка в диалоге импорта элементов.
QString block_csv_column_title(const BlockCsvColumnMap& map, const QVector<BlockCsvField>& fields, int column)
{
    const int field = map.fieldAt(column);
    if (field >= 0 && field < fields.size())
        return fields.at(field).title;
    return QString::number(column + 1);
}

QString block_csv_instance_text(const BlockCsvInstance& instance, const BlockCsvField& field, int rowNumber)
{
    switch (field.kind)
    {
    case BlockCsvFieldIndex:
        return QString::number(rowNumber);
    case BlockCsvFieldX:
        return block_modify_number_text(instance.x);
    case BlockCsvFieldY:
        return block_modify_number_text(instance.y);
    case BlockCsvFieldZ:
        return block_modify_number_text(instance.z);
    case BlockCsvFieldScaleX:
        return block_modify_number_text(instance.sx);
    case BlockCsvFieldScaleY:
        return block_modify_number_text(instance.sy);
    case BlockCsvFieldScaleZ:
        return block_modify_number_text(instance.sz);
    case BlockCsvFieldRotation:
        return block_modify_number_text(instance.rotation);
    case BlockCsvFieldAttribute:
        if (instance.attributes.contains(field.key))
            return instance.attributes.value(field.key);
        return field.defaultText;
    case BlockCsvFieldDynProp:
        return instance.dynValues.value(field.key);
    default:
        return QString();
    }
}

// Меню строится заново при каждом щелчке: состав полей зависит от блока и флажка свойств.
// data пункта: индекс поля, -2 «Убрать», -3 «Сброс». Сброс сохраняет текущее число колонок,
// чтобы у импорта ширина осталась шириной файла, а не сжалась до числа полей.
bool block_csv_header_menu(QWidget* parent, QHeaderView* header, const QPoint& pos,
                           BlockCsvColumnMap& map, const QVector<BlockCsvField>& fields)
{
    Q_UNUSED(parent);
    if (header == NULL || fields.isEmpty())
        return false;

    const int column = header->logicalIndexAt(pos);
    if (column < 0 || column >= map.columnCount())
        return false;

    QMenu menu(header);
    for (int i = 0; i < fields.size(); ++i)
    {
        QAction* action = menu.addAction(fields.at(i).title);
        action->setCheckable(true);
        action->setChecked(map.fieldAt(column) == i);
        action->setData(i);
    }
    menu.addSeparator();
    QAction* removeAction = menu.addAction(QString::fromStdWString(L"Убрать"));
    removeAction->setData(-2);
    QAction* resetAction = menu.addAction(QString::fromStdWString(L"Сброс колонок"));
    resetAction->setData(-3);

    QAction* chosen = menu.exec(header->mapToGlobal(pos));
    if (chosen == NULL)
        return false;

    const int id = chosen->data().toInt();
    if (id == -3)
    {
        const int width = map.columnCount() > 0 ? map.columnCount() : fields.size();
        map.reset(fields.size(), width);
    }
    else if (id == -2)
    {
        map.remove(column);
    }
    else
    {
        map.assign(column, id);
    }
    return true;
}

// Разбор строк данных в параметры вставки и ячейки превью.
// Координата считается заданной, только если колонка назначена и ячейка — число
// (запятая, точка и пробелы между разрядами принимает block_modify_parse_number).
// Неназначенная координата тихо становится 0 и в порог «две координаты» не входит.
// Неназначенный масштаб — 1, поворот — 0. Пустой атрибут: текст определения и keepDefault,
// в хеш записи он не кладётся. Константный атрибут в хеш не кладётся даже с текстом из CSV.
// Пустое или доступное только для чтения свойство тоже не кладётся: у вставки останется своё значение.
void block_csv_build_import_rows(const QVector<QStringList>& rows, const QVector<BlockCsvField>& fields,
                                 const BlockCsvColumnMap& map, QVector<BlockCsvImportRow>& result)
{
    result.clear();
    result.reserve(rows.size());

    for (int r = 0; r < rows.size(); ++r)
    {
        const QStringList& cells = rows.at(r);
        BlockCsvImportRow row;
        row.preview.resize(fields.size());
        int parsedCoords = 0;

        for (int f = 0; f < fields.size(); ++f)
        {
            const BlockCsvField& field = fields.at(f);
            const QString cell = block_csv_cell(cells, map, f);
            BlockCsvPreviewCell preview;
            double number = 0.0;
            const bool parsed = !cell.isEmpty() && block_modify_parse_number(cell, number);
            const bool mapped = map.columnOfField(f) >= 0;

            switch (field.kind)
            {
            case BlockCsvFieldIndex:
                preview.text = QString::number(r + 1);
                break;
            case BlockCsvFieldX:
            case BlockCsvFieldY:
            case BlockCsvFieldZ:
                if (parsed)
                {
                    ++parsedCoords;
                    preview.text = block_modify_number_text(number);
                    if (field.kind == BlockCsvFieldX)
                        row.x = number;
                    else if (field.kind == BlockCsvFieldY)
                        row.y = number;
                    else
                        row.z = number;
                }
                else if (!mapped)
                {
                    preview.text = block_modify_number_text(0.0);
                }
                else
                {
                    preview.text = cell;
                }
                break;
            case BlockCsvFieldScaleX:
            case BlockCsvFieldScaleY:
            case BlockCsvFieldScaleZ:
                if (parsed)
                    preview.text = block_modify_number_text(number);
                else if (!mapped || cell.isEmpty())
                    preview.text = block_modify_number_text(1.0);
                else
                    preview.text = cell;
                if (field.kind == BlockCsvFieldScaleX)
                    row.sx = parsed ? number : 1.0;
                else if (field.kind == BlockCsvFieldScaleY)
                    row.sy = parsed ? number : 1.0;
                else
                    row.sz = parsed ? number : 1.0;
                break;
            case BlockCsvFieldRotation:
                if (parsed)
                    preview.text = block_modify_number_text(number);
                else if (!mapped || cell.isEmpty())
                    preview.text = block_modify_number_text(0.0);
                else
                    preview.text = cell;
                row.rotation = parsed ? number : 0.0;
                break;
            case BlockCsvFieldAttribute:
                if (cell.isEmpty())
                {
                    preview.text = field.defaultText;
                    preview.keepDefault = true;
                }
                else
                {
                    preview.text = cell;
                    if (!field.constant)
                        row.attributes.insert(field.key, cell);
                }
                break;
            case BlockCsvFieldDynProp:
                preview.text = cell.isEmpty() ? field.defaultText : cell;
                if (!cell.isEmpty() && !field.readOnly)
                    row.dynValues.insert(field.key, cell);
                break;
            default:
                break;
            }

            row.preview[f] = preview;
        }

        row.accepted = (parsedCoords >= 2);
        result.append(row);
    }
}

// Порядок колонок файла — порядок назначенных колонок таблицы, не исходный порядок схемы.
// Поэтому перенос поля в другую колонку меняет и превью, и CSV. Перевод строки \r\n — для Excel.
bool block_csv_write_file(const QString& path, const QString& separator, bool cp1251,
                          const QVector<BlockCsvField>& fields, const BlockCsvColumnMap& map,
                          const QVector<BlockCsvInstance>& instances, QString& error)
{
    const QVector<int> columns = map.assignedFields();
    if (columns.isEmpty())
    {
        error = QString::fromStdWString(L"Не назначена ни одна колонка.");
        return false;
    }

    QString body;
    QStringList header;
    for (int i = 0; i < columns.size(); ++i)
    {
        const int field = columns.at(i);
        const QString title = (field >= 0 && field < fields.size()) ? fields.at(field).title : QString::number(i + 1);
        header.append(block_csv_escape(title, separator));
    }
    body += header.join(separator);
    body += QLatin1String("\r\n");

    for (int r = 0; r < instances.size(); ++r)
    {
        QStringList cells;
        for (int i = 0; i < columns.size(); ++i)
        {
            const int field = columns.at(i);
            QString text;
            if (field >= 0 && field < fields.size())
                text = block_csv_instance_text(instances.at(r), fields.at(field), r + 1);
            cells.append(block_csv_escape(text, separator));
        }
        body += cells.join(separator);
        body += QLatin1String("\r\n");
    }

    QFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate))
    {
        error = QString::fromStdWString(L"Не удалось записать CSV.");
        return false;
    }

    if (!cp1251)
        file.write("\xEF\xBB\xBF");
    file.write(block_csv_encode(body, cp1251));
    file.close();
    return true;
}

// Вставки создаются только для accepted-строк. Определение открыто на чтение на всё время цикла,
// модель — на запись. Атрибуты ссылки собираются из определений: setAttributeFromBlock переносит
// положение и текст, скрытость копируется отдельно. Константные определения в ссылку не попадают,
// они и так нарисованы внутри блока. Пустой атрибут не получает setTextString и сохраняет текст
// определения. Динамические свойства ставятся после того, как ссылка уже в базе: без objectId
// AcDbDynBlockReference свойства не отдаёт.
bool block_csv_insert_rows(const QString& blockName, const QString& dwgPath,
                           const QVector<BlockCsvImportRow>& rows,
                           int& inserted, int& skipped, QString& error)
{
    inserted = 0;
    skipped = 0;

    int accepted = 0;
    for (int i = 0; i < rows.size(); ++i)
    {
        if (rows.at(i).accepted)
            ++accepted;
        else
            ++skipped;
    }

    if (accepted == 0)
    {
        error = QString::fromStdWString(L"Нет строк, в которых заданы хотя бы две координаты.");
        return false;
    }

    AcDbObjectId btrId;
    if (!block_csv_ensure_block(blockName, dwgPath, btrId, error))
        return false;

    AcDbDatabase* pDb = acdbHostApplicationServices()->workingDatabase();
    AcDbBlockTableRecordPointer pModel(ACDB_MODEL_SPACE, pDb, AcDb::kForWrite);
    AcDbBlockTableRecordPointer pDef(btrId, AcDb::kForRead);
    if (pModel.openStatus() != Acad::eOk || pDef.openStatus() != Acad::eOk)
    {
        error = QString::fromStdWString(L"Не удалось открыть блок или пространство модели.");
        return false;
    }

    for (int r = 0; r < rows.size(); ++r)
    {
        const BlockCsvImportRow& row = rows.at(r);
        if (!row.accepted)
            continue;

        AcDbBlockReference* pRef = new AcDbBlockReference(AcGePoint3d(row.x, row.y, row.z), btrId);
        pRef->setDatabaseDefaults(pDb);
        pRef->setRotation(qDegreesToRadians(row.rotation));
        NcGeScale3d scale;
        scale.sx = row.sx;
        scale.sy = row.sy;
        scale.sz = row.sz;
        pRef->setScaleFactors(scale);

        AcDbObjectId refId;
        if (pModel->appendAcDbEntity(refId, pRef) != Acad::eOk)
        {
            delete pRef;
            ++skipped;
            continue;
        }

        AcDbBlockTableRecordIterator* pIterator = NULL;
        if (pDef->newIterator(pIterator) == Acad::eOk && pIterator != NULL)
        {
            for (; !pIterator->done(); pIterator->step())
            {
                AcDbEntity* pEnt = NULL;
                if (pIterator->getEntity(pEnt, AcDb::kForRead) != Acad::eOk || pEnt == NULL)
                    continue;

                AcDbAttributeDefinition* pAttdef = AcDbAttributeDefinition::cast(pEnt);
                if (pAttdef != NULL && pAttdef->isConstant() != Adesk::kTrue)
                {
                    const ACHAR* tag = pAttdef->tagConst();
                    const QString key = (tag != NULL) ? QString::fromWCharArray(tag) : QString();
                    AcDbAttribute* pAtt = new AcDbAttribute();
                    pAtt->setPropertiesFrom(pAttdef);
                    pAtt->setInvisible(pAttdef->isInvisible());
                    pAtt->setAttributeFromBlock(pAttdef, pRef->blockTransform());
                    if (!key.isEmpty())
                        pAtt->setTag(key.toStdWString().c_str());
                    if (row.attributes.contains(key))
                    {
                        const std::wstring value = row.attributes.value(key).toStdWString();
                        pAtt->setTextString(value.c_str());
                    }

                    AcDbObjectId attId;
                    if (pRef->appendAttribute(attId, pAtt) == Acad::eOk)
                        pAtt->close();
                    else
                        delete pAtt;
                }
                pEnt->close();
            }
            delete pIterator;
        }

        if (!row.dynValues.isEmpty())
        {
            AcDbDynBlockReference dynRef(refId);
            if (dynRef.isDynamicBlock())
            {
                const QList<QString> keys = row.dynValues.keys();
                for (int k = 0; k < keys.size(); ++k)
                    block_csv_set_dyn_text(dynRef, keys.at(k), row.dynValues.value(keys.at(k)));
            }
        }

        pRef->close();
        ++inserted;
    }

    return true;
}

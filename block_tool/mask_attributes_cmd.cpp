#include "stdafx.h"
#include "mask_attributes_cmd.h"

// --- Маска фона атрибутов блока ---
// Общая логика для mask_attributes() / mask_attributes(id, mask) / invert_mask().
// Сдвиг выполняется только при первой конвертации однострочного атрибута в MText:
// уже многострочный атрибут (isMTextAttribute) не перемещается.

// Угол поворота текущей ПСК: сдвиг маски идёт перпендикулярно оси X чертежа.
static void get_ucs_rotation_angle(double& rotationAngle)
{
    rotationAngle = 0.0;
    AcGeMatrix3d mat;
    if (acedGetCurrentUCS(mat) == Acad::eOk)
    {
        AcGePoint3d origin;
        AcGeVector3d xAxis, yAxis, zAxis;
        mat.getCoordSystem(origin, xAxis, yAxis, zAxis);
        rotationAngle = atan2(xAxis.y, xAxis.x);
    }
}

// Матрица сдвига текста относительно точки привязки (верх/низ),
// с учётом поворота ПСК и масштаба вставки блока.
static AcGeMatrix3d attribute_mask_move_matrix(AcDbMText::AttachmentPoint attach,
                                              double rotationAngle,
                                              double scale,
                                              double offset)
{
    AcGeMatrix3d move_mat;
    if ((attach == AcDbMText::AttachmentPoint::kBottomAlign) ||
        (attach == AcDbMText::AttachmentPoint::kBottomCenter) ||
        (attach == AcDbMText::AttachmentPoint::kBottomFit) ||
        (attach == AcDbMText::AttachmentPoint::kBottomLeft) ||
        (attach == AcDbMText::AttachmentPoint::kBottomMid) ||
        (attach == AcDbMText::AttachmentPoint::kBottomRight))
    {
        double dx = -offset * sin(rotationAngle) * scale;
        double dy = offset * cos(rotationAngle) * scale;
        move_mat = move_mat.translation(AcGeVector3d(dx, dy, 0));
    }
    if ((attach == AcDbMText::AttachmentPoint::kTopAlign) ||
        (attach == AcDbMText::AttachmentPoint::kTopCenter) ||
        (attach == AcDbMText::AttachmentPoint::kTopFit) ||
        (attach == AcDbMText::AttachmentPoint::kTopLeft) ||
        (attach == AcDbMText::AttachmentPoint::kTopMid) ||
        (attach == AcDbMText::AttachmentPoint::kTopRight))
    {
        double dx = offset * sin(rotationAngle) * scale;
        double dy = -offset * cos(rotationAngle) * scale;
        move_mat = move_mat.translation(AcGeVector3d(dx, dy, 0));
    }
    return move_mat;
}

// Применить или снять маску у одного атрибута.
// alreadyMultiline снимается ДО convertIntoMTextAttribute: после конвертации
// isMTextAttribute() всегда true, и повторный запуск иначе снова сдвинул бы текст.
static void apply_attribute_mask(AcDbAttribute* pAttribute,
                                 bool mask,
                                 double rotationAngle,
                                 double scale,
                                 double offset)
{
    if (pAttribute == nullptr || pAttribute->isInvisible())
        return;

    const bool alreadyMultiline = (pAttribute->isMTextAttribute() == Adesk::kTrue);

    if (mask)
    {
        // Фон можно ставить только у MText-атрибута
        if (!alreadyMultiline)
            pAttribute->convertIntoMTextAttribute();

        AcDbMText* pText = pAttribute->getMTextAttribute();
        if (pText == nullptr)
            return;

        AcGeMatrix3d move_mat;
        if (!alreadyMultiline)
            move_mat = attribute_mask_move_matrix(pText->attachment(), rotationAngle, scale, offset);

        pText->setBackgroundFill(true);
        pText->setBackgroundScaleFactor(1.1);
        pText->setUseBackgroundColor(true);
        pAttribute->setMTextAttribute(pText);
        // Сдвиг только при первой конвертации в многострочный
        if (!alreadyMultiline)
            pAttribute->transformBy(move_mat);
        pText->close();
        return;
    }

    // Снятие маски: у однострочного фона нет, позицию не трогаем
    if (!alreadyMultiline)
        return;

    AcDbMText* pText = pAttribute->getMTextAttribute();
    if (pText == nullptr)
        return;

    pText->setBackgroundFill(false);
    pAttribute->setMTextAttribute(pText);
    pText->close();
}

// Обработка всех атрибутов одной вставки блока.
// invert == true: для каждого видимого атрибута invert по текущему backgroundFillOn();
// однострочный считается без маски, инверсия включает её.
static bool process_block_attributes_mask(AcDbObjectId& blockid, bool mask, bool invert)
{
    double rotationAngle = 0.0;
    get_ucs_rotation_angle(rotationAngle);

    AcDbObjectPointer<AcDbBlockReference> pBlockReference(blockid, AcDb::kForRead);
    if (pBlockReference.openStatus() != Acad::eOk)
        return false;

    const double scale = pBlockReference->scaleFactors().sx;
    AcDbObjectIterator* pAttributeIterator = pBlockReference->attributeIterator();
    if (pAttributeIterator == nullptr)
        return false;

    for (; !pAttributeIterator->done(); pAttributeIterator->step())
    {
        AcDbObjectPointer<AcDbAttribute> pAttribute(pAttributeIterator->objectId(), AcDb::kForWrite);
        if (pAttribute.openStatus() != Acad::eOk)
            continue;

        bool applyMask = mask;
        if (invert)
        {
            // По умолчанию включаем маску (атрибут ещё не MText / фон выключен)
            applyMask = true;
            if (!pAttribute->isInvisible() && pAttribute->isMTextAttribute())
            {
                AcDbMText* pText = pAttribute->getMTextAttribute();
                if (pText != nullptr)
                {
                    applyMask = (pText->backgroundFillOn() != Adesk::kTrue);
                    pText->close();
                }
            }
        }

        apply_attribute_mask(pAttribute, applyMask, rotationAngle, scale, kMaskAttributeOffset);
        pAttribute->close();
    }
    delete pAttributeIterator;
    return true;
}

// Старое поведение: включить маску у видимых атрибутов всех блоков модели.
static void mask_attributes_all_model_blocks(void)
{
    AcGeMatrix3d mat;
    double rotationAngle = 0;
    double offset = 0.4;
    if (acedGetCurrentUCS(mat) == Acad::eOk)
    {
        AcGePoint3d origin;
        AcGeVector3d xAxis, yAxis, zAxis;
        mat.getCoordSystem(origin, xAxis, yAxis, zAxis);
        rotationAngle = atan2(xAxis.y, xAxis.x);
    }

    AcDbDatabase* pDb = acdbHostApplicationServices()->workingDatabase();
    assert(pDb);
    AcDbBlockTableRecordPointer pModelSpace(ACDB_MODEL_SPACE, pDb, AcDb::kForRead);
    assert(pModelSpace.openStatus() == Acad::eOk);
    AcDbBlockTableRecordIterator* pIterator;

    pModelSpace->newIterator(pIterator);
    for (; !pIterator->done(); pIterator->step())
    {
        AcDbObjectId id;
        pIterator->getEntityId(id);
        AcDbObjectPointer<AcDbBlockReference> pBlockReference(id, AcDb::kForRead);
        if (pBlockReference.openStatus() != Acad::eOk)
        {
            continue;
        }
        AcDbDynBlockReference dynBlk(id);

        AcDbBlockTableRecordPointer pBTR(dynBlk.dynamicBlockTableRecord(), AcDb::kForRead);
        if (pBTR.openStatus() == Acad::eOk)
        {
            const ACHAR* blkName = NULL;
            pBTR->getName(blkName);
            NcGeScale3d scale3d = pBlockReference->scaleFactors();
            double scale = scale3d.sx;

            AcDbObjectIterator* pAttributeIterator = NULL;
            pAttributeIterator = pBlockReference->attributeIterator();
            for (; !pAttributeIterator->done(); pAttributeIterator->step())
            {
                AcDbObjectId attributeId = pAttributeIterator->objectId();
                AcDbObjectPointer<AcDbAttribute> pAttribute(attributeId, AcDb::kForWrite);
                if (pAttribute.openStatus() == Acad::eOk)
                {
                    if (!pAttribute->isInvisible())
                    {
                        // Уже многострочные не сдвигаются — см. apply_attribute_mask()
                        apply_attribute_mask(pAttribute, true, rotationAngle, scale, offset);
                    }

                    pAttribute->close();
                }
            }

            delete pAttributeIterator;
        }
    }
    delete pIterator;
}

// Собрать вставки блоков из текущего (implied) выделения pickfirst.
static void collect_implied_selected_blocks(AcDbObjectIdArray& selectedBlocks)
{
    ads_name sset;
    if (acedSSGet(_T("_I"), NULL, NULL, NULL, sset) != RTNORM)
        return;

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
            selectedBlocks.append(entId);
    }
    acedSSFree(sset);
}

// Нет выделенных блоков — маска на всю модель.
// Есть выделенные вставки — запрос Установить/Снять/Инвертировать только для них.
void mask_attributes(void)
{
    AcDbObjectIdArray selectedBlocks;
    collect_implied_selected_blocks(selectedBlocks);

    if (selectedBlocks.isEmpty())
    {
        mask_attributes_all_model_blocks();
        return;
    }

    acedInitGet(0, L"Установить Снять Инвертировать _ Set Remove Invert");
    ACHAR kword[255] = { 0 };
    const int res = acedGetKword(
        L"Маска [Установить/Снять/Инвертировать] <Установить>: ",
        kword);

    if (res == RTCAN)
        return;

    enum MaskAction { MaskOn, MaskOff, MaskInvert };
    MaskAction action = MaskOn;
    if (res == RTNORM)
    {
        if (_tcscmp(kword, L"Remove") == 0)
            action = MaskOff;
        else if (_tcscmp(kword, L"Invert") == 0)
            action = MaskInvert;
    }

    for (int i = 0; i < selectedBlocks.length(); ++i)
    {
        AcDbObjectId id = selectedBlocks.at(i);
        if (action == MaskOn)
            mask_attributes(id, true);
        else if (action == MaskOff)
            mask_attributes(id, false);
        else
            invert_mask(id);
    }
}

// Установка/снятие маски атрибутов одной вставки (blockid — AcDbBlockReference).
bool mask_attributes(AcDbObjectId& blockid, bool mask)
{
    return process_block_attributes_mask(blockid, mask, false);
}

// Инверсия маски каждого видимого атрибута вставки.
bool invert_mask(AcDbObjectId& blockid)
{
    return process_block_attributes_mask(blockid, false, true);
}

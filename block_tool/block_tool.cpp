#include "stdafx.h"
#include "blocks_modify_cmd.h"
#include "mask_attributes_cmd.h"
#include "blocks_export_cmd.h"
#include "blocks_import_cmd.h"

#include <rxregsvc.h>
#include <aced.h>

// Группа команд отдельного модуля, чтобы выгрузка не снимала команды test_qt.
static const wchar_t* kBlockToolGroup = L"ENTROTOOLS";

static void block_tool_init(void)
{
    acedRegCmds->addCommand(kBlockToolGroup,
                            L"_ENTROTOOLS_BLOCKS_MODIFY",
                            L"ENTROTOOLS_BLOCKS_MODIFY",
                            ACRX_CMD_TRANSPARENT | ACRX_CMD_USEPICKSET,
                            blocks_modify_cmd);
    acedRegCmds->addCommand(kBlockToolGroup,
                            L"_ENTROTOOLS_MASK_ATTRIBUTES",
                            L"ENTROTOOLS_MASK_ATTRIBUTES",
                            ACRX_CMD_TRANSPARENT | ACRX_CMD_USEPICKSET,
                            mask_attributes);
    acedRegCmds->addCommand(kBlockToolGroup,
                            L"_ENTROTOOLS_BLOCKS_EXPORT",
                            L"ENTROTOOLS_BLOCKS_EXPORT",
                            ACRX_CMD_TRANSPARENT | ACRX_CMD_USEPICKSET,
                            blocks_export_cmd);
    acedRegCmds->addCommand(kBlockToolGroup,
                            L"_ENTROTOOLS_BLOCKS_IMPORT",
                            L"ENTROTOOLS_BLOCKS_IMPORT",
                            ACRX_CMD_TRANSPARENT | ACRX_CMD_USEPICKSET,
                            blocks_import_cmd);
}

static void block_tool_unload(void)
{
    acedRegCmds->removeGroup(kBlockToolGroup);
}

extern "C" __declspec(dllexport) AcRx::AppRetCode
acrxEntryPoint(AcRx::AppMsgCode msg, void* appId)
{
    switch (msg)
    {
    case AcRx::kInitAppMsg:
        acrxDynamicLinker->unlockApplication(appId);
        acrxDynamicLinker->registerAppMDIAware(appId);
        block_tool_init();
        break;
    case AcRx::kUnloadAppMsg:
        block_tool_unload();
        break;
    default:
        break;
    }

    return AcRx::kRetOK;
}

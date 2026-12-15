#include "stdafx.h"
#include "blocks_import_cmd.h"
#include "BlocksImportForm.h"
#include "block_csv.h"
#include "hostQt.h"

// То же правило предвыделения, что у экспорта. Источник определения (чертёж или DWG)
// пользователь выбирает уже в диалоге.
void blocks_import_cmd(void)
{
    const QString selected = block_csv_pickfirst_name();
    QWinWidget win(ndsw_ncadMainWnd());
    BlocksImportForm form(selected, &win);
    win.showCentered();
    form.exec();
}

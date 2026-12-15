#include "stdafx.h"
#include "blocks_export_cmd.h"
#include "BlocksExportForm.h"
#include "block_csv.h"
#include "hostQt.h"

// Команда прозрачная и с pickfirst: выделенная вставка только выбирает имя в комбо.
// Экспортируются все вставки этого имени в пространстве модели, не только выделение.
void blocks_export_cmd(void)
{
    const QString selected = block_csv_pickfirst_name();
    QWinWidget win(ndsw_ncadMainWnd());
    BlocksExportForm form(selected, &win);
    win.showCentered();
    form.exec();
}

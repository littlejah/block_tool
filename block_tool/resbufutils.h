// 2024, ООО «ЭНТРО».  ENTRO LLC
// 
// Автор: Козлов Д.Б.  Author: Kozlov.D.B.
// e-mail: littlejah@gmail.com
// 
// Описание модуля:
// 
// Утилиты для работы с resbuf  (на примере ObjectArx)
// 
// Module description:
// Tools for working with resbuf (base on ObjectArx Example)
// 
// 
// Данное программное обеспечение защищено в соответствии с законодательством
// Российской Федерации об интеллектуальной собственности и международными
// правовыми актами.
// 
// Используя данное программное обеспечение,  его документацию и
// сопроводительные материалы вы соглашаетесь с условиями использования,
// указанными выше. 
//



#ifndef RESBUFUTILS
#define RESBUFUTILS


#include "StdAfx.h"
#include "hostUI.h"
#include "hostQt.h"
#include "nrxgate/nc2ac.h"




int dxfCodeToDataType(int resType);


/**********************************************************************
**
**  bytesToHexStr:
**
**  **jma
**
*****************************************/

// Unicode: Leaving as char type because it is a buffer
LPCTSTR bytesToHexStr(char* buffer, int len, CString& hexStr);


void dxfToStr(const AcDbEvalVariant* rb, CString& dxfCodeStr, CString& valueStr);

#endif // !RESBUFUTILS
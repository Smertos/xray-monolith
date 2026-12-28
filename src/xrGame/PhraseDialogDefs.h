#pragma once

#ifndef XR_MODULES
#include "../xrCore/intrusive_ptr.h"
#endif

class CPhraseDialog;

typedef intrusive_ptr<CPhraseDialog> DIALOG_SHARED_PTR;

#include "PhraseDialog.h"
#ifndef XR_MODULES
#include "ui/UI3tButton.h"
#endif

DEFINE_VECTOR(shared_str, DIALOG_ID_VECTOR, DIALOG_ID_IT);
DEFINE_VECTOR(CUI3tButton*, ButtonVector, ButtonVec_IT);
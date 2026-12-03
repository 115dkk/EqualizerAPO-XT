/*
	This file is part of EqualizerAPO-XT.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/
#include "VstPluginLibrary.h"
#ifdef EAPO_HOST_PREVIEW
#include "Editor/preview/PhoneShotsVst.h"
#endif

VstPluginLibrary* vstPluginLibrary()
{
#ifdef EAPO_HOST_PREVIEW
	// The phone gallery's staged library; nullptr unless it staged one.
	return PhoneShotsVst::library();
#else
	return nullptr;
#endif
}

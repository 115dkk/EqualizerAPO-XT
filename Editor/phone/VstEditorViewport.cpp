/*
	This file is part of EqualizerAPO-XT.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/
#include "VstEditorViewport.h"

#include <algorithm>

// The nearest position to wanted that keeps the picture inside its edges. An
// editor smaller than the view is centred. A menu beyond the editor can be
// scrolled to as well.
double VstEditorViewport::Axis::clamped(double wanted, double scale) const
{
	const double room = view - editor * scale;
	const double high = room >= 0.0 ? room / 2.0 : 0.0;
	double low = room >= 0.0 ? room / 2.0 : room;
	if (canvas > editor)
		low = std::min(low, view - canvas * scale);
	return std::clamp(wanted, low, high);
}

// rest, or as far beyond it as showing the menu takes.
double VstEditorViewport::Axis::revealing(double scale) const
{
	if (canvas <= editor || rest + canvas * scale <= view)
		return rest;
	return std::min(rest, std::max(view - canvas * scale, -pressed * scale));
}

bool VstEditorViewport::empty() const
{
	return x_.view <= 0.0 || y_.view <= 0.0 || x_.editor <= 0.0 || y_.editor <= 0.0;
}

double VstEditorViewport::fittedScale() const
{
	return std::min({ x_.view / x_.editor, y_.view / y_.editor, FittedPixels / ratio_ });
}

double VstEditorViewport::largestScale() const
{
	return std::max(fittedScale(), LargestPixels / ratio_);
}

void VstEditorViewport::place()
{
	if (empty() || held_)
		return;
	const double fitted = fittedScale();
	if (scale_ <= fitted)
		fit_ = true;
	scale_ = fit_ ? fitted : std::min(scale_, largestScale());
	const bool menu = x_.canvas > x_.editor || y_.canvas > y_.editor;
	if (!menu)
		moved_ = false;
	for (Axis* axis : { &x_, &y_ })
	{
		if (fit_ && !moved_)
			axis->rest = (axis->view - axis->editor * scale_) / 2.0;
		axis->rest = axis->clamped(axis->rest, scale_);
		axis->offset = moved_ ? axis->rest : axis->revealing(scale_);
	}
}

void VstEditorViewport::setView(double width, double height, double devicePixelRatio)
{
	ratio_ = devicePixelRatio > 0.0 ? devicePixelRatio : 1.0;
	x_.rest += (width - x_.view) / 2.0;
	y_.rest += (height - y_.view) / 2.0;
	x_.view = width;
	y_.view = height;
	place();
}

void VstEditorViewport::setPicture(double editorWidth, double editorHeight, double canvasWidth, double canvasHeight)
{
	x_.editor = editorWidth;
	y_.editor = editorHeight;
	x_.canvas = std::max(editorWidth, canvasWidth);
	y_.canvas = std::max(editorHeight, canvasHeight);
	place();
}

void VstEditorViewport::fit()
{
	fit_ = true;
	moved_ = false;
	place();
}

void VstEditorViewport::pinch(const Point& from, const Point& at, double factor)
{
	if (empty())
		return;
	const double fitted = fittedScale();
	const double scale = std::clamp(scale_ * factor, fitted, largestScale());
	const double grown = scale / scale_;
	const Point corner = offset();
	scale_ = scale;
	fit_ = scale <= fitted;
	moved_ = true;
	x_.rest = x_.clamped(at.x - (from.x - corner.x) * grown, scale);
	y_.rest = y_.clamped(at.y - (from.y - corner.y) * grown, scale);
	x_.offset = x_.rest;
	y_.offset = y_.rest;
}

void VstEditorViewport::setPressed(const Point& canvas)
{
	x_.pressed = canvas.x;
	y_.pressed = canvas.y;
}

void VstEditorViewport::setHeld(bool held)
{
	held_ = held;
	place();
}

VstEditorViewport::Point VstEditorViewport::toCanvas(const Point& view) const
{
	return { (view.x - x_.offset) / scale_, (view.y - y_.offset) / scale_ };
}

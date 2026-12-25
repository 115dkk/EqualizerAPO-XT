/*
	This file is part of EqualizerAPO-XT.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/
#pragma once

// Which part of a plug-in's picture the phone shows, and how large. Sizes and
// positions of the view are its logical pixels; those of the picture are
// canvas pixels (VstEditorPanel.h). Free of Qt, like VstEditorGesture.
//
// The picture starts fitted: the whole editor, centred, at most FittedPixels
// device pixels per canvas pixel. Zoomed, it stays within the editor's edges.
// A menu that makes the canvas larger than the editor moves the picture just
// far enough to show it, and back once the menu is gone.
class VstEditorViewport
{
public:
	static constexpr double FittedPixels = 2.0;
	static constexpr double LargestPixels = 4.0;

	struct Point
	{
		double x = 0.0;
		double y = 0.0;
	};

	// Keeps the canvas point at the view's centre in place while zoomed.
	void setView(double width, double height, double devicePixelRatio);
	void setPicture(double editorWidth, double editorHeight, double canvasWidth, double canvasHeight);
	void fit();
	// What lay under from comes to at, scaled by factor.
	void pinch(const Point& from, const Point& at, double factor);
	// Where the pointer was last pressed, in canvas pixels: a menu opens there,
	// and showing its far end must not push that spot out of view.
	void setPressed(const Point& canvas);
	// While held, the picture moves only by pinch(): a finger or a button is
	// down on it, and the spot under it must stay under it.
	void setHeld(bool held);

	bool fitted() const { return fit_; }
	// View pixels per canvas pixel, and where the canvas's corner is.
	double scale() const { return scale_; }
	Point offset() const { return { x_.offset, y_.offset }; }
	Point toCanvas(const Point& view) const;

private:
	struct Axis
	{
		double view = 0.0;
		double editor = 0.0;
		double canvas = 0.0;
		double pressed = 0.0;
		// Where the user left the picture, and where it is now: the two differ
		// while it has moved for a menu.
		double rest = 0.0;
		double offset = 0.0;

		double clamped(double wanted, double scale) const;
		double revealing(double scale) const;
	};

	bool empty() const;
	double fittedScale() const;
	double largestScale() const;
	void place();

	Axis x_;
	Axis y_;
	double ratio_ = 1.0;
	double scale_ = 1.0;
	bool fit_ = true;
	bool held_ = false;
	// The user moved the picture while a menu was open; it stays there.
	bool moved_ = false;
};

/*
    This file is part of EqualizerAPO, a system-wide equalizer.
    Copyright (C) 2016  Jonas Thedering

    This program is free software; you can redistribute it and/or modify
    it under the terms of the GNU General Public License as published by
    the Free Software Foundation; either version 2 of the License, or
    (at your option) any later version.

    This program is distributed in the hope that it will be useful,
    but WITHOUT ANY WARRANTY; without even the implied warranty of
    MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
    GNU General Public License for more details.

    You should have received a copy of the GNU General Public License along
    with this program; if not, write to the Free Software Foundation, Inc.,
    51 Franklin Street, Fifth Floor, Boston, MA 02110-1301 USA.
*/

#pragma once

namespace EditorSettings
{
// User-configurable span for dB gain knobs (Preamp card, biquad gain dial):
// a knob covers ±knobGainRange() dB, while direct text entry keeps each
// command's full range and merely pegs the knob at its end. Stored under
// interface/knobGainRange; clamped to [1, 100], default ±20 dB.
double knobGainRange();
void setKnobGainRange(double range);
// The interface/nativeFileDialog preference (Settings > Interface): the
// user asked for the Windows file dialog instead of the skinned one.
bool useNativeFileDialog();
void setUseNativeFileDialog(bool native);
}

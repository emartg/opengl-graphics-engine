/*
 * Tooltip.h
 * This file defines the Tooltip class, which shows the tooltips of the windows of the App. A tooltip of ImGui is one line for each
 * line of its text, however long it is, so a long text is cut at the edge of the window; these ones wrap it.
 */

#pragma once

#include <string_view>

class Tooltip
{
public:
	// Public Constants
	// ----------------
	static constexpr float MAX_LINE_CHARACTERS{ 60.0f }; // a longer line is wrapped (sooner, when the window of the App is narrower)

	// Public Static Methods
	// ---------------------
	// Shows a text next to the cursor, instead of any other tooltip of the frame (also of the one of a drag)
	static void show(std::string_view text);
	// The same, only while the mouse rests on the last item drawn (also a disabled one)
	static void show_for_item(std::string_view text);
};

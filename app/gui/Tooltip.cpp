/*
 * Tooltip.cpp
 * This file implements the Tooltip class, which shows the tooltips of the windows of the App with their text wrapped.
 */

#include "Tooltip.h"

#include <algorithm>

#include <imgui.h>
#include <imgui_internal.h> // for BeginTooltipEx

// Public Static Methods
// ---------------------
void Tooltip::show(std::string_view text)
{
	// ImGui::SetTooltip replaces the previous tooltip of the frame, and ImGui::BeginTooltip adds to it: the flag makes this one replace it
	if (!ImGui::BeginTooltipEx(ImGuiTooltipFlags_OverridePrevious, ImGuiWindowFlags_None))
		return;

	// the font of the GUI gives every character the same width
	const float window_width{ ImGui::GetIO().DisplaySize.x - 2.0f * ImGui::GetStyle().WindowPadding.x };
	const float line_width{ std::min(MAX_LINE_CHARACTERS * ImGui::CalcTextSize("M").x, window_width) };
	ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + line_width);
	ImGui::TextUnformatted(text.data(), text.data() + text.size());
	ImGui::PopTextWrapPos();
	ImGui::EndTooltip();
}

void Tooltip::show_for_item(std::string_view text)
{
	if (ImGui::IsItemHovered(ImGuiHoveredFlags_ForTooltip))
		show(text);
}

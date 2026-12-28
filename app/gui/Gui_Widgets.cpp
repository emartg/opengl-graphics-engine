/*
 * Gui_Widgets.cpp
 * This file implements the Gui_Widgets class, which draws the texts that the windows of the App share, wrapped so that none is cut in a
 * narrow window, and tells when a dialog is cancelled with Escape.
 */

#include "Gui_Widgets.h"

// Public Static Methods
// ---------------------
void Gui_Widgets::draw_text(std::string_view text)
{
	ImGui::PushTextWrapPos(0.0f); // the right edge of the window
	ImGui::TextUnformatted(text.data(), text.data() + text.size());
	ImGui::PopTextWrapPos();
}

void Gui_Widgets::draw_text(std::string_view text, const ImVec4& color)
{
	ImGui::PushStyleColor(ImGuiCol_Text, color);
	draw_text(text);
	ImGui::PopStyleColor();
}

void Gui_Widgets::draw_note(std::string_view text)
{
	draw_text(text, NOTE_COLOR);
}

void Gui_Widgets::draw_bullet_text(std::string_view text)
{
	ImGui::Bullet(); // it leaves the cursor in the same line
	draw_text(text);
}

void Gui_Widgets::same_line_if_fits(float width)
{
	// the last item left the cursor at the start of the next line
	const float right_edge{ ImGui::GetCursorScreenPos().x + ImGui::GetContentRegionAvail().x };
	if (ImGui::GetItemRectMax().x + ImGui::GetStyle().ItemSpacing.x + width <= right_edge)
		ImGui::SameLine();
}

void Gui_Widgets::draw_label(std::string_view label, float control_width)
{
	draw_text(label);
	same_line_if_fits(control_width);
}

bool Gui_Widgets::is_dialog_cancelled()
{
	// the shortcut is the dialog's only while the dialog itself has the focus: with a list open in it, Escape closes only the list
	if (ImGui::Shortcut(ImGuiKey_Escape))
		return true;
	// a text field that is being edited takes the key first, but one press is enough: the dialogs start in the field of the name
	return ImGui::GetIO().WantTextInput && ImGui::IsWindowFocused() && ImGui::IsKeyPressed(ImGuiKey_Escape, false);
}

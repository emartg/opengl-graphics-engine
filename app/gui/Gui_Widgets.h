/*
 * Gui_Widgets.h
 * This file defines the Gui_Widgets class, which draws the texts that the windows of the App share, wrapped so that none is cut in a
 * narrow window, holds the colors of the messages, chosen to be read on the light background of the windows (at least 4.5 to 1), and
 * tells when a dialog is cancelled with Escape.
 */

#pragma once

#include <string_view>

#include <imgui.h>

class Gui_Widgets
{
public:
	// Public Constants
	// ----------------
	// Colors of the messages, by what they say. What is disabled or greyed out has the color of ImGui for it (ImGuiCol_TextDisabled),
	// which is lighter than the one of the notes
	static constexpr ImVec4 ERROR_COLOR{ 0.72f, 0.10f, 0.10f, 1.0f };
	static constexpr ImVec4 WARNING_COLOR{ 0.55f, 0.30f, 0.00f, 1.0f };
	static constexpr ImVec4 SUCCESS_COLOR{ 0.08f, 0.42f, 0.18f, 1.0f };
	static constexpr ImVec4 NOTE_COLOR{ 0.35f, 0.37f, 0.41f, 1.0f };
	static constexpr ImVec4 HIGHLIGHT_COLOR{ 0.62f, 0.26f, 0.00f, 1.0f }; // of what the user changed, such as an overridden parameter

	// Public Static Methods
	// ---------------------
	// Draws a text as it is (also with '%'), wrapped at the right edge of the window
	static void draw_text(std::string_view text);
	// The same, in a color
	static void draw_text(std::string_view text, const ImVec4& color);
	// The same, in the color of the notes
	static void draw_note(std::string_view text);
	// The same, after a bullet
	static void draw_bullet_text(std::string_view text);

	// Keeps the next item in the line of the last one if there is room for its width, and leaves it below otherwise
	static void same_line_if_fits(float width);
	// Draws the label of a control of the given width (the narrowest that it can be used with), which goes after the label, or below
	// it if both do not fit in the line
	static void draw_label(std::string_view label, float control_width);

	// Returns whether Escape cancels the dialog (a modal popup) that is being drawn: ImGui closes the menus and the lists with Escape,
	// but not the dialogs. To be called once in each frame of the dialog, after its text fields and outside of the popups that it opens
	static bool is_dialog_cancelled();
};

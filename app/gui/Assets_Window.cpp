/*
 * Assets_Window.cpp
 * This file implements the Assets_Window class, which draws the ASSETS window of the App: the folders and the assets
 * of the engine's assets directory, where the user selects them, creates, renames, and deletes folders and assets, and
 * moves them by dragging them onto a folder.
 */

#include "Assets_Window.h"
#include "Gui_Widgets.h"
#include "Tooltip.h"
#include "ImGuiFileDialog.h"

#include "core/Core.h"
#include "core/camera/Camera.h"
#include "core/asset/Node_Factory.h"
#include "core/asset/Asset_Importer.h"
#include "core/light/Directional_Light.h"
#include "core/managers/Node_Manager.h"
#include "core/managers/Scene_Manager.h"
#include "core/managers/Selection_Manager.h"
#include "core/Node.h"
#include "core/material/Material.h"
#include "core/material/Material_Library.h"
#include "core/renderer/Renderer.h"
#include "core/shader/Shader_Library.h"
#include "core/model/Assimp_Model.h"
#include "core/utils/string/String_Utils.h"

#include <algorithm>
#include <cctype>
#include <cfloat>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <set>
#include <utility>
#include <sstream>
#include <variant>

namespace fs = std::filesystem;

namespace
{
	// Returns how far something must move so that the bottom centre of its box is on a point (nothing for a box without
	// geometry)
	glm::vec3 get_offset_to_rest_on(const Bounding_Box& box, const glm::vec3& point)
	{
		if (!box.is_valid())
			return glm::vec3{ 0.0f };
		const glm::vec3 centre{ box.get_center() };
		return point - glm::vec3{ centre.x, box.get_min().y, centre.z };
	}

	// type of the payload of the items of the window that are dragged
	constexpr const char* ITEMS_PAYLOAD{ "ASSET_ITEMS" };

	// key and size of the file dialog that chooses what to import
	constexpr const char* IMPORT_DIALOG_KEY{ "ImportAssetsDialog" };
	constexpr float       IMPORT_DIALOG_WIDTH{ 1000.0f };
	constexpr float       IMPORT_DIALOG_HEIGHT{ 600.0f };

	// maximum number of lines of a list in a dialog or in the Properties window before it is cut
	constexpr std::size_t MAX_LISTED_ITEMS{ 12 };

	// the six images of a cubemap skybox, in the order of Scene_Manager::load_skybox (right, left, top, bottom, front, back)
	constexpr const char* CUBEMAP_FACES[]{ "posx", "negx", "posy", "negy", "posz", "negz" };

	// Returns the folder of a path (relative, with "/" separators), empty if it is in the directory itself
	std::string parent_of(const std::string& path)
	{
		const std::size_t separator = path.rfind('/');
		return separator == std::string::npos ? std::string{} : path.substr(0, separator);
	}

	// Returns the last part of a path
	std::string name_of(const std::string& path)
	{
		const std::size_t separator = path.rfind('/');
		return separator == std::string::npos ? path : path.substr(separator + 1);
	}

	// Returns the name that a cell of the grid shows for an asset: the name of its file, without the long suffix of a
	// descriptor (the icon shows the type), but with the extension of any other file, which tells its format
	std::string grid_label_of(const Asset& asset)
	{
		const std::string file_name{ name_of(asset.path.generic_string()) };
		return file_name.ends_with(".json") ? asset.name : file_name;
	}

	// Returns true if a path is an item or is inside it
	bool is_same_or_inside(const std::string& path, const std::string& item)
	{
		return path == item || path.starts_with(item + "/");
	}

	// Returns a text in lowercase, to compare texts without considering the case
	std::string to_lowercase(std::string text)
	{
		std::transform(text.begin(), text.end(), text.begin(), [](unsigned char character) {
			return static_cast<char>(std::tolower(character));
		});
		return text;
	}

	// Returns a size in bytes as a text (e.g., "3.2 MB")
	std::string format_size(std::uintmax_t bytes)
	{
		constexpr const char* UNITS[]{ "B", "KB", "MB", "GB" };
		double                size{ static_cast<double>(bytes) };
		std::size_t           unit{ 0 };
		while (size >= 1024.0 && unit < 3)
		{
			size /= 1024.0;
			++unit;
		}
		std::ostringstream text;
		text << std::fixed << std::setprecision(unit == 0 ? 0 : 1) << size << " " << UNITS[unit];
		return text.str();
	}

	// Returns the value of a material parameter as a text
	std::string to_text(const Material_Value& value)
	{
		std::ostringstream text;
		std::visit(
			[&text](const auto& content) {
				using Type = std::decay_t<decltype(content)>;
				if constexpr (std::is_same_v<Type, bool>)
					text << (content ? "true" : "false");
				else if constexpr (std::is_same_v<Type, float>)
					text << content;
				else
				{ // a vector of two, three, or four floats
					for (int i = 0; i < content.length(); ++i) text << (i ? ", " : "") << content[i];
				}
			},
			value);
		return text.str();
	}

	// Returns the name of the environment mode of a material as a text
	const char* to_text(Environment_Mode mode)
	{
		switch (mode)
		{
			case Environment_Mode::SKYBOX: return "Skybox";
			case Environment_Mode::DYNAMIC: return "Dynamic";
			default: return "None";
		}
	}
} // namespace

// Public Methods
// --------------
void Assets_Window::draw(const ImVec2& position, const ImVec2& size, ImFont* bold_font, bool* is_open)
{
	if (!*is_open)
		return;

	// the position and the size come from the layout of the GUI, every frame
	ImGui::SetNextWindowSize(size, ImGuiCond_Always);
	ImGui::SetNextWindowPos(position, ImGuiCond_Always);

	ImGui::PushFont(bold_font);
	ImGui::Begin(
		"ASSETS",
		is_open,
		ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoCollapse);
	ImGui::PopFont();

	ensure_scanned();
	if (has_pending_move)
	{ // the items were dropped in the last frame: they are moved now, when no list is being drawn
		has_pending_move = false;
		move_items(dragged_paths, pending_move_folder);
	}
	draw_assets_directory();
	draw_toolbar();
	draw_status();

	// the content of the current folder (the path bar above it is a target of the dragged items too)
	drop_target_found = false; // the targets of the path bar do not count for the empty space of the list
	ImGui::BeginChild("AssetList", ImVec2{ 0.0f, 0.0f }, true);
	draw_items();
	ImGui::EndChild();
	refuse_on_empty_space();

	draw_dialogs();

	ImGui::End();

	draw_import_dialog();

	// over the scene, what dropping the dragged items does (or why they are refused) replaces the text of the drag source
	if (!scene_drop_text.empty())
		Tooltip::show(scene_drop_text);

	if (just_appeared)
	{                                   // in the first frame the window must not take the focus
		ImGui::SetWindowFocus(nullptr); // set focus to no window
		just_appeared = false;
	}
}

void Assets_Window::draw_selection_properties(ImFont* bold_font)
{
	const std::vector<std::string>& paths = selection.get_paths();
	if (paths.empty())
		return;

	if (paths.size() > 1)
	{ // several items: the list of their names
		ImGui::PushFont(bold_font);
		ImGui::Text("%zu items selected", paths.size());
		ImGui::PopFont();
		ImGui::Separator();
		for (std::size_t i = 0; i < paths.size() && i < MAX_LISTED_ITEMS * 2; ++i) Gui_Widgets::draw_bullet_text(paths[i]);
		if (paths.size() > MAX_LISTED_ITEMS * 2)
			Gui_Widgets::draw_note("... and " + std::to_string(paths.size() - MAX_LISTED_ITEMS * 2) + " more");
	}
	else
	{ // one item: its attributes
		const std::string& path = paths.front();
		if (path != properties_path)
			fill_properties(path);

		ImGui::PushFont(bold_font);
		Gui_Widgets::draw_text(name_of(path));
		ImGui::PopFont();
		ImGui::Separator();

		for (const auto& [attribute, value] : properties_rows)
		{
			if (value.empty())
			{ // a title of a group of attributes
				ImGui::PushFont(bold_font);
				ImGui::TextUnformatted(attribute.c_str());
				ImGui::PopFont();
			}
			else
			{
				Gui_Widgets::draw_note(attribute);
				ImGui::SameLine();
				ImGui::TextWrapped("%s", value.c_str());
			}
		}
	}

	ImGui::Separator();
	Gui_Widgets::draw_note("Assets are read only here.");
}

void Assets_Window::refresh()
{
	const fs::path root = registry.get_root().empty() ? Core::get_instance()->get_assets_dir() : registry.get_root();
	is_scanned          = true;
	clear_file_caches();
	if (!registry.scan(root))
	{
		set_status("The assets directory could not be scanned: " + root.string(), true);
		return;
	}
	selection.keep_if([this](const std::string& path) { return exists(path); });
	fix_current_folder();
}

// Private Methods
// ---------------
void Assets_Window::ensure_scanned()
{
	if (!is_scanned)
		refresh();
}

void Assets_Window::draw_path_bar()
{
	// the right edge of the window, to move to the next line the parts that do not fit
	const float right_edge = ImGui::GetWindowPos().x + ImGui::GetWindowWidth() - ImGui::GetStyle().WindowPadding.x;
	const auto  fits       = [right_edge](const char* label) {
		const float width = ImGui::CalcTextSize(label).x + ImGui::GetStyle().FramePadding.x * 2.0f;
		return ImGui::GetItemRectMax().x + ImGui::GetStyle().ItemSpacing.x + width <= right_edge;
	};

	// the folder above the current one (and a target of the items that are dragged)
	ImGui::BeginDisabled(current_folder.empty());
	if (ImGui::Button("Up"))
	{
		current_folder = parent_of(current_folder);
		selection.clear();
	}
	ImGui::EndDisabled();
	draw_drop_target(parent_of(current_folder));

	// the path: the assets directory and each folder of the current one, which shows that folder when it is clicked
	std::size_t                                      start = 0;
	std::vector<std::pair<std::string, std::string>> parts{ { "", "assets" } }; // folder, label
	while (start < current_folder.size())
	{
		const std::size_t end  = current_folder.find('/', start);
		const std::size_t stop = end == std::string::npos ? current_folder.size() : end;
		parts.emplace_back(current_folder.substr(0, stop), current_folder.substr(start, stop - start));
		start = stop + 1;
	}

	for (std::size_t i = 0; i < parts.size(); ++i)
	{
		ImGui::SameLine();
		if (i > 0)
		{
			ImGui::TextDisabled("/");
			ImGui::SameLine();
		}
		if (!fits(parts[i].second.c_str()))
			ImGui::NewLine();

		ImGui::PushID(parts[i].first.c_str());
		if (ImGui::SmallButton(parts[i].second.c_str()) && parts[i].first != current_folder)
		{
			current_folder = parts[i].first;
			selection.clear();
		}
		draw_drop_target(parts[i].first);
		ImGui::PopID();
	}
}

void Assets_Window::draw_toolbar()
{
	draw_path_bar();

	// the buttons go to the next line when the window is narrow
	const auto button = [](const char* label, bool is_first) {
		const float width = ImGui::CalcTextSize(label).x + ImGui::GetStyle().FramePadding.x * 2.0f;
		if (!is_first &&
			ImGui::GetItemRectMax().x + ImGui::GetStyle().ItemSpacing.x + width <=
				ImGui::GetWindowPos().x + ImGui::GetWindowWidth() - ImGui::GetStyle().WindowPadding.x)
			ImGui::SameLine();
		return ImGui::Button(label);
	};

	if (button("New / Import", true))
		ImGui::OpenPopup("##NewAssetMenu");
	if (ImGui::BeginPopup("##NewAssetMenu"))
	{
		draw_new_asset_menu_items();
		ImGui::EndPopup();
	}
	const std::string duplicate_error = get_selection_duplicate_error();
	ImGui::BeginDisabled(!duplicate_error.empty());
	if (button("Duplicate", false))
		duplicate_selection();
	ImGui::EndDisabled();
	if (!selection.is_empty() && !duplicate_error.empty() && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
		Tooltip::show(duplicate_error);
	ImGui::BeginDisabled(selection.get_paths().size() != 1);
	if (button("Rename", false))
		request_rename();
	ImGui::EndDisabled();
	ImGui::BeginDisabled(selection.is_empty());
	if (button("Delete", false))
		request_delete();
	ImGui::EndDisabled();
	if (button("Refresh", false))
		refresh();

	ImGui::SetNextItemWidth(-FLT_MIN);
	ImGui::InputTextWithHint("##AssetSearch", "Search assets by name", search_buffer.data(), search_buffer.size());
	draw_view_controls();
}

void Assets_Window::draw_view_controls()
{
	if (ImGui::RadioButton("Grid", view == View::GRID))
		view = View::GRID;
	ImGui::SameLine();
	if (ImGui::RadioButton("List", view == View::LIST))
		view = View::LIST;
	// the slider goes below the buttons when there is no room for its text
	Gui_Widgets::same_line_if_fits(ImGui::CalcTextSize("Icons: 000").x + ImGui::GetStyle().FramePadding.x * 2.0f);
	ImGui::BeginDisabled(view != View::GRID);
	ImGui::SetNextItemWidth(-FLT_MIN);
	ImGui::SliderFloat("##IconSize", &icon_size, MIN_ICON_SIZE, MAX_ICON_SIZE, "Icons: %.0f", ImGuiSliderFlags_AlwaysClamp);
	ImGui::EndDisabled();
}

void Assets_Window::draw_assets_directory() const
{
	const std::string directory = fs::path{ registry.get_root() }.lexically_normal().make_preferred().string();
	Gui_Widgets::draw_note("Folder: " + directory);
	Tooltip::show_for_item("What is created, imported, moved, or deleted here changes the files of this folder");
}

void Assets_Window::draw_status() const
{
	if (!status.empty())
		Gui_Widgets::draw_text(status, status_is_error ? Gui_Widgets::ERROR_COLOR : Gui_Widgets::SUCCESS_COLOR);
	for (std::size_t i = 0; i < warnings.size() && i < MAX_LISTED_ITEMS; ++i)
		Gui_Widgets::draw_text(warnings[i], Gui_Widgets::WARNING_COLOR);
	if (warnings.size() > MAX_LISTED_ITEMS)
		Gui_Widgets::draw_note("... and " + std::to_string(warnings.size() - MAX_LISTED_ITEMS) + " more warnings");
}

void Assets_Window::draw_items()
{
	const std::vector<Row> rows = get_rows();

	// the paths in the order that the user sees them, for the ranges of the selection
	std::vector<std::string> ordered_paths;
	for (const Row& row : rows) ordered_paths.push_back(row.path);

	if (view == View::GRID)
		draw_grid_view(rows, ordered_paths);
	else
		draw_list_view(rows, ordered_paths);

	if (rows.empty())
		Gui_Widgets::draw_note(search_buffer[0] != '\0' ? "No asset matches the search." : "This folder is empty.");

	// clicking the empty space unselects everything
	if (ImGui::IsWindowHovered() && ImGui::IsMouseClicked(ImGuiMouseButton_Left) && !ImGui::IsAnyItemHovered())
		selection.clear();
}

void Assets_Window::draw_grid_view(const std::vector<Row>& rows, const std::vector<std::string>& ordered_paths)
{
	const ImGuiStyle& style = ImGui::GetStyle();
	const float       line_height{ ImGui::GetTextLineHeight() };
	const float       cell_width{ std::max(icon_size, MIN_CELL_WIDTH) + style.FramePadding.x * 2.0f };
	const float       cell_height{ icon_size + line_height * CELL_NAME_LINES + style.FramePadding.y * 3.0f };

	// as many cells in a line as fit (at least one)
	const float available_width{ ImGui::GetContentRegionAvail().x };
	const int   columns{ std::max(1, static_cast<int>((available_width + style.ItemSpacing.x) / (cell_width + style.ItemSpacing.x))) };
	// the characters of a name that fit in a line of a cell (the font of the GUI gives every character the same width)
	const float       character_width{ ImGui::CalcTextSize("M").x };
	const std::size_t line_characters{ static_cast<std::size_t>(std::max(1.0f, cell_width / character_width)) };

	for (std::size_t i = 0; i < rows.size(); ++i)
	{
		const Row& row = rows[i];
		if (i % static_cast<std::size_t>(columns) != 0)
			ImGui::SameLine();

		ImGui::PushID(row.path.c_str());
		ImDrawList*  draw_list = ImGui::GetWindowDrawList();
		const ImVec2 cell{ ImGui::GetCursorScreenPos() };
		const bool   is_clicked = ImGui::Selectable(
			"##Item",
			selection.is_selected(row.path),
			ImGuiSelectableFlags_AllowDoubleClick,
			ImVec2{ cell_width, cell_height });
		const bool is_visible{ ImGui::IsItemVisible() };
		// the whole name (the path, when the search shows it) and the type, unless something is being dragged
		if (ImGui::GetDragDropPayload() == nullptr && ImGui::IsItemHovered(ImGuiHoveredFlags_ForTooltip))
			Tooltip::show(row.name + "\n" + row.type);

		// the icon and the name are drawn over the item, so that the item stays the last one for what handle_item does
		if (is_visible)
		{
			draw_list->PushClipRect(cell, ImVec2{ cell.x + cell_width, cell.y + cell_height }, true);
			draw_item_image(draw_list, row, ImVec2{ cell.x + (cell_width - icon_size) * 0.5f, cell.y + style.FramePadding.y }, icon_size);
			float text_y{ cell.y + icon_size + style.FramePadding.y * 2.0f };
			for (const std::string& line : String_Utils::split_into_lines(row.label, line_characters, CELL_NAME_LINES))
			{
				const float text_x{ cell.x + std::max(0.0f, (cell_width - ImGui::CalcTextSize(line.c_str()).x) * 0.5f) };
				draw_list->AddText(ImVec2{ text_x, text_y }, ImGui::GetColorU32(ImGuiCol_Text), line.c_str());
				text_y += line_height;
			}
			draw_list->PopClipRect();
		}

		handle_item(row, ordered_paths, is_clicked);
		ImGui::PopID();
	}
}

void Assets_Window::draw_list_view(const std::vector<Row>& rows, const std::vector<std::string>& ordered_paths)
{
	if (!ImGui::BeginTable("AssetTable", 2, ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY))
		return;

	// the names take what the type does not need (the size is in the Properties window)
	ImGui::TableSetupColumn("Name", ImGuiTableColumnFlags_WidthStretch);
	ImGui::TableSetupColumn("Type", ImGuiTableColumnFlags_WidthFixed, ImGui::CalcTextSize("Material").x);

	for (const Row& row : rows)
	{
		ImGui::TableNextRow();
		ImGui::TableSetColumnIndex(0);

		ImGui::PushID(row.path.c_str());
		ImDrawList*  draw_list = ImGui::GetWindowDrawList();
		const ImVec2 position{ ImGui::GetCursorScreenPos() };
		const float  icon_side{ ImGui::GetTextLineHeight() };
		const float  name_x{ position.x + icon_side + ImGui::GetStyle().ItemInnerSpacing.x };
		const bool   is_name_cut{ name_x + ImGui::CalcTextSize(row.name.c_str()).x > position.x + ImGui::GetContentRegionAvail().x };
		const bool   is_clicked = ImGui::Selectable(
			"##Item",
			selection.is_selected(row.path),
			ImGuiSelectableFlags_SpanAllColumns | ImGuiSelectableFlags_AllowDoubleClick | ImGuiSelectableFlags_AllowOverlap);

		// the whole name, when the column is too narrow for it (unless something is being dragged, which has its own text)
		if (is_name_cut && ImGui::GetDragDropPayload() == nullptr)
			Tooltip::show_for_item(row.name);

		// a small image before the name, drawn over the item, which stays the last one for what handle_item does (the rows that are
		// scrolled out of the view need none, so no preview is drawn for them)
		if (ImGui::IsItemVisible())
			draw_item_image(draw_list, row, position, icon_side);
		draw_list->AddText(ImVec2{ name_x, position.y }, ImGui::GetColorU32(ImGuiCol_Text), row.name.c_str());

		handle_item(row, ordered_paths, is_clicked);
		ImGui::PopID();

		ImGui::TableSetColumnIndex(1);
		ImGui::TextColored(Gui_Widgets::NOTE_COLOR, "%s", row.type.c_str());
	}
	ImGui::EndTable();
}

void Assets_Window::handle_item(const Row& row, const std::vector<std::string>& ordered_paths, bool is_clicked)
{
	if (is_clicked)
	{
		if (row.is_folder && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left))
		{ // a double click enters a folder
			current_folder = row.path;
			selection.clear();
		}
		else
		{
			click_row(row.path, ordered_paths);
			const Asset* asset = registry.find_by_path(row.path);
			if (asset != nullptr && asset->type == Asset_Type::MATERIAL && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left))
			{ // a double click on a material edits it (loading it first if the library does not have it yet)
				std::string error;
				material_to_edit = find_or_load_material(registry.get_root() / row.path, error);
				if (!material_to_edit)
					set_status("The material \"" + row.name + "\" could not be loaded: " + error, true);
			}
		}
	}

	draw_drag_source(row.path);
	if (row.is_folder)
		draw_drop_target(row.path);
	else
		draw_refusing_target("Items are dropped onto a folder, not onto an asset");

	// the menu of the right click: the item is selected first, so that the operations are about it
	if (ImGui::BeginPopupContextItem("##RowMenu"))
	{
		if (!selection.is_selected(row.path))
			click_row(row.path, ordered_paths);
		draw_new_asset_menu_items();
		ImGui::Separator();
		if (ImGui::MenuItem("Duplicate", nullptr, false, get_selection_duplicate_error().empty()))
			duplicate_selection();
		if (ImGui::MenuItem("Rename", nullptr, false, selection.get_paths().size() == 1))
			request_rename();
		if (ImGui::MenuItem("Delete"))
			request_delete();
		ImGui::EndPopup();
	}
}

void Assets_Window::draw_item_image(ImDrawList* draw_list, const Row& row, const ImVec2& position, float size)
{
	if (row.icon == Asset_Icon::MATERIAL)
	{
		const GLuint preview = Core::get_instance()->get_renderer()->get_material_preview(get_loaded_material(row.path));
		if (preview != 0)
		{ // the first row of the image is the one at the bottom
			draw_list->AddImage(
				static_cast<ImTextureID>(preview),
				position,
				ImVec2{ position.x + size, position.y + size },
				ImVec2{ 0.0f, 1.0f },
				ImVec2{ 1.0f, 0.0f });
			return;
		}
	}
	icon_images.draw(draw_list, row.icon, position, size);
}

Asset_Icon Assets_Window::get_asset_icon(const Asset& asset)
{
	if (asset.type != Asset_Type::LIGHT)
		return Asset_Icons::get_icon(asset.type);

	const std::string path{ asset.path.generic_string() };
	auto              cached = light_type_cache.find(path);
	if (cached == light_type_cache.end())
	{ // a descriptor that cannot be read has the icon of a light of an unknown kind (dropping it says what is wrong with it)
		std::string               error;
		const auto                descriptor = Node_Factory::load_light_descriptor(registry.get_root() / asset.path, error);
		std::optional<Light_Type> type;
		if (descriptor)
			type = descriptor->type;
		cached = light_type_cache.emplace(path, type).first;
	}
	return Asset_Icons::get_icon(asset.type, cached->second);
}

void Assets_Window::clear_file_caches()
{
	size_cache.clear();
	properties_path.clear();
	light_type_cache.clear();
	loaded_material_cache.clear();
}

void Assets_Window::draw_dialogs()
{
	// a dialog is opened here, in the scope of the window, from what the buttons and the menu requested
	if (requested_dialog != Dialog::NONE)
	{
		switch (requested_dialog)
		{
			case Dialog::NEW_FOLDER: ImGui::OpenPopup("New Folder###AssetsNewFolder"); break;
			case Dialog::RENAME: ImGui::OpenPopup("Rename###AssetsRename"); break;
			case Dialog::DELETE: ImGui::OpenPopup("Delete###AssetsDelete"); break;
			default: break;
		}
		requested_dialog = Dialog::NONE;
	}

	const ImVec2 center = ImGui::GetMainViewport()->GetCenter();

	// the dialogs of a name (a new folder, and the new name of an item) share their content
	const auto draw_name_dialog = [this, &center](const char* popup_id, const char* label, bool is_rename) {
		ImGui::SetNextWindowPos(center, ImGuiCond_Appearing, ImVec2{ 0.5f, 0.5f });
		if (!ImGui::BeginPopupModal(popup_id, nullptr, ImGuiWindowFlags_AlwaysAutoResize))
			return;

		ImGui::TextUnformatted(label);
		if (ImGui::IsWindowAppearing())
			ImGui::SetKeyboardFocusHere();
		ImGui::SetNextItemWidth(300.0f);
		const bool confirmed_with_enter =
			ImGui::InputText("##Name", name_buffer.data(), name_buffer.size(), ImGuiInputTextFlags_EnterReturnsTrue);

		if (!dialog_error.empty())
		{
			Gui_Widgets::draw_text(dialog_error, Gui_Widgets::ERROR_COLOR);
		}

		bool confirmed = confirmed_with_enter;
		if (ImGui::Button(is_rename ? "Rename" : "Create", ImVec2{ 120.0f, 0.0f }))
			confirmed = true;
		ImGui::SameLine();
		const bool cancelled = ImGui::Button("Cancel", ImVec2{ 120.0f, 0.0f }) || Gui_Widgets::is_dialog_cancelled();

		if (confirmed)
		{
			std::string error;
			const bool  done = is_rename ? rename_item(rename_path, name_buffer.data(), error) : create_folder(name_buffer.data(), error);
			dialog_error     = error;
			if (done)
				ImGui::CloseCurrentPopup();
		}
		if (cancelled)
			ImGui::CloseCurrentPopup();
		ImGui::EndPopup();
	};
	draw_name_dialog("New Folder###AssetsNewFolder", "Name of the new folder:", false);
	draw_name_dialog("Rename###AssetsRename", "New name (without the extension):", true);

	// the confirmation of a deletion lists what is deleted and what uses it
	ImGui::SetNextWindowPos(center, ImGuiCond_Appearing, ImVec2{ 0.5f, 0.5f });
	if (ImGui::BeginPopupModal("Delete###AssetsDelete", nullptr, ImGuiWindowFlags_AlwaysAutoResize))
	{
		ImGui::Text("Delete %zu item(s) and everything inside them?", delete_paths.size());
		for (std::size_t i = 0; i < delete_paths.size() && i < MAX_LISTED_ITEMS; ++i) ImGui::BulletText("%s", delete_paths[i].c_str());
		if (delete_paths.size() > MAX_LISTED_ITEMS)
			ImGui::TextColored(Gui_Widgets::NOTE_COLOR, "... and %zu more", delete_paths.size() - MAX_LISTED_ITEMS);

		if (!delete_users.empty())
		{
			ImGui::Separator();
			ImGui::PushStyleColor(ImGuiCol_Text, Gui_Widgets::WARNING_COLOR);
			ImGui::TextUnformatted("These assets use what is deleted, and will lose it:");
			ImGui::PopStyleColor();
			for (std::size_t i = 0; i < delete_users.size() && i < MAX_LISTED_ITEMS; ++i) ImGui::BulletText("%s", delete_users[i].c_str());
			if (delete_users.size() > MAX_LISTED_ITEMS)
				ImGui::TextColored(Gui_Widgets::NOTE_COLOR, "... and %zu more", delete_users.size() - MAX_LISTED_ITEMS);
		}
		ImGui::Separator();
		ImGui::TextColored(Gui_Widgets::NOTE_COLOR, "The files are deleted from the disk and cannot be recovered. Scenes are not checked.");

		if (ImGui::Button("Delete", ImVec2{ 120.0f, 0.0f }))
		{
			delete_items(delete_paths);
			ImGui::CloseCurrentPopup();
		}
		ImGui::SameLine();
		if (ImGui::Button("Cancel", ImVec2{ 120.0f, 0.0f }) || Gui_Widgets::is_dialog_cancelled())
			ImGui::CloseCurrentPopup();
		ImGui::EndPopup();
	}
}

void Assets_Window::request_new_folder()
{
	const std::string suggestion = registry.get_unique_name(current_folder, "New Folder");
	std::snprintf(name_buffer.data(), name_buffer.size(), "%s", suggestion.c_str());
	dialog_error.clear();
	requested_dialog = Dialog::NEW_FOLDER;
}

void Assets_Window::request_rename()
{
	if (selection.get_paths().size() != 1)
		return;

	rename_path = selection.get_paths().front();
	// the name of an asset is the one of its file without the extension
	const Asset* asset = registry.find_by_path(rename_path);
	std::snprintf(name_buffer.data(), name_buffer.size(), "%s", (asset ? asset->name : name_of(rename_path)).c_str());
	dialog_error.clear();
	requested_dialog = Dialog::RENAME;
}

void Assets_Window::request_delete()
{
	if (selection.is_empty())
		return;

	delete_paths = selection.get_paths();

	// the assets that use what is deleted, except the ones that are deleted too
	std::set<std::string> users;
	for (const std::string& path : delete_paths)
		for (const fs::path& user : registry.find_users(path))
		{
			const std::string user_path  = user.generic_string();
			const bool        is_deleted = std::any_of(delete_paths.begin(), delete_paths.end(), [&user_path](const std::string& deleted) {
				return is_same_or_inside(user_path, deleted);
			});
			if (!is_deleted)
				users.insert(user_path);
		}
	delete_users.assign(users.begin(), users.end());
	requested_dialog = Dialog::DELETE;
}

bool Assets_Window::create_folder(const std::string& name, std::string& error)
{
	fs::path created;
	if (!registry.create_folder(current_folder, name, created, error))
		return false;

	clear_file_caches();
	selection.select(created.generic_string());
	Core::get_instance()->get_selection_manager()->clear_selection(); // the selection of the App is the assets now
	set_status("Created the folder \"" + name + "\".", false);
	warnings.clear();
	return true;
}

bool Assets_Window::rename_item(const std::string& path, const std::string& name, std::string& error)
{
	fs::path renamed;
	if (!registry.rename(path, name, renamed, error))
		return false;

	const std::string new_path = renamed.generic_string();
	Core::get_instance()->get_material_library()->retarget_files(registry.get_root() / path, registry.get_root() / renamed);
	clear_file_caches();
	// what was selected and the folder that is shown follow the item
	selection.retarget(path, new_path);
	if (is_same_or_inside(current_folder, path))
		current_folder = new_path + current_folder.substr(path.size());
	warnings = registry.get_warnings();
	set_status("Renamed \"" + name_of(path) + "\" to \"" + name_of(new_path) + "\".", false);
	return true;
}

void Assets_Window::delete_items(const std::vector<std::string>& paths)
{
	std::size_t deleted = 0;
	std::string errors;
	for (const std::string& path : paths)
	{
		if (!exists(path))
			continue; // it was inside a folder that was deleted before

		std::string error;
		if (registry.remove(path, error))
		{
			++deleted;
			selection.remove(path);
		}
		else
			errors += (errors.empty() ? "" : " ") + std::string{ "\"" } + name_of(path) + "\": " + error + ".";
	}

	clear_file_caches();
	warnings.clear();
	fix_current_folder();
	if (errors.empty())
		set_status("Deleted " + std::to_string(deleted) + " item(s).", false);
	else
		set_status("Deleted " + std::to_string(deleted) + " item(s). " + errors, true);
}

void Assets_Window::draw_scene_drop_target(const ImVec2& position, const ImVec2& size)
{
	const ImGuiPayload* dragged = ImGui::GetDragDropPayload();
	const bool          is_dragging_items{ dragged != nullptr && dragged->IsDataType(ITEMS_PAYLOAD) };
	scene_drop_text.clear();

	// the window is behind every other window (it is drawn first, and never brought to the front); without items being dragged it
	// takes no input, so that the clicks, the drags, and the wheel reach the scene
	ImGuiWindowFlags flags{ ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoSavedSettings |
							ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoBringToFrontOnFocus | ImGuiWindowFlags_NoNav |
							ImGuiWindowFlags_NoMove };
	if (!is_dragging_items)
		flags |= ImGuiWindowFlags_NoInputs;
	ImGui::SetNextWindowPos(position, ImGuiCond_Always);
	ImGui::SetNextWindowSize(size, ImGuiCond_Always);
	ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2{ 0.0f, 0.0f });
	ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
	ImGui::Begin("##scene_drop_target", nullptr, flags);
	if (is_dragging_items && size.x > 0.0f && size.y > 0.0f)
	{
		ImGui::SetCursorScreenPos(position);
		ImGui::InvisibleButton("##scene", size);
		if (ImGui::BeginDragDropTarget())
		{
			// the cursor in pixels of the framebuffer, as the Core measures the scene viewport
			const ImGuiIO&    io = ImGui::GetIO();
			Scene_Drop        drop;
			std::string       action;
			const std::string error = get_scene_drop_error(
				io.MousePos.x * io.DisplayFramebufferScale.x,
				io.MousePos.y * io.DisplayFramebufferScale.y,
				drop,
				action);
			if (error.empty())
			{
				scene_drop_text = action;
				if (drop.type == Asset_Type::MATERIAL)
					if (const auto node = Core::get_instance()->get_node_manager()->get_node_by_id(drop.node_id))
						draw_node_highlight(*node);
				if (ImGui::AcceptDragDropPayload(ITEMS_PAYLOAD) != nullptr)
				{
					// what the drop is on is found now, while the scene is as the user saw it
					if (drop.type == Asset_Type::MODEL || drop.type == Asset_Type::SHAPE || drop.type == Asset_Type::LIGHT)
						drop.surface = describe_drop_surface(
							io.MousePos.x * io.DisplayFramebufferScale.x,
							io.MousePos.y * io.DisplayFramebufferScale.y,
							drop);
					pending_scene_drop = drop; // placed at the start of the next frame
				}
			}
			else
				refuse_scene_drop(error);
			ImGui::EndDragDropTarget();
		}
	}
	ImGui::End();
	ImGui::PopStyleVar(2);
}

void Assets_Window::accept_material_drop(const std::shared_ptr<Node>& node)
{
	const ImGuiPayload* dragged = ImGui::GetDragDropPayload();
	if (dragged == nullptr || !dragged->IsDataType(ITEMS_PAYLOAD))
		return;

	const Asset*      asset = dragged_paths.size() == 1 ? registry.find_by_path(dragged_paths.front()) : nullptr;
	const std::string error = (asset == nullptr || asset->type != Asset_Type::MATERIAL)
		? std::string{ "Only one material can be dropped onto a node" }
		: get_material_target_error(node.get());
	if (!error.empty())
	{
		refuse_scene_drop(error);
		return;
	}
	scene_drop_text = "Give \"" + name_of(dragged_paths.front()) + "\" to \"" + node->get_name() + "\"";
	if (ImGui::AcceptDragDropPayload(ITEMS_PAYLOAD) != nullptr)
		pending_scene_drop = Scene_Drop{ asset->path.generic_string(), Asset_Type::MATERIAL, glm::vec3{ 0.0f }, node->get_id() };
}

void Assets_Window::place_dropped_asset()
{
	if (!pending_scene_drop)
		return;
	const Scene_Drop drop{ *pending_scene_drop };
	pending_scene_drop.reset();

	auto           core = Core::get_instance();
	const fs::path absolute_path{ registry.get_root() / drop.path };
	if (drop.type == Asset_Type::MODEL)
	{
		auto model =
			std::make_shared<Assimp_Model>(String_Utils::to_clean_display_name(name_of(drop.path)), absolute_path.generic_string());
		if (model->get_meshes().empty())
		{ // a model with nothing to draw is not added: it could be neither seen nor picked in the view
			set_status("The model \"" + name_of(drop.path) + "\" was not placed: " + model->get_load_error(), true);
			return;
		}
		model->set_name(String_Utils::generate_id_prefixed_name(model));

		// the model rests on the point: the bottom centre of its bounding box goes there (a model whose bounding box is not valid is
		// placed by its origin)
		const Bounding_Box box{ model->get_world_bounding_box() };
		if (box.is_valid())
			model->set_position(model->get_position() + get_offset_to_rest_on(box, drop.point));
		else
			model->set_position(drop.point);

		core->get_node_manager()->add_node(model);
		finish_placing(model, drop);
		return;
	}

	if (drop.type == Asset_Type::SHAPE || drop.type == Asset_Type::LIGHT)
	{
		place_shape_or_light(drop, absolute_path);
		return;
	}

	if (drop.type == Asset_Type::MATERIAL)
	{
		const std::shared_ptr<Node> node = core->get_node_manager()->get_node_by_id(drop.node_id);
		std::string                 error;
		const auto                  material = node ? find_or_load_material(absolute_path, error) : nullptr;
		if (!node)
			set_status("Nothing was given: the model is no longer in the scene.", true);
		else if (!material)
			set_status("The material \"" + name_of(drop.path) + "\" could not be loaded: " + error, true);
		else
		{ // the model takes the material (as with the Material combo of the Properties window) and becomes the selection
			node->set_material(material);
			core->get_selection_manager()->set_selected_node_id(node->get_id());
			selection.clear();
			set_status("Gave the material \"" + material->get_name() + "\" to \"" + node->get_name() + "\".", false);
		}
		return;
	}

	// a skybox: an HDR image, or the six images of a cubemap folder
	bool is_loaded{ false };
	if (fs::is_directory(absolute_path))
	{
		std::vector<std::string> faces;
		for (const char* face : CUBEMAP_FACES)
			for (const auto& entry : fs::directory_iterator{ absolute_path })
				if (entry.is_regular_file() && entry.path().stem() == face)
				{
					faces.push_back(entry.path().generic_string());
					break;
				}
		is_loaded = faces.size() == 6 && core->get_scene_manager()->load_skybox(faces);
	}
	else
		is_loaded = core->get_scene_manager()->load_skybox(absolute_path.generic_string());
	if (is_loaded)
		set_status("The skybox is now \"" + name_of(drop.path) + "\".", false);
	else
		set_status("The skybox \"" + name_of(drop.path) + "\" could not be loaded.", true);
}

void Assets_Window::place_shape_or_light(const Scene_Drop& drop, const fs::path& file)
{
	auto          core = Core::get_instance();
	const GLfloat units_per_metre{ core->get_scene_manager()->get_units_per_metre() };
	std::string   error;

	if (drop.type == Asset_Type::SHAPE)
	{
		const auto descriptor = Node_Factory::load_shape_descriptor(file, error);
		if (!descriptor)
		{
			set_status("The shape \"" + name_of(drop.path) + "\" could not be loaded: " + error, true);
			return;
		}
		const auto shape = Node_Factory::create_shape(*descriptor, drop.point, units_per_metre);
		shape->set_position(shape->get_position() + get_offset_to_rest_on(shape->get_world_bounding_box(), drop.point));
		core->get_node_manager()->add_node(shape);
		finish_placing(shape, drop);
		return;
	}

	const auto descriptor = Node_Factory::load_light_descriptor(file, error);
	if (!descriptor)
	{
		set_status("The light \"" + name_of(drop.path) + "\" could not be loaded: " + error, true);
		return;
	}
	// a point light or a spotlight hangs above the point, so that it lights what is under it; a directional light, whose position only
	// places its gizmo, rests on the point with its gizmo, as a shape does
	const bool  is_directional{ descriptor->type == Light_Type::DIRECTIONAL_LIGHT };
	const float height{ is_directional ? 0.0f : DROPPED_LIGHT_HEIGHT_METRES * units_per_metre };
	const auto  light = Node_Factory::create_light(*descriptor, drop.point + glm::vec3{ 0.0f, height, 0.0f }, units_per_metre);
	const auto  gizmo = light->get_gizmo();
	if (const auto directional_light = std::dynamic_pointer_cast<Directional_Light>(light); directional_light && gizmo)
		directional_light->set_position(
			directional_light->get_position() + get_offset_to_rest_on(gizmo->get_world_bounding_box(), drop.point));
	if (gizmo)
		core->get_node_manager()->add_node(gizmo); // the gizmo is registered for picking, before its light
	core->get_node_manager()->add_node(light);
	finish_placing(light, drop, height);
}

void Assets_Window::finish_placing(const std::shared_ptr<Node>& node, const Scene_Drop& drop, float height)
{
	// what a drop creates becomes the selection (which unselects the assets)
	Core::get_instance()->get_selection_manager()->set_selected_node_id(node->get_id());
	selection.clear();
	std::ostringstream text;
	text << std::fixed << std::setprecision(2) << "Placed \"" << node->get_name() << "\" ";
	if (height > 0.0f)
		text << height << " units above " << drop.surface << ", over";
	else
		text << "on " << drop.surface << ", at";
	text << " the point (" << drop.point.x << ", " << drop.point.y << ", " << drop.point.z << ").";
	set_status(text.str(), false);
}

std::shared_ptr<Material> Assets_Window::take_material_to_edit()
{
	return std::exchange(material_to_edit, nullptr);
}

std::optional<fs::path> Assets_Window::take_new_material_folder()
{
	return std::exchange(new_material_folder, std::nullopt);
}

bool Assets_Window::save_new_material(const std::shared_ptr<Material>& material, const fs::path& folder)
{
	const fs::path file = Material_Library::make_new_descriptor_path(material->get_name(), folder);
	std::string    error;
	if (!Material_Library::save(*material, file, error))
	{
		set_status("The material \"" + material->get_name() + "\" could not be saved: " + error, true);
		return false;
	}
	refresh();
	std::error_code code;
	const fs::path  path = fs::relative(file, registry.get_root(), code);
	if (!code && exists(path.generic_string()))
		selection.select(path.generic_string());
	set_status("Created the material \"" + material->get_name() + "\" in \"" + path.generic_string() + "\".", false);
	return true;
}

void Assets_Window::draw_new_asset_menu_items()
{
	if (ImGui::MenuItem("New Folder"))
		request_new_folder();
	if (ImGui::MenuItem("New Material"))
		new_material_folder = registry.get_root() / current_folder;
	ImGui::Separator();
	if (ImGui::MenuItem("Import Model..."))
		open_import_dialog(Import_Kind::MODEL);
	if (ImGui::MenuItem("Import Skybox..."))
		open_import_dialog(Import_Kind::SKYBOX);
	if (ImGui::MenuItem("Import Textures..."))
		open_import_dialog(Import_Kind::TEXTURES);
}

std::string Assets_Window::get_selection_duplicate_error() const
{
	if (selection.get_paths().size() != 1)
		return "Select one asset to duplicate it";
	const std::string& path  = selection.get_paths().front();
	const Asset*       asset = registry.find_by_path(path);
	if (asset != nullptr && asset->type == Asset_Type::MATERIAL)
		return {};
	return registry.get_duplicate_error(path);
}

void Assets_Window::duplicate_selection()
{
	if (!get_selection_duplicate_error().empty())
		return;
	const std::string  path{ selection.get_paths().front() };
	const Asset* const asset = registry.find_by_path(path);
	if (asset == nullptr)
		return;
	warnings.clear();

	std::string error;
	if (asset->type == Asset_Type::MATERIAL)
	{ // the copy of a material needs a name of its own, so it is made by the material library, and saved next to the original
		const fs::path file     = registry.get_root() / path;
		const auto     material = find_or_load_material(file, error);
		if (!material)
		{
			set_status("The material \"" + name_of(path) + "\" could not be loaded: " + error, true);
			return;
		}
		save_new_material(Core::get_instance()->get_material_library()->duplicate(*material), file.parent_path());
		return;
	}

	fs::path copy;
	if (!registry.duplicate(path, copy, error))
	{
		set_status("\"" + name_of(path) + "\" was not duplicated: " + error, true);
		return;
	}
	selection.select(copy.generic_string());
	set_status("Duplicated \"" + name_of(path) + "\" as \"" + name_of(copy.generic_string()) + "\".", false);
}

void Assets_Window::open_import_dialog(Import_Kind kind)
{
	import_kind   = kind;
	import_folder = current_folder;

	IGFD::FileDialogConfig config;
	config.path  = import_source_directory;
	config.flags = ImGuiFileDialogFlags_Modal;
	const char* title{ "Import a Model" };
	const char* filters{ "Models{.obj,.fbx,.dae,.gltf,.glb,.stl,.ply,.3ds,.blend}" };
	config.countSelectionMax = 1;
	if (kind == Import_Kind::SKYBOX)
	{
		title                    = "Import a Skybox (one .hdr image, or the six images of a cubemap)";
		filters                  = "Skyboxes{.hdr,.png,.jpg,.jpeg}";
		config.countSelectionMax = 6;
	}
	else if (kind == Import_Kind::TEXTURES)
	{
		title                    = "Import Textures";
		filters                  = "Images{.png,.jpg,.jpeg,.bmp,.tga}";
		config.countSelectionMax = 0; // any number
	}
	ImGuiFileDialog::Instance()->OpenDialog(IMPORT_DIALOG_KEY, title, filters, config);
}

void Assets_Window::draw_import_dialog()
{
	const ImGuiIO& io = ImGui::GetIO();
	ImGui::SetNextWindowSize(ImVec2{ IMPORT_DIALOG_WIDTH, IMPORT_DIALOG_HEIGHT }, ImGuiCond_Appearing);
	ImGui::SetNextWindowPos(
		ImVec2{ io.DisplaySize.x * 0.5f - IMPORT_DIALOG_WIDTH * 0.5f, io.DisplaySize.y * 0.5f - IMPORT_DIALOG_HEIGHT * 0.5f },
		ImGuiCond_Appearing);
	if (!ImGuiFileDialog::Instance()->Display(IMPORT_DIALOG_KEY))
		return;

	if (ImGuiFileDialog::Instance()->IsOk())
	{
		std::vector<fs::path> files;
		for (const auto& [name, file] : ImGuiFileDialog::Instance()->GetSelection()) files.emplace_back(file);
		if (files.empty()) // a typed file name is not part of the selection
			files.emplace_back(ImGuiFileDialog::Instance()->GetFilePathName());
		import_source_directory = ImGuiFileDialog::Instance()->GetCurrentPath();
		import_files(import_kind, files, import_folder);
	}
	ImGuiFileDialog::Instance()->Close();
}

void Assets_Window::import_files(Import_Kind kind, const std::vector<fs::path>& files, const std::string& folder)
{
	warnings.clear();
	std::string                error;
	std::optional<Import_Plan> plan;
	if (kind == Import_Kind::SKYBOX)
		plan = Asset_Importer::plan_skybox(files, error);
	else if (kind == Import_Kind::TEXTURES)
		plan = Asset_Importer::plan_textures(files, error);
	else if (files.size() == 1)
		plan = Asset_Importer::plan_model(files.front(), error);
	else
		error = "One model is imported at a time";

	std::vector<fs::path> created;
	if (!plan || !registry.import_files(plan->files, folder, plan->new_folder, created, error))
	{
		set_status("Nothing was imported. " + error + ".", true);
		return;
	}

	// what was imported becomes the selection: the model (the window shows the folder that holds it, ready to be dragged onto the
	// scene), the skybox, or the textures
	selection.clear();
	current_folder = folder;
	if (kind == Import_Kind::MODEL)
	{
		const std::string model = (created.front() / plan->main_file).generic_string();
		current_folder          = parent_of(model);
		selection.select(model);
	}
	else if (kind == Import_Kind::SKYBOX)
		selection.select(created.front().generic_string());
	else
		for (const fs::path& path : created) selection.toggle(path.generic_string());

	const std::string into{ folder.empty() ? std::string{ "assets" } : folder };
	std::string       what;
	if (kind == Import_Kind::TEXTURES)
		what = std::to_string(created.size()) + " texture(s)";
	else
		what = "\"" + name_of(created.front().generic_string()) + "\"" +
			(kind == Import_Kind::MODEL ? " (" + std::to_string(plan->files.size()) + " file(s))" : std::string{});
	set_status("Imported " + what + " into \"" + into + "\".", false);
	warnings = plan->warnings;
	for (const std::string& warning : warnings) std::cerr << "[WARNING::ASSETS_WINDOW::import_files] " << warning << std::endl;
}

void Assets_Window::draw_drag_source(const std::string& path)
{
	if (!ImGui::BeginDragDropSource())
		return;

	// dragging an item that is not selected drags only that item, which becomes the selection
	if (!selection.is_selected(path))
	{
		selection.select(path);
		Core::get_instance()->get_selection_manager()->clear_selection();
	}
	dragged_paths = selection.get_top_level_paths();

	const int count = static_cast<int>(dragged_paths.size());
	ImGui::SetDragDropPayload(ITEMS_PAYLOAD, &count, sizeof(count));
	if (count == 1)
		ImGui::TextUnformatted(name_of(dragged_paths.front()).c_str());
	else
		ImGui::Text("%d items", count);
	ImGui::EndDragDropSource();
}

void Assets_Window::draw_drop_target(const std::string& folder)
{
	if (!ImGui::BeginDragDropTarget())
		return;
	drop_target_found = true;

	// only the items of this window are accepted (the Scene Graph window drags nodes)
	const ImGuiPayload* dragged = ImGui::GetDragDropPayload();
	if (dragged != nullptr && dragged->IsDataType(ITEMS_PAYLOAD))
	{
		const std::string error = get_drop_error(folder);
		if (error.empty())
		{
			if (ImGui::AcceptDragDropPayload(ITEMS_PAYLOAD) != nullptr)
			{
				pending_move_folder = folder;
				has_pending_move    = true;
			}
		}
		else
			refuse_dragged_items(error);
	}
	ImGui::EndDragDropTarget();
}

void Assets_Window::draw_refusing_target(const std::string& reason)
{
	if (!ImGui::BeginDragDropTarget())
		return;
	drop_target_found = true;

	const ImGuiPayload* dragged = ImGui::GetDragDropPayload();
	if (dragged != nullptr && dragged->IsDataType(ITEMS_PAYLOAD))
		refuse_dragged_items(reason);
	ImGui::EndDragDropTarget();
}

void Assets_Window::refuse_on_empty_space()
{
	// the space of a list that is not a target: it is not a folder, so the items are refused
	if (!drop_target_found)
		draw_refusing_target("Items are dropped onto a folder, here or in the path bar");
}

void Assets_Window::refuse_dragged_items(const std::string& reason)
{
	// while the items are over the target, the reason is next to the cursor
	Tooltip::show(reason);

	// the payload is only taken (without highlighting the target) to know when the items are dropped, which is when the
	// reason is also written in the status of the window, where it stays
	const ImGuiPayload* dropped =
		ImGui::AcceptDragDropPayload(ITEMS_PAYLOAD, ImGuiDragDropFlags_AcceptBeforeDelivery | ImGuiDragDropFlags_AcceptNoDrawDefaultRect);
	if (dropped != nullptr && dropped->IsDelivery())
		set_status("Nothing was moved. " + reason + ".", true);
}

std::string Assets_Window::get_drop_error(const std::string& folder) const
{
	if (dragged_paths.empty())
		return "There is nothing to move";

	for (const std::string& path : dragged_paths)
	{
		const std::string error = registry.get_move_error(path, folder);
		if (!error.empty())
			return "\"" + name_of(path) + "\": " + error;
	}
	return {};
}

std::string Assets_Window::get_scene_drop_error(double framebuffer_x, double framebuffer_y, Scene_Drop& drop, std::string& action) const
{
	if (dragged_paths.size() != 1)
		return "Drop one asset at a time onto the scene";
	const Asset* asset = registry.find_by_path(dragged_paths.front());
	if (asset == nullptr)
		return "A folder cannot be dropped onto the scene";

	drop.path              = asset->path.generic_string();
	drop.type              = asset->type;
	const auto        core = Core::get_instance();
	const std::string name{ name_of(drop.path) };
	switch (asset->type)
	{
		case Asset_Type::MODEL:
		case Asset_Type::SHAPE:
		case Asset_Type::LIGHT:
		{
			// on the surface under the cursor, or else on the ground plane (y = 0) where the cursor's ray meets it within the far plane
			if (const std::optional<glm::vec3> point = core->find_surface_point(framebuffer_x, framebuffer_y))
				drop.point = *point;
			else
			{
				const std::optional<Ray>   ray      = core->get_scene_ray(framebuffer_x, framebuffer_y);
				const auto&                camera   = core->get_scene_manager()->get_camera();
				const std::optional<float> distance = ray ? ray->intersect_horizontal_plane(0.0f) : std::nullopt;
				if (!distance || !camera || *distance > camera->get_far_plane())
					return "There is no surface under the cursor, and the ground plane (y = 0) is not in view there";
				drop.point        = ray->at(*distance);
				drop.is_on_ground = true;
			}
			action = "Place \"" + name + "\" here";
			return {};
		}
		case Asset_Type::SKYBOX:
			if (name.ends_with(".skybox.json"))
				return "Skybox descriptors cannot be loaded yet";
			action = "Use \"" + name + "\" as the skybox";
			return {};
		case Asset_Type::MATERIAL:
		{
			// onto the model under the cursor, found by picking (every frame while the material is dragged over the scene)
			const std::shared_ptr<Node> node  = core->find_node_at(framebuffer_x, framebuffer_y);
			const std::string           error = get_material_target_error(node.get());
			if (!error.empty())
				return error;
			drop.node_id = node->get_id();
			action       = "Give \"" + name + "\" to \"" + node->get_name() + "\"";
			return {};
		}
		default: return Asset_Registry::to_string(asset->type) + " assets cannot be dropped onto the scene";
	}
}

std::string Assets_Window::describe_drop_surface(double framebuffer_x, double framebuffer_y, const Scene_Drop& drop)
{
	if (drop.is_on_ground)
		return "the ground plane (y = 0)";

	const auto                  core = Core::get_instance();
	const std::shared_ptr<Node> node = core->find_node_at(framebuffer_x, framebuffer_y);
	if (node && !core->get_renderer()->is_transparent(*node)) // a transparent node can be in front of the surface of the point
	{
		const Bounding_Box box{ node->get_world_bounding_box() };
		if (box.is_valid())
		{ // the point is read from the depth of the surface, so a small margin allows for its precision
			const glm::vec3 margin{ 0.02f * glm::length(box.get_max() - box.get_min()) +
									0.01f * core->get_scene_manager()->get_units_per_metre() };
			if (glm::all(glm::greaterThanEqual(drop.point, box.get_min() - margin)) &&
				glm::all(glm::lessThanEqual(drop.point, box.get_max() + margin)))
				return "\"" + node->get_name() + "\"";
		}
	}
	return "the surface under the cursor";
}

void Assets_Window::refuse_scene_drop(const std::string& reason)
{
	// as refuse_dragged_items, but nothing is placed rather than moved (the reason is shown at the end of draw)
	scene_drop_text = reason;
	const ImGuiPayload* dropped =
		ImGui::AcceptDragDropPayload(ITEMS_PAYLOAD, ImGuiDragDropFlags_AcceptBeforeDelivery | ImGuiDragDropFlags_AcceptNoDrawDefaultRect);
	if (dropped != nullptr && dropped->IsDelivery())
		set_status("Nothing was placed. " + reason + ".", true);
}

std::string Assets_Window::get_material_target_error(const Node* node)
{
	if (node == nullptr)
		return "Drop the material onto a model";
	if (node->get_gizmo_type() != Gizmo_Type::NONE)
		return "A material is given to a model, not to a light";
	switch (node->get_type())
	{
		case Node_Type::MODEL:
		case Node_Type::ASSIMP_MODEL:
		case Node_Type::SHAPE_MODEL: return {};
		case Node_Type::CAMERA: return "A material is given to a model, not to the camera";
		case Node_Type::LIGHT: return "A material is given to a model, not to a light";
		default: return "A material is given to a model, not to a group";
	}
}

void Assets_Window::draw_node_highlight(const Node& node)
{
	const auto           core   = Core::get_instance();
	const auto&          camera = core->get_scene_manager()->get_camera();
	const Scene_Viewport viewport{ core->get_scene_viewport() };
	const Bounding_Box   box{ node.get_world_bounding_box() };
	if (!camera || !box.is_valid() || viewport.width == 0 || viewport.height == 0)
		return;

	// the eight corners of the box on the screen, in the coordinates of the GUI (a box that reaches behind the camera is not framed)
	const glm::mat4 projection_view{ camera->get_projection_matrix(viewport.width, viewport.height) * camera->get_view_matrix() };
	const ImGuiIO&  io = ImGui::GetIO();
	ImVec2          low{ FLT_MAX, FLT_MAX }, high{ -FLT_MAX, -FLT_MAX };
	for (int corner{ 0 }; corner < 8; ++corner)
	{
		const glm::vec3 point{ (corner & 1) ? box.get_max().x : box.get_min().x,
							   (corner & 2) ? box.get_max().y : box.get_min().y,
							   (corner & 4) ? box.get_max().z : box.get_min().z };
		const glm::vec4 clip{ projection_view * glm::vec4{ point, 1.0f } };
		if (clip.w <= 1e-6f)
			return;
		const float x = (viewport.x + (clip.x / clip.w + 1.0f) * 0.5f * viewport.width) / io.DisplayFramebufferScale.x;
		const float y = (viewport.y + (1.0f - clip.y / clip.w) * 0.5f * viewport.height) / io.DisplayFramebufferScale.y;
		low           = ImVec2{ std::min(low.x, x), std::min(low.y, y) };
		high          = ImVec2{ std::max(high.x, x), std::max(high.y, y) };
	}

	// drawn over the scene only (the frame is cut at the edges of the scene viewport)
	ImDrawList*  draw_list = ImGui::GetForegroundDrawList();
	const ImVec2 area_min{ viewport.x / io.DisplayFramebufferScale.x, viewport.y / io.DisplayFramebufferScale.y };
	const ImVec2 area_max{ (viewport.x + viewport.width) / io.DisplayFramebufferScale.x,
						   (viewport.y + viewport.height) / io.DisplayFramebufferScale.y };
	draw_list->PushClipRect(area_min, area_max, true);
	draw_list->AddRect(low, high, ImGui::GetColorU32(ImGuiCol_DragDropTarget), 0.0f, 0, 2.0f);
	draw_list->PopClipRect();
}

std::shared_ptr<Material> Assets_Window::find_loaded_material(const fs::path& file)
{
	for (const auto& material : Core::get_instance()->get_material_library()->get_materials())
	{
		std::error_code code;
		if (!material->get_file_path().empty() && fs::equivalent(material->get_file_path(), file, code))
			return material;
	}
	return nullptr;
}

std::shared_ptr<Material> Assets_Window::get_loaded_material(const std::string& path)
{
	// a material that was added to the library may be the one of a file that had none
	const std::size_t library_size = Core::get_instance()->get_material_library()->get_materials().size();
	if (library_size != loaded_material_cache_library_size)
	{
		loaded_material_cache.clear();
		loaded_material_cache_library_size = library_size;
	}
	auto cached = loaded_material_cache.find(path);
	if (cached == loaded_material_cache.end())
		cached = loaded_material_cache.emplace(path, find_loaded_material(registry.get_root() / path)).first;
	return cached->second.lock();
}

std::shared_ptr<Material> Assets_Window::find_or_load_material(const fs::path& file, std::string& error) const
{
	if (auto material = find_loaded_material(file))
		return material;

	// not in the library yet: loaded with the shaders of the library, and added to it (with a numeric suffix if its name is taken)
	auto                      core     = Core::get_instance();
	std::shared_ptr<Material> material = Material_Library::load_file(file, *core->get_shader_library(), error);
	return material ? core->get_material_library()->add(material) : nullptr;
}

void Assets_Window::move_items(const std::vector<std::string>& paths, const std::string& folder)
{
	std::size_t              moved = 0;
	std::string              errors;
	std::vector<std::string> moved_warnings;
	for (const std::string& path : paths)
	{
		fs::path    new_path;
		std::string error;
		if (registry.move(path, folder, new_path, error))
		{
			++moved;
			const std::string moved_path = new_path.generic_string();
			Core::get_instance()->get_material_library()->retarget_files(registry.get_root() / path, registry.get_root() / new_path);
			selection.retarget(path, moved_path);
			if (is_same_or_inside(current_folder, path))
				current_folder = moved_path + current_folder.substr(path.size());
			for (const std::string& warning : registry.get_warnings()) moved_warnings.push_back(warning);
		}
		else
			errors += (errors.empty() ? "" : " ") + std::string{ "\"" } + name_of(path) + "\": " + error + ".";
	}

	clear_file_caches();
	warnings = moved_warnings;
	fix_current_folder();

	// the items that left the folder that is shown are no longer selected, so that an operation never acts on items that
	// the user does not see (when the search shows the items of every folder, they all stay selected)
	if (search_buffer[0] == '\0')
		selection.keep_if([this](const std::string& path) { return parent_of(path) == current_folder; });

	const std::string target = folder.empty() ? std::string{ "the assets directory" } : "\"" + name_of(folder) + "\"";
	if (errors.empty())
		set_status("Moved " + std::to_string(moved) + " item(s) to " + target + ".", false);
	else
		set_status("Moved " + std::to_string(moved) + " item(s) to " + target + ". " + errors, true);
}

void Assets_Window::click_row(const std::string& path, const std::vector<std::string>& ordered_paths)

{
	const ImGuiIO& io = ImGui::GetIO();
	if (io.KeyShift)
		selection.select_range(ordered_paths, path);
	else if (io.KeyCtrl)
		selection.toggle(path);
	else
		selection.select(path);

	// an asset that is selected is the selection of the App, so what was selected in the scene is not
	if (!selection.is_empty())
		Core::get_instance()->get_selection_manager()->clear_selection();
}

std::vector<Assets_Window::Row> Assets_Window::get_rows()
{
	std::vector<Row> rows;

	if (search_buffer[0] != '\0')
	{ // the search looks for assets in every folder
		const std::string wanted = to_lowercase(search_buffer.data());
		for (const Asset& asset : registry.get_assets())
			if (to_lowercase(asset.name).find(wanted) != std::string::npos)
				rows.push_back(
					{ asset.path.generic_string(),
					  asset.path.generic_string(),
					  Asset_Registry::to_string(asset.type),
					  false,
					  get_asset_icon(asset),
					  grid_label_of(asset) });
		return rows;
	}

	for (const std::string& folder : get_subfolders(current_folder))
		rows.push_back({ folder, name_of(folder), "Folder", true, Asset_Icon::FOLDER, name_of(folder) });
	for (const Asset* asset : registry.get_assets_in_folder(current_folder))
		rows.push_back(
			{ asset->path.generic_string(),
			  name_of(asset->path.generic_string()),
			  Asset_Registry::to_string(asset->type),
			  false,
			  get_asset_icon(*asset),
			  grid_label_of(*asset) });
	return rows;
}

std::vector<std::string> Assets_Window::get_subfolders(const std::string& folder) const
{
	std::vector<std::string> subfolders;
	for (const fs::path& candidate : registry.get_folders())
		if (parent_of(candidate.generic_string()) == folder)
			subfolders.push_back(candidate.generic_string());
	return subfolders;
}

bool Assets_Window::is_folder(const std::string& path) const
{
	const auto& folders = registry.get_folders();
	return std::any_of(folders.begin(), folders.end(), [&path](const fs::path& folder) { return folder.generic_string() == path; });
}

bool Assets_Window::exists(const std::string& path) const
{
	return registry.find_by_path(path) != nullptr || is_folder(path);
}

std::uintmax_t Assets_Window::get_file_size(const std::string& path)
{
	const auto cached = size_cache.find(path);
	if (cached != size_cache.end())
		return cached->second;

	// a skybox that is a folder has no size of its own
	std::error_code error;
	const fs::path  file = registry.get_root() / path;
	std::uintmax_t  size = fs::is_regular_file(file, error) ? fs::file_size(file, error) : 0;
	if (error)
		size = 0;
	size_cache[path] = size;
	return size;
}

void Assets_Window::fill_properties(const std::string& path)
{
	properties_path = path;
	properties_rows.clear();

	const fs::path absolute_path = registry.get_root() / path;
	const Asset*   asset         = registry.find_by_path(path);

	properties_rows.push_back({ "Type", asset ? Asset_Registry::to_string(asset->type) : "Folder" });
	properties_rows.push_back({ "Path", path });
	properties_rows.push_back({ "Location", absolute_path.string() });
	if (asset && asset->type != Asset_Type::SKYBOX)
		properties_rows.push_back({ "Size", format_size(get_file_size(path)) });

	if (!asset)
	{ // a folder: what it holds
		properties_rows.push_back({ "Assets", std::to_string(registry.get_assets_in_folder(path, true).size()) });
		std::size_t folders = 0;
		for (const fs::path& folder : registry.get_folders())
			if (folder.generic_string().starts_with(path + "/"))
				++folders;
		properties_rows.push_back({ "Subfolders", std::to_string(folders) });
	}
	else if (asset->type == Asset_Type::SKYBOX && fs::is_directory(absolute_path))
		properties_rows.push_back({ "Cubemap", "six images (posx, negx, posy, negy, posz, negz)" });
	else if (asset->type == Asset_Type::MATERIAL)
	{ // what the descriptor of a material says
		std::ifstream      stream{ absolute_path, std::ios::binary };
		std::ostringstream text;
		text << stream.rdbuf();
		std::string error;
		const auto  descriptor = Material_Library::parse_descriptor(text.str(), absolute_path.parent_path(), error);
		if (!descriptor)
			properties_rows.push_back({ "Descriptor", "cannot be read: " + error });
		else
		{
			properties_rows.push_back({ "Material", descriptor->name });
			properties_rows.push_back({ "Shader", descriptor->shader_name });
			properties_rows.push_back({ "Environment", to_text(descriptor->environment_mode) });
			properties_rows.push_back({ "Instancing", descriptor->supports_instancing ? "supported" : "not supported" });
			if (!descriptor->parameters.empty())
			{
				properties_rows.push_back({ "Parameters", "" });
				for (const auto& [name, value] : descriptor->parameters) properties_rows.push_back({ name, to_text(value) });
			}
			if (!descriptor->texture_paths.empty())
			{
				properties_rows.push_back({ "Textures", "" });
				for (const auto& [slot, texture] : descriptor->texture_paths)
					properties_rows.push_back(
						{ slot, texture.lexically_normal().lexically_relative(registry.get_root()).generic_string() });
			}
		}
	}

	// the assets that use it
	const std::vector<fs::path> users = registry.find_users(path);
	if (!users.empty())
	{
		properties_rows.push_back({ "Used by", "" });
		for (std::size_t i = 0; i < users.size() && i < MAX_LISTED_ITEMS; ++i)
			properties_rows.push_back({ "-", users[i].generic_string() });
		if (users.size() > MAX_LISTED_ITEMS)
			properties_rows.push_back({ "-", "and " + std::to_string(users.size() - MAX_LISTED_ITEMS) + " more" });
	}
}

void Assets_Window::set_status(const std::string& text, bool is_error)
{
	status          = text;
	status_is_error = is_error;
	if (is_error)
		std::cerr << "[WARNING::ASSETS_WINDOW::set_status] " << text << std::endl;
	else
		std::cout << "[INFO::ASSETS_WINDOW::set_status] " << text << std::endl;
}

void Assets_Window::fix_current_folder()
{
	while (!current_folder.empty() && !is_folder(current_folder)) current_folder = parent_of(current_folder);
}

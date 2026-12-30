/*
 * GUI.cpp
 * This file implements the GUI class, which is used to create a graphical user interface
 * using the ImGui library.
 * The engine will use this class to create a windows to display information about the scene
 * and allow the user to interact with it, e.g. change certain parameters or create new objects.
 */

#include <algorithm>
#include <array>
#include <cctype> // for std::tolower and std::toupper
#include <cmath>  // for std::abs and std::lround
#include <cstdint>
#include <cstdio> // for std::snprintf
#include <filesystem>
#include <limits> // for std::numeric_limits
#include <set>
#include <string>
#include <sstream>
#include <variant>

#include "Gui.h"
#include "Gui_Widgets.h"
#include "Tooltip.h"
#include "ImGuiFileDialog.h"

#include "core/Core.h"
#include "core/Node.h"
#include "core/camera/Camera.h"
#include "core/light/Light.h"
#include "core/light/Directional_Light.h"
#include "core/light/Point_Light.h"
#include "core/light/Spotlight.h"
#include "core/model/mesh/Mesh.h"
#include "core/model/mesh/Mesh_Geometry.h"
#include "core/managers/Node_Manager.h"
#include "core/managers/Selection_Manager.h"
#include "core/managers/Scene_Manager.h"
#include "core/managers/Input_Manager.h"
#include "core/renderer/Renderer.h"
#include "core/shader/Shader.h"
#include "core/shader/Shader_Library.h"
#include "core/material/Material.h"
#include "core/material/Material_Library.h"
#include "core/material/Object_Parameters.h"
#include "core/texture/Texture.h"
#include "core/utils/string/String_Utils.h"

// Namespaces
// ----------
// Namespace for the layout of the drag fields (unnamed to limit scope to this file)
namespace
{
	// The narrowest that a drag field gets to leave room for the button next to it
	constexpr float MIN_DRAG_FIELD_WIDTH{ 50.0f };
	// The narrowest that the three fields and the button of a color get to stay next to their label
	constexpr float MIN_COLOR_FIELDS_WIDTH{ 180.0f };

	// Returns the width of a drag field that takes the place of an input field of the given width and its two arrow buttons, so that
	// the layout of the windows does not change. In a narrow window the field is narrower, so that the button that follows it in the
	// line keeps the given width
	float drag_field_width(float input_field_width, float button_width)
	{
		const float spacing{ ImGui::GetStyle().ItemSpacing.x };
		const float full_width{ input_field_width + 2.0f * (ImGui::GetFrameHeight() + spacing) };
		return std::clamp(
			ImGui::GetContentRegionAvail().x - spacing - button_width,
			std::min(MIN_DRAG_FIELD_WIDTH, full_width),
			full_width);
	}

	// Draws the Reset button that follows a drag field, which takes the rest of the line and is never narrower than the given width.
	// Returns true if it was pressed
	bool draw_reset_button(float min_width, float height)
	{
		return ImGui::Button("Reset", ImVec2{ std::max(ImGui::GetContentRegionAvail().x, min_width), height });
	}
} // namespace

// Static Attributes
// -----------------
bool GUI::proportional_scaling{ true }; // propertional scaling flag is true by default

// Constructors
// ------------
GUI::GUI() :
	medium_font{ nullptr }, // medium font for the GUI (default font) is nullptr initially
	bold_font{ nullptr }    // bold font for the GUI is nullptr initially
{
	init_gui_layout_attributes(); // initialize the display size-independent layout attributes
	// initialize the positions and sizes of the GUI windows to default values
	// (since they require the ImGui context to be created first to access the ImGui IO object)
	// (each attribute is assigned separately, since chaining them with commas would only assign the last one)
	scene_graph_window_position = properties_window_position = ImVec2{ 0.0f, 0.0f };
	debug_window_position                                    = ImVec2{ 0.0f, 0.0f };
	assets_window_position                                   = ImVec2{ 0.0f, 0.0f };
	assets_window_size                                       = ImVec2{ 0.0f, 0.0f };
	scene_graph_window_size = properties_window_size = ImVec2{ 0.0f, 0.0f };
	debug_window_size                                = ImVec2{ 0.0f, 0.0f };
	// initialize the flags for the windows to prevent focus on the first frame
	scene_graph_window_just_appeared = true;
	properties_window_just_appeared  = true;
	debug_window_just_appeared       = true;
}

// Destructor
// ----------
GUI::~GUI() {}

// Public Methods
// --------------
void GUI::configure()
{
	ImGuiIO& io = ImGui::GetIO();
	io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard; // enable keyboard controls
	io.ConfigFlags |= ImGuiConfigFlags_NavEnableGamepad;  // enable gamepad controls

	// button behavior configuration
	// faster button repeat when held down
	io.KeyRepeatDelay = 0.25f; // delay before repeating starts (in seconds)
	io.KeyRepeatRate  = 0.05f; // rate at which the button is repeated (seconds between repeats)

	configure_gui_style(); // configure the ImGui style (fonts, colors, etc.)
}

void GUI::draw()
{
	// the selection of the App is either something of the scene or assets: selecting something of the scene (in the
	// viewport or in the Scene Graph window) unselects the assets (selecting an asset unselects the scene itself)
	// an asset dropped onto the scene in the last frame is placed first, so that what it creates is selected in this frame
	assets_window.place_dropped_asset();

	const std::uint32_t scene_selection_id = Core::get_instance()->get_selection_manager()->get_selected_node_id();
	if (scene_selection_id != 0 && scene_selection_id != last_scene_selection_id)
		assets_window.clear_selection();
	last_scene_selection_id = scene_selection_id;

	configure_gui_layout();         // configure the layout of the GUI windows based on the display size
	draw_gui_windows();             // draw the GUI windows (information, settings, and create Windows)
	draw_gbuffer_overview_labels(); // the names of the tiles of the G-Buffer Overview (only while it is shown)
	draw_path_difference_label();   // the difference of the Forward and Deferred Difference view (only while it is shown)
	draw_shadow_map_label();        // the light and the box of the map of the Shadow Map view (only while it is shown)
	handle_gui_input();             // handle ImGui input (mouse and keyboard)
}

// Private methods
// ---------------
void GUI::init_gui_layout_attributes()
{
	// the default layout: each bar takes a quarter of the width of the display; the Scene Graph takes a little more than half of
	// the left bar, and the Properties window a little more than half of the right bar
	left_bar_relative_width  = 0.25f;
	right_bar_relative_width = 0.25f;
	left_bar_shares          = { 0.55f, 0.45f };
	right_bar_shares         = { 0.55f, 0.45f };
}

void GUI::configure_gui_style()
{
	ImGuiIO&    io    = ImGui::GetIO();    // get ImGui IO object for font and style settings
	ImGuiStyle& style = ImGui::GetStyle(); // get the ImGui style object

	// add custom fonts to the ImGui context, setting one as the default font, with the alphabets that they have (by default, ImGui
	// loads only the letters of the Western European languages), so that the names of folders and files can be read. Any other
	// letter is drawn as '?'. ImGui keeps the pointer to the ranges until it builds the fonts
	static constexpr ImWchar GLYPH_RANGES[]{
		0x0020, 0x024F, // Latin, with the letters with accents of the European languages
		0x0370, 0x052F, // Greek and Cyrillic
		0x1E00, 0x1EFF, // more Latin letters (Vietnamese, for example)
		0x2010, 0x2026, // dashes, quotation marks, and the ellipsis
		0x20AC, 0x20AC, // the euro sign
		0,
	};
	io.Fonts->AddFontDefault();
	const auto add_font = [&io](const char* file) {
		return io.Fonts->AddFontFromFileTTF(Core::get_instance()->get_resource_path(file).c_str(), 16.0f, nullptr, GLYPH_RANGES);
	};
	ImFont* mediumFont = add_font("fonts/RobotoMono-Medium.ttf");
	ImFont* boldFont   = add_font("fonts/RobotoMono-Bold.ttf");
	io.FontDefault     = mediumFont; // set the medium font as the default font
	// set the member fonts for the GUI class
	medium_font = mediumFont;
	bold_font   = boldFont;

	// soften the edges of the ImGui windows and frames
	style.WindowRounding    = 4.0f;
	style.FrameRounding     = 3.0f;
	style.ScrollbarRounding = 3.0f;
	style.GrabRounding      = 3.0f;

	// set the padding for the ImGui style
	style.WindowPadding    = ImVec2(12.0f, 12.0f); // padding between the window border and its content
	style.FramePadding     = ImVec2(6.0f, 4.0f);   // padding between the frame border and its content
	style.WindowBorderSize = 1.0f;                 // thickness of the window border

	// set the ImGui color scheme to dark mode by default
	ImGui::StyleColorsDark();
	// change the color for all ImGui elements with an accent color to a purple hue,
	// leaving the rest of the colors unchanged
	ImVec4* colors                = style.Colors;
	colors[ImGuiCol_Text]         = ImVec4(0.18f, 0.20f, 0.24f, 1.00f);
	colors[ImGuiCol_TextDisabled] = ImVec4(0.42f, 0.44f, 0.48f, 1.00f);
	colors[ImGuiCol_WindowBg]     = ImVec4(0.88f, 0.89f, 0.90f, 0.98f);
	colors[ImGuiCol_ChildBg]      = ImVec4(0.84f, 0.86f, 0.88f, 1.00f);
	colors[ImGuiCol_PopupBg]      = ImVec4(0.90f, 0.91f, 0.92f, 0.98f);
	colors[ImGuiCol_Border]       = ImVec4(0.65f, 0.68f, 0.72f, 0.65f);
	colors[ImGuiCol_BorderShadow] = ImVec4(0.00f, 0.00f, 0.00f, 0.00f);

	colors[ImGuiCol_FrameBg]        = ImVec4(0.80f, 0.82f, 0.85f, 1.00f);
	colors[ImGuiCol_FrameBgHovered] = ImVec4(0.95f, 0.80f, 0.65f, 0.60f);
	colors[ImGuiCol_FrameBgActive]  = ImVec4(0.95f, 0.75f, 0.55f, 0.80f);

	colors[ImGuiCol_TitleBg]          = ImVec4(0.78f, 0.80f, 0.83f, 1.00f);
	colors[ImGuiCol_TitleBgActive]    = ImVec4(0.95f, 0.60f, 0.25f, 1.00f);
	colors[ImGuiCol_TitleBgCollapsed] = ImVec4(0.82f, 0.84f, 0.87f, 0.75f);

	colors[ImGuiCol_MenuBarBg] = ImVec4(0.82f, 0.84f, 0.87f, 1.00f);

	colors[ImGuiCol_ScrollbarBg]          = ImVec4(0.82f, 0.84f, 0.87f, 1.00f);
	colors[ImGuiCol_ScrollbarGrab]        = ImVec4(0.90f, 0.58f, 0.30f, 0.80f);
	colors[ImGuiCol_ScrollbarGrabHovered] = ImVec4(0.95f, 0.65f, 0.35f, 1.00f);
	colors[ImGuiCol_ScrollbarGrabActive]  = ImVec4(0.98f, 0.55f, 0.20f, 1.00f);

	colors[ImGuiCol_CheckMark]        = ImVec4(0.95f, 0.55f, 0.20f, 1.00f);
	colors[ImGuiCol_SliderGrab]       = ImVec4(0.92f, 0.55f, 0.22f, 1.00f);
	colors[ImGuiCol_SliderGrabActive] = ImVec4(0.98f, 0.50f, 0.15f, 1.00f);

	colors[ImGuiCol_Button]        = ImVec4(0.95f, 0.58f, 0.25f, 1.00f);
	colors[ImGuiCol_ButtonHovered] = ImVec4(0.98f, 0.68f, 0.38f, 1.00f);
	colors[ImGuiCol_ButtonActive]  = ImVec4(0.90f, 0.48f, 0.18f, 1.00f);

	colors[ImGuiCol_Header]        = ImVec4(0.95f, 0.78f, 0.60f, 0.55f);
	colors[ImGuiCol_HeaderHovered] = ImVec4(0.95f, 0.70f, 0.48f, 0.80f);
	colors[ImGuiCol_HeaderActive]  = ImVec4(0.95f, 0.62f, 0.38f, 1.00f);

	colors[ImGuiCol_Separator]        = ImVec4(0.70f, 0.72f, 0.75f, 0.50f);
	colors[ImGuiCol_SeparatorHovered] = ImVec4(0.95f, 0.60f, 0.30f, 0.78f);
	colors[ImGuiCol_SeparatorActive]  = ImVec4(0.95f, 0.55f, 0.20f, 1.00f);

	colors[ImGuiCol_ResizeGrip]        = ImVec4(0.92f, 0.58f, 0.28f, 0.25f);
	colors[ImGuiCol_ResizeGripHovered] = ImVec4(0.95f, 0.62f, 0.32f, 0.67f);
	colors[ImGuiCol_ResizeGripActive]  = ImVec4(0.98f, 0.55f, 0.22f, 0.95f);

	colors[ImGuiCol_Tab]                 = ImVec4(0.78f, 0.80f, 0.83f, 1.00f);
	colors[ImGuiCol_TabHovered]          = ImVec4(0.95f, 0.70f, 0.45f, 1.00f);
	colors[ImGuiCol_TabSelected]         = ImVec4(0.95f, 0.58f, 0.25f, 1.00f);
	colors[ImGuiCol_TabSelectedOverline] = ImVec4(0.98f, 0.50f, 0.15f, 1.00f);
	colors[ImGuiCol_TabDimmed]           = ImVec4(0.75f, 0.77f, 0.80f, 1.00f);
	colors[ImGuiCol_TabDimmedSelected]   = ImVec4(0.88f, 0.65f, 0.42f, 1.00f);

	// the header of a table, such as the list of the file dialog, and the line below it
	colors[ImGuiCol_TableHeaderBg]     = ImVec4(0.75f, 0.77f, 0.80f, 1.00f);
	colors[ImGuiCol_TableBorderStrong] = ImVec4(0.65f, 0.68f, 0.72f, 1.00f);

	colors[ImGuiCol_TextSelectedBg]        = ImVec4(0.95f, 0.70f, 0.45f, 0.35f);
	colors[ImGuiCol_DragDropTarget]        = ImVec4(0.98f, 0.60f, 0.20f, 0.90f);
	colors[ImGuiCol_NavCursor]             = ImVec4(0.95f, 0.55f, 0.20f, 1.00f);
	colors[ImGuiCol_NavWindowingHighlight] = ImVec4(1.00f, 1.00f, 1.00f, 0.70f);
	colors[ImGuiCol_NavWindowingDimBg]     = ImVec4(0.80f, 0.80f, 0.80f, 0.20f);
	colors[ImGuiCol_ModalWindowDimBg]      = ImVec4(0.20f, 0.20f, 0.22f, 0.55f);
}

void GUI::configure_gui_layout()
{
	const ImGuiIO& io = ImGui::GetIO();
	layout_splitters.clear();

	// the windows of each side bar, from top to bottom
	const std::array<Bar_Window, 2> left_windows{
		Bar_Window{ show_scene_graph_window, &left_bar_shares[0], &scene_graph_window_position, &scene_graph_window_size },
		Bar_Window{ show_assets_window, &left_bar_shares[1], &assets_window_position, &assets_window_size }
	};
	const std::array<Bar_Window, 2> right_windows{
		Bar_Window{ show_properties_window, &right_bar_shares[0], &properties_window_position, &properties_window_size },
		Bar_Window{ show_debug_window, &right_bar_shares[1], &debug_window_position, &debug_window_size }
	};

	// the width of a bar in pixels, kept within its limits (a narrow display may not hold the smallest width), or 0 if none of
	// its windows is shown
	const auto bar_width = [&io](float relative_width, std::span<const Bar_Window> windows) {
		const bool any_shown = std::any_of(windows.begin(), windows.end(), [](const Bar_Window& window) { return window.is_shown; });
		if (!any_shown)
			return 0.0f;
		return std::min(std::max(relative_width * io.DisplaySize.x, MIN_BAR_WIDTH), MAX_BAR_RELATIVE_WIDTH * io.DisplaySize.x);
	};
	const float left_width  = bar_width(left_bar_relative_width, left_windows);
	const float right_width = bar_width(right_bar_relative_width, right_windows);

	lay_out_side_bar(left_windows, 0.0f, left_width, true);
	lay_out_side_bar(right_windows, io.DisplaySize.x - right_width, right_width, false);

	// the scene is drawn in the area that the bars leave, below the menu bar; the Core measures it in pixels of the framebuffer,
	// which differ from the coordinates of the GUI on high-DPI displays (each edge is rounded, so that the area and the bars meet)
	const ImVec2 scale{ io.DisplayFramebufferScale };
	const long   left{ std::lround(left_width * scale.x) };
	const long   right{ std::lround((io.DisplaySize.x - right_width) * scale.x) };
	const long   top{ std::lround(ImGui::GetFrameHeight() * scale.y) };
	const long   bottom{ std::lround(io.DisplaySize.y * scale.y) };
	scene_area_position = ImVec2{ left_width, ImGui::GetFrameHeight() };
	scene_area_size =
		ImVec2{ std::max(io.DisplaySize.x - right_width - left_width, 0.0f), std::max(io.DisplaySize.y - ImGui::GetFrameHeight(), 0.0f) };
	Core::get_instance()->set_scene_viewport(
		Scene_Viewport{ static_cast<GLint>(left),
						static_cast<GLint>(top),
						static_cast<GLuint>(std::max(right - left, 0L)),
						static_cast<GLuint>(std::max(bottom - top, 0L)) });
}

void GUI::lay_out_side_bar(std::span<const Bar_Window> windows, float left, float width, bool is_left_bar)
{
	if (width <= 0.0f)
		return; // the bar is not drawn

	// the bar spans the height below the menu bar; the windows shown divide it after the gaps above, between, and below them
	const float top         = ImGui::GetFrameHeight();
	const float height      = ImGui::GetIO().DisplaySize.y - top;
	std::size_t shown_count = 0;
	float       total_share = 0.0f;
	for (const auto& window : windows)
		if (window.is_shown)
		{
			++shown_count;
			total_share += *window.share;
		}
	const float available = std::max(height - LAYOUT_GAP * static_cast<float>(shown_count + 1), 0.0f);

	// each window is placed below the previous one, and a splitter fills the gap between two windows
	float             y{ top + LAYOUT_GAP };
	const Bar_Window* upper{ nullptr };
	float             upper_top{ 0.0f }, upper_height{ 0.0f };
	for (const auto& window : windows)
	{
		if (!window.is_shown)
			continue;
		const float window_height = total_share > 0.0f ? available * *window.share / total_share : 0.0f;
		*window.position          = ImVec2{ left + LAYOUT_GAP, y };
		*window.size              = ImVec2{ width - 2.0f * LAYOUT_GAP, window_height };
		if (upper)
		{
			Layout_Splitter splitter;
			splitter.label = std::string{ is_left_bar ? "##left_bar_gap_" : "##right_bar_gap_" } + std::to_string(layout_splitters.size());
			splitter.position    = ImVec2{ left + LAYOUT_GAP, y - LAYOUT_GAP };
			splitter.size        = ImVec2{ width - 2.0f * LAYOUT_GAP, LAYOUT_GAP };
			splitter.is_left_bar = is_left_bar;
			splitter.upper_share = upper->share;
			splitter.lower_share = window.share;
			splitter.upper_top   = upper_top;
			splitter.pair_height = upper_height + LAYOUT_GAP + window_height;
			layout_splitters.push_back(std::move(splitter));
		}
		upper        = &window;
		upper_top    = y;
		upper_height = window_height;
		y += window_height + LAYOUT_GAP;
	}

	// the inner edge of the bar: the gap between its windows and the rest of the display
	Layout_Splitter edge;
	edge.label       = is_left_bar ? "##left_bar_edge" : "##right_bar_edge";
	edge.position    = ImVec2{ is_left_bar ? left + width - LAYOUT_GAP : left, top };
	edge.size        = ImVec2{ LAYOUT_GAP, height };
	edge.is_bar_edge = true;
	edge.is_left_bar = is_left_bar;
	layout_splitters.push_back(std::move(edge));
}

void GUI::draw_layout_splitters()
{
	const ImGuiIO& io = ImGui::GetIO();

	// each splitter is an invisible window over its gap, so that it takes the mouse like the windows (and the camera does not)
	constexpr ImGuiWindowFlags flags{ ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
									  ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoNav };
	ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2{ 0.0f, 0.0f });
	ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
	ImGui::PushStyleVar(ImGuiStyleVar_WindowMinSize, ImVec2{ 1.0f, 1.0f });
	for (const auto& splitter : layout_splitters)
	{
		ImGui::SetNextWindowPos(splitter.position);
		ImGui::SetNextWindowSize(splitter.size);
		ImGui::Begin(splitter.label.c_str(), nullptr, flags);
		ImGui::InvisibleButton("##splitter", splitter.size);
		const bool is_hovered{ ImGui::IsItemHovered() };
		const bool is_held{ ImGui::IsItemActive() };

		if (is_hovered || is_held)
		{ // the cursor and a line along the middle of the gap show that it can be dragged
			ImGui::SetMouseCursor(splitter.is_bar_edge ? ImGuiMouseCursor_ResizeEW : ImGuiMouseCursor_ResizeNS);
			const ImU32  color{ ImGui::GetColorU32(is_held ? ImGuiCol_SeparatorActive : ImGuiCol_SeparatorHovered) };
			const ImVec2 middle{ splitter.position.x + splitter.size.x * 0.5f, splitter.position.y + splitter.size.y * 0.5f };
			if (splitter.is_bar_edge)
				ImGui::GetWindowDrawList()->AddLine(
					ImVec2{ middle.x, splitter.position.y },
					ImVec2{ middle.x, splitter.position.y + splitter.size.y },
					color,
					2.0f);
			else
				ImGui::GetWindowDrawList()->AddLine(
					ImVec2{ splitter.position.x, middle.y },
					ImVec2{ splitter.position.x + splitter.size.x, middle.y },
					color,
					2.0f);
		}

		if (is_held && splitter.is_bar_edge && io.DisplaySize.x > 0.0f)
		{ // the edge follows the mouse: the width of the bar, as a fraction of the display, within its limits
			const float width =
				splitter.is_left_bar ? io.MousePos.x + LAYOUT_GAP * 0.5f : io.DisplaySize.x - io.MousePos.x + LAYOUT_GAP * 0.5f;
			const float relative_width = std::clamp(width / io.DisplaySize.x, 0.0f, MAX_BAR_RELATIVE_WIDTH);
			(splitter.is_left_bar ? left_bar_relative_width : right_bar_relative_width) =
				std::max(relative_width, MIN_BAR_WIDTH / io.DisplaySize.x);
		}
		else if (is_held && !splitter.is_bar_edge)
		{ // the gap follows the mouse: the two windows share their heights differently, each keeping a minimum height
			const float heights{ splitter.pair_height - LAYOUT_GAP };
			if (heights > 2.0f * MIN_BAR_WINDOW_HEIGHT)
			{
				const float upper_height = std::clamp(
					io.MousePos.y - LAYOUT_GAP * 0.5f - splitter.upper_top,
					MIN_BAR_WINDOW_HEIGHT,
					heights - MIN_BAR_WINDOW_HEIGHT);
				const float shares{ *splitter.upper_share + *splitter.lower_share };
				*splitter.upper_share = shares * upper_height / heights;
				*splitter.lower_share = shares - *splitter.upper_share;
			}
		}
		ImGui::End();
	}
	ImGui::PopStyleVar(3);
}

void GUI::draw_gui_windows()
{
	// the target of the assets dropped onto the scene first, so that it stays behind every other window
	assets_window.draw_scene_drop_target(scene_area_position, scene_area_size);
	draw_main_menu_bar();
	draw_scene_graph_window();
	assets_window.draw(assets_window_position, assets_window_size, bold_font, &show_assets_window);
	handle_assets_window_requests();
	draw_properties_window();
	draw_debug_window();
	draw_layout_splitters();
	draw_material_editor_window();
}

void GUI::handle_assets_window_requests()
{
	// a double click on a material of the Assets window edits it
	if (const std::shared_ptr<Material> material = assets_window.take_material_to_edit())
		open_material_editor(material);

	// a new material asked from the Assets window is made with the popup of the Material Editor, and saved in its folder
	if (const auto folder = assets_window.take_new_material_folder())
	{
		new_material_folder = folder;
		new_material_name_buffer.fill('\0');
		const auto default_material = Core::get_instance()->get_material_library()->get(Material_Library::DEFAULT_MATERIAL);
		new_material_shader_name    = default_material && default_material->get_shader() ? default_material->get_shader()->get_name() : "";
		ImGui::OpenPopup("New Material");
	}
	if (new_material_folder)
		draw_create_material_popup();
}

void GUI::draw_main_menu_bar()
{
	if (!ImGui::BeginMainMenuBar())
		return;

	if (ImGui::BeginMenu("View"))
	{
		ImGui::MenuItem("Scene Graph", nullptr, &show_scene_graph_window);
		ImGui::MenuItem("Assets", nullptr, &show_assets_window);
		ImGui::MenuItem("Properties", nullptr, &show_properties_window);
		ImGui::MenuItem("Debug", nullptr, &show_debug_window);
		ImGui::Separator();
		if (ImGui::MenuItem("Material Editor", nullptr, material_editor_open))
		{ // a floating window, opened on the material that it showed last, or on the default material
			if (material_editor_open)
				material_editor_open = false;
			else
				open_material_editor(nullptr);
		}
		ImGui::Separator();
		if (ImGui::MenuItem("Show All Windows"))
		{
			show_scene_graph_window = show_assets_window = show_properties_window = show_debug_window = true;
		}
		if (ImGui::MenuItem("Reset Layout"))
			reset_gui_layout();
		ImGui::EndMenu();
	}

	ImGui::EndMainMenuBar();
}

void GUI::handle_gui_input() const
{
	// get the input manager from the Core instance
	auto& inputManager = Core::get_instance()->get_input_manager();

	// check if ImGui wants to capture the mouse (when interacting with the GUI)
	if (ImGui::GetIO().WantCaptureMouse) // prevent camera manipulation
		inputManager->set_camera_control_enabled(false);
	else // re-enable camera manipulation
		inputManager->set_camera_control_enabled(true);
}

void GUI::reset_gui_layout()
{
	// every window is shown again, and the side bars take their default widths and shares (the windows follow them from the
	// next frame, since configure_gui_layout places them every frame)
	show_scene_graph_window = show_assets_window = show_properties_window = show_debug_window = true;
	init_gui_layout_attributes();

	// log info message
	std::cout << "[INFO::GUI::reset_gui_layout] GUI layout reset to default" << std::endl;
}


void GUI::draw_scene_graph_window()
{
	if (!show_scene_graph_window)
		return;

	// the position and the size come from the layout of the side bars (configure_gui_layout), every frame
	ImGui::SetNextWindowSize(scene_graph_window_size, ImGuiCond_Always);
	ImGui::SetNextWindowPos(scene_graph_window_position, ImGuiCond_Always);

	{ // show a window that displays the scene graph as a hierarchical tree
		// begin the Scene Graph window
		ImGui::PushFont(bold_font);
		ImGui::Begin("SCENE GRAPH", &show_scene_graph_window, BAR_WINDOW_FLAGS);
		ImGui::PopFont();

		// display instruction text
		ImGui::TextWrapped(
			"Left click: Select node\n"
			"Left click empty space: Clear selection\n"
			"Drag models and lights to group/ungroup\n"
			"Drop on empty space to make a root node\n"
			"Del/Supr: Delete selected node\n"
			"Greyed out: cannot be selected");
		ImGui::Separator();

		// create a child window to hold the tree. this provides a consistent background
		// for the drop target and allows for independent scrolling.
		ImGui::BeginChild("SceneGraphTree", ImVec2(0, 0), true, ImGuiWindowFlags_NoMove);

		// get the node manager from the Core instance
		auto& node_manager = Core::get_instance()->get_node_manager();

		// get all root nodes (nodes without parents)
		std::vector<std::shared_ptr<Node>> root_nodes;
		// collect cameras
		for (const auto& node : node_manager->get_nodes("CAMERA"))
			if (!node->get_parent())
				root_nodes.push_back(node);
		// collect lights (excluding gizmos which have parents)
		for (const auto& node : node_manager->get_nodes("LIGHT"))
			if (!node->get_parent())
				root_nodes.push_back(node);
		// collect models (excluding children which have parents)
		for (const auto& node : node_manager->get_nodes("MODEL"))
			if (!node->get_parent())
				root_nodes.push_back(node);

		// update the open-set every frame so viewport selection drives expansion
		update_scene_graph_auto_open_set();

		// draw the tree recursively starting from root nodes
		for (const auto& root_node : root_nodes)
			if (root_node) // ensure the node is valid
				draw_tree_node_recursive(root_node);

		// create an invisible "drop zone" that fills the remaining space in the child window
		// (this acts as a visual drop target - with a border when hovered - for making nodes root nodes)
		ImVec2 available_space = ImGui::GetContentRegionAvail();
		// ensure minimum height so there's always a droppable area
		float drop_zone_height = std::max(available_space.y, 40.0f);
		// use an InvisibleButton to create an interactable area that fills the remaining space
		ImGui::InvisibleButton("##RootDropZone", ImVec2(available_space.x, drop_zone_height));

		// make this invisible button a drop target for unparenting nodes
		if (ImGui::BeginDragDropTarget())
		{
			if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload("SCENE_GRAPH_NODE"))
			{
				std::uint32_t dragged_node_id = *(const std::uint32_t*)payload->Data;
				auto          dragged_node    = node_manager->get_node_by_id(dragged_node_id);

				// only process if the dragged node exists, can be moved, and has a parent
				if (dragged_node && dragged_node->get_is_movable() && dragged_node->get_parent())
				{
					// the world transform of the old parent, to keep the node where it is in the world
					const glm::mat4 old_parent_world = dragged_node->get_parent()->get_world_model_matrix();

					// remove from old parent. this sets the node's parent to nullptr
					dragged_node->get_parent()->remove_child(dragged_node);

					// express the transform of the node relative to the world (no parent)
					dragged_node->rebase_transform(old_parent_world, glm::mat4{ 1.0f });

					std::cout << "[INFO::GUI::draw_scene_graph_window] Node '" << dragged_node->get_name() << "' (id " << dragged_node_id
							  << ") is now a root node" << std::endl;
				}
			}

			ImGui::EndDragDropTarget(); // end the drop target for unparenting nodes
		}

		// clear selection when clicking on empty space in the child window
		// (not on items, not on scrollbars/title bar)
		if (ImGui::IsWindowHovered() && ImGui::IsMouseClicked(ImGuiMouseButton_Left) && !ImGui::IsAnyItemHovered())
		{
			// if the window is hovered and left mouse button is clicked on empty space,
			// clear the current selection and print a message to the console
			auto& selection_manager = Core::get_instance()->get_selection_manager();

			// get the selected node id to check if a node was selected
			std::uint32_t previous_selected_id = selection_manager->get_selected_node_id();
			if (previous_selected_id != 0)
			{ // only get the name of the node, clear selection, and log if a node was actually selected
				// get the name of the node that is about to be deselected (for logging purposes)
				std::string previous_selected_name;
				auto        previous_selected_node = selection_manager->get_selected_node(node_manager.get());
				if (previous_selected_node)
					previous_selected_name = previous_selected_node->get_name();

				// clear the selection and print info message with the deselected node's name and id
				selection_manager->clear_selection();

				if (!previous_selected_name.empty())
				{
					std::cout << "[INFO::GUI::draw_scene_graph_window] Deselected node '" << previous_selected_name << "' (id "
							  << previous_selected_id << ")" << std::endl;
				}
			}
		}

		ImGui::EndChild(); // end the child window for the tree

		ImGui::End(); // end the Scene Graph window

		if (scene_graph_window_just_appeared)
		{                                             // if the window just appeared (first frame), prevent it from being focused
			ImGui::SetWindowFocus(nullptr);           // set focus to no window
			scene_graph_window_just_appeared = false; // no longer the first frame
		}
	}
}

void GUI::draw_properties_window()
{
	if (!show_properties_window)
		return;

	// get the node manager from the Core instance
	auto& node_manager      = Core::get_instance()->get_node_manager();
	auto& selection_manager = Core::get_instance()->get_selection_manager();

	// the position and the size come from the layout of the side bars (configure_gui_layout), every frame
	ImGui::SetNextWindowSize(properties_window_size, ImGuiCond_Always);
	ImGui::SetNextWindowPos(properties_window_position, ImGuiCond_Always);

	{ // show a window that allows the user to change the properties of the nodes in the scene
		// begin the Properties window
		ImGui::PushFont(bold_font);
		ImGui::Begin("PROPERTIES", &show_properties_window, BAR_WINDOW_FLAGS);
		ImGui::PopFont();

		auto selected = selection_manager->get_selected_node(node_manager.get());
		if (!selected && assets_window.has_selection())
		{ // if assets are selected instead of a node, display their attributes (read only)
			assets_window.draw_selection_properties(bold_font);
		}
		else if (!selected)
		{ // if no node is selected, display a message
			Gui_Widgets::draw_text("No node selected.\nClick an object to inspect it.");
		}
		else
		{ // if an node is selected, display its name and id, and draw its controls
			// display the name of the selected node in bold font
			ImGui::PushFont(bold_font);
			Gui_Widgets::draw_text(selected->get_name());
			ImGui::PopFont();

			ImGui::Separator();

			// a node that cannot be moved shows its transform, disabled (see draw_model_controls and the light controls)
			if (!selected->get_is_movable())
				Gui_Widgets::draw_note("This node cannot be moved.");

			// depending on the type of the selected node, draw the corresponding controls
			if (selected->get_type() == Node_Type::LIGHT)
			{                                                      // if the selected node is a light, draw the light controls
				auto light = dynamic_cast<Light*>(selected.get()); // dynamic cast to Light object
				draw_light_controls(light);                        // draw the light controls
			}
			else if (
				selected->get_type() == Node_Type::COMPOSITE_MODEL || selected->get_type() == Node_Type::COMPOSITE_ASSIMP_MODEL ||
				selected->get_type() == Node_Type::ASSIMP_MODEL || selected->get_type() == Node_Type::COMPOSITE_SHAPE_MODEL ||
				selected->get_type() == Node_Type::SHAPE_MODEL)   // any model type
			{                                                     // if the selected node is a model, draw the model controls
				auto model = dynamic_cast<Node*>(selected.get()); // dynamic cast to Model object
				// only draw the model controls if the model is not a gizmo, since that is handled
				// with its corresponding light controls above
				if (model->get_gizmo_type() == Gizmo_Type::NONE)
					draw_model_controls(model); // draw the model controls
			}

			ImGui::Separator();

			// a node that cannot be deleted, or that contains one, keeps the button disabled, with the reason below it
			const auto undeletable = Selection_Manager::find_undeletable_node(selected);
			ImGui::BeginDisabled(undeletable != nullptr);
			if (ImGui::Button("Delete", ImVec2(ImGui::GetContentRegionAvail().x, 0.0f)))
			{ // if the Delete button is clicked, delete the selected node via the selection manager
				selection_manager->delete_selected(node_manager.get());
			}
			ImGui::EndDisabled();
			if (undeletable == selected)
				Gui_Widgets::draw_note("This node cannot be deleted.");
			else if (undeletable)
				ImGui::TextWrapped("It cannot be deleted: it contains '%s', which cannot be deleted.", undeletable->get_name().c_str());
		}

		ImGui::End(); // end the Properties window

		if (properties_window_just_appeared)
		{                                            // if the window just appeared (first frame), prevent it from being focused
			ImGui::SetWindowFocus(nullptr);          // set focus to no window
			properties_window_just_appeared = false; // no longer the first frame
		}
	}
}

void GUI::draw_debug_window()
{
	if (!show_debug_window)
		return;

	// the position and the size come from the layout of the side bars (configure_gui_layout), every frame
	ImGui::SetNextWindowSize(debug_window_size, ImGuiCond_Always);
	ImGui::SetNextWindowPos(debug_window_position, ImGuiCond_Always);

	{ // show a window that contains debug information and controls
		// begin the Debug window
		ImGui::PushFont(bold_font);
		ImGui::Begin("DEBUG", &show_debug_window, BAR_WINDOW_FLAGS);
		ImGui::PopFont();

		// get the renderer screen debug params from the Core instance
		auto  renderer = Core::get_instance()->get_renderer();
		auto& params   = renderer->get_screen_debug_params();
		// names of the debug modes, as the renderer gives them (see Screen_Debug_Mode)
		std::vector<std::string> debug_modes;
		for (GLuint mode = 0; mode < Renderer::SCREEN_DEBUG_MODE_COUNT; ++mode)
			debug_modes.push_back(Renderer::get_screen_debug_mode_name(mode));
		int debug_mode_idx =
			static_cast<int>(std::min(params.debug_mode, Renderer::SCREEN_DEBUG_MODE_COUNT - 1)); // current debug mode index
		bool params_changed{ false }; // dirty flag to check if any of the params were changed

		// local helper to draw the outline color palette (used for outline-capable modes: 0 and 1)
		auto draw_outline_color_palette = []() {
			ImGui::Text("Configuration");
			ImGui::Indent(OPTIONS_INDENT);
			// access Selection Manager outline params
			auto& selection_manager = Core::get_instance()->get_selection_manager();
			auto& outline_params    = selection_manager->get_outline_params(); // copy current outline params

			// check box to draw or not the outline of the selected node (the color and thickness controls follow it)
			bool is_outline_enabled = outline_params.enabled;
			if (ImGui::Checkbox("Selection Outline", &is_outline_enabled))
			{ // if the check box is changed, update the outline params in the Selection_Manager
				Outline_Params updated = outline_params;
				updated.enabled        = is_outline_enabled;
				selection_manager->set_outline_params(updated);
			}
			ImGui::BeginDisabled(!is_outline_enabled); // the controls below do nothing when the outline is off

			// palette of vibrant outline colors (first item is the default color)
			static const std::vector<std::pair<const char*, glm::vec3>> outline_color_palette = {
				{ "Cyan", glm::vec3{ 0.00f, 0.95f, 1.00f } },    { "Lime", glm::vec3{ 0.30f, 1.00f, 0.30f } },
				{ "Magenta", glm::vec3{ 1.00f, 0.20f, 0.90f } }, { "Yellow", glm::vec3{ 1.00f, 0.95f, 0.20f } },
				{ "Orange", glm::vec3{ 1.00f, 0.60f, 0.20f } },  { "Red", glm::vec3{ 1.00f, 0.20f, 0.20f } },
				{ "Blue", glm::vec3{ 0.20f, 0.50f, 1.00f } },    { "Purple", glm::vec3{ 0.75f, 0.40f, 1.00f } },
				{ "White", glm::vec3{ 1.00f, 1.00f, 1.00f } }
			};

			// find nearest palette entry to current color (keeps UI in sync if color changed elsewhere)
			auto  current_outline_color = outline_params.color;
			int   current_outline_color_idx{};
			float best = std::numeric_limits<float>::max();
			for (int i{}; i < static_cast<int>(outline_color_palette.size()); ++i)
			{
				glm::vec3 d     = current_outline_color - outline_color_palette[i].second;
				float     dist2 = glm::dot(d, d);
				if (dist2 < best)
				{
					best                      = dist2;
					current_outline_color_idx = i;
				}
			}

			Gui_Widgets::draw_label("Outline Color", MIN_COMBO_WIDTH);
			// make the combo box take the full width of the window
			ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x);
			if (ImGui::BeginCombo(
					"##OutlineColorComboBox",
					outline_color_palette[current_outline_color_idx].first,
					ImGuiComboFlags_HeightSmall))
			{ // if the combo box is opened, iterate through all colors in the palette and display them
				for (int n{}; n < static_cast<int>(outline_color_palette.size()); ++n)
				{
					// check if the current color is selected
					bool is_selected = (current_outline_color_idx == n);
					if (ImGui::Selectable(outline_color_palette[n].first, is_selected))
					{ // if a color is selected, update the outline params in the Selection_Manager
						Outline_Params updated = outline_params;
						updated.color          = outline_color_palette[n].second;
						selection_manager->set_outline_params(updated);
					}
					// set the selected color as the default focus, i.e. highlight it
					if (is_selected)
						ImGui::SetItemDefaultFocus();
				}
				ImGui::EndCombo(); // end the combo box
			}

			// input field for the outline thickness in pixels (a radius, at least 1)
			int outline_thickness = static_cast<int>(outline_params.thickness);
			Gui_Widgets::draw_label("Outline Thickness", 100.0f);
			ImGui::SetNextItemWidth(100.0f); // set a fixed width for the input field
			if (ImGui::DragInt("##OutlineThickness", &outline_thickness, 0.05f, 1, 10, "%d", ImGuiSliderFlags_AlwaysClamp))
			{ // if the input field is changed, update the outline params in the Selection_Manager
				Outline_Params updated = outline_params;
				updated.thickness      = static_cast<GLuint>(std::clamp(outline_thickness, 1, 10)); // keep it in a reasonable range [1, 10]
				selection_manager->set_outline_params(updated);
			}
			ImGui::EndDisabled();
			ImGui::Unindent(OPTIONS_INDENT);
		};

		// scene settings section title
		ImGui::PushFont(bold_font);
		ImGui::Text("SCENE SETTINGS");
		ImGui::PopFont();

		auto& scene_manager = Core::get_instance()->get_scene_manager();

		ImGui::Dummy(ImVec2(0.0f, 10.0f)); // add spacing before button section

		// calculate button width based on available space and spacing between buttons (3 buttons total); in a window that is too narrow
		// for the longest text, each button takes a line
		const float  available_width  = ImGui::GetContentRegionAvail().x;
		const float  third_width      = (available_width - 2 * ImGui::GetStyle().ItemSpacing.x) / 3.0f;
		const bool   are_side_by_side = ImGui::CalcTextSize("Reset GUI").x + 2 * ImGui::GetStyle().FramePadding.x <= third_width;
		const ImVec2 button_size{ are_side_by_side ? third_width : available_width, are_side_by_side ? BUTTON_HEIGHT * 2 : BUTTON_HEIGHT };

		// button to reset the camera position and orientation
		if (ImGui::Button(are_side_by_side ? "Reset\nCamera" : "Reset Camera", button_size))
		{ // if the button is pressed, set the camera to its default position and orientation
			scene_manager->reset_camera();
		}
		if (are_side_by_side)
			ImGui::SameLine(); // keep the buttons on the same line
		// button to clear the skybox
		if (ImGui::Button(are_side_by_side ? "Clear\nSkybox" : "Clear Skybox", button_size))
		{ // if the button is pressed, clear the skybox, i.e. remove the current skybox texture
			scene_manager->clear_skybox();
		}
		if (are_side_by_side)
			ImGui::SameLine(); // keep the buttons on the same line
		// button to reset GUI layout
		if (ImGui::Button(are_side_by_side ? "Reset GUI\nLayout" : "Reset GUI Layout", button_size))
		{ // if the button is pressed, reset all GUI windows to default layout
			reset_gui_layout();
		}

		ImGui::Dummy(ImVec2(0.0f, 10.0f)); // add spacing after button section

		// rendering settings section title
		ImGui::PushFont(bold_font);
		ImGui::Text("RENDERING INFORMATION");
		ImGui::PopFont();

		// display the current FPS and frame time
		ImGui::TextWrapped("FPS: %.1f", ImGui::GetIO().Framerate);
		ImGui::TextWrapped("Frame Time: %.3f ms/frame", 1000.0f / ImGui::GetIO().Framerate);

		// display the number of drawn nodes, and how many of them were skipped by frustum culling
		const std::size_t drawable_node_count = renderer->get_drawable_node_count();
		const std::size_t culled_node_count   = renderer->get_culled_node_count();
		ImGui::TextWrapped(
			"Drawn Objects: %zu / %zu (%zu culled)",
			drawable_node_count - culled_node_count,
			drawable_node_count,
			culled_node_count);
		// display the number of distinct geometries stored on the GPU (shared by meshes with identical data)
		ImGui::TextWrapped("Mesh Geometries: %zu", Mesh_Geometry::get_live_count());
		// display the number of objects drawn with instancing, and the number of draw calls used for them
		ImGui::TextWrapped(
			"Instanced Objects: %zu (%zu draw calls)",
			renderer->get_instanced_node_count(),
			renderer->get_instanced_draw_call_count());
		// display how the drawn objects are drawn: through the G-buffer of deferred shading, or forward, by reason (the objects that
		// the G-buffer can draw are drawn forward while deferred shading is off, unless the Forward and Deferred Difference view,
		// which draws the frame both ways, is shown)
		const bool is_drawn_deferred =
			renderer->get_is_deferred_shading_enabled() || params.debug_mode == static_cast<GLuint>(Screen_Debug_Mode::PATH_DIFFERENCE);
		ImGui::TextWrapped(
			"%s: %zu%s",
			is_drawn_deferred ? "Objects Through the G-Buffer" : "Objects That the G-Buffer Can Draw",
			renderer->get_render_path_node_count(Render_Path::DEFERRED),
			is_drawn_deferred ? "" : " (drawn forward: deferred shading is off)");
		ImGui::TextWrapped(
			"Forward Objects: %zu transparent, %zu with a shader without a G-buffer stage, %zu with a translucent texture, %zu light "
			"gizmos",
			renderer->get_render_path_node_count(Render_Path::FORWARD_TRANSPARENT),
			renderer->get_render_path_node_count(Render_Path::FORWARD_WITHOUT_GBUFFER_STAGE),
			renderer->get_render_path_node_count(Render_Path::FORWARD_TRANSLUCENT_TEXTURE),
			renderer->get_render_path_node_count(Render_Path::FORWARD_GIZMO));
		// display the G-buffer, which exists only while deferred shading is on or a G-buffer view is shown
		if (renderer->get_gbuffer_width() > 0)
			ImGui::TextWrapped(
				"G-Buffer: %u x %u, %.1f MB (%s)",
				renderer->get_gbuffer_width(),
				renderer->get_gbuffer_height(),
				renderer->get_gbuffer_memory_size() / (1024.0 * 1024.0),
				Renderer::get_gbuffer_formats());
		else
			ImGui::TextWrapped("G-Buffer: none (only with deferred shading or a G-buffer view)");

		// display the shadow maps, which exist only while the shadows are on or the Shadow Map view is shown
		if (!renderer->get_shadow_maps().empty())
			ImGui::TextWrapped(
				"Shadow Maps: %zu of %u x %u (%zu objects, %.0f MB)",
				renderer->get_shadow_maps().size(),
				renderer->get_shadow_map_size(),
				renderer->get_shadow_map_size(),
				renderer->get_shadow_caster_count(),
				renderer->get_shadow_map_memory_size() / (1024.0 * 1024.0));
		else
			ImGui::TextWrapped(
				"Shadow Maps: none (%s)",
				renderer->get_is_shadow_mapping_enabled() ? "no directional light with shadows lights the frame, or nothing casts a shadow"
														  : "the shadows are off");

		// display the number of lights in the light buffer, and the isolated light (if any), found by its identifier
		const auto& light_nodes    = Core::get_instance()->get_node_manager()->get_nodes(Node_Type::LIGHT);
		const auto  isolated_light = std::find_if(light_nodes.begin(), light_nodes.end(), [&renderer](const std::shared_ptr<Node>& node) {
			return node && node->get_id() == renderer->get_isolated_light_id();
		});
		const bool  has_isolated_light = renderer->get_isolated_light_id() != 0 && isolated_light != light_nodes.end();
		if (has_isolated_light)
			ImGui::TextWrapped("Lights: %zu (only %s)", renderer->get_light_count(), (*isolated_light)->get_name().c_str());
		else
			ImGui::TextWrapped("Lights: %zu", renderer->get_light_count());

		// display the screen texture debug mode currently in use and the values of its parameters
		ImGui::TextWrapped("Screen Texture Debug Mode: %s", debug_modes[debug_mode_idx].c_str());
		switch (debug_mode_idx)
		{
			case 0:    // normal mode
				break; // no parameters to display
			case 1:    // Inverted Colors mode
				break; // no parameters to display
			case 2:    // Picking Colors (raw picking buffer visualization)
				// no parameters to display, draw a text to explain what is shown
				ImGui::TextWrapped(" Showing per-object encoded ids as colors");
				break;
			case 3: // Solid Color mode
				ImGui::TextWrapped(" Solid Color: (%.3f, %.3f, %.3f)", params.solid_color.r, params.solid_color.g, params.solid_color.b);
				break;
			case 4: // Grid Overlay mode
				ImGui::TextWrapped(" Grid Line Count: %d", params.grid_line_count);
				ImGui::TextWrapped(" Grid Line Thickness: %.2f", params.grid_line_thickness);
				ImGui::TextWrapped(
					" Grid Background Color: (%.3f, %.3f, %.3f)",
					params.grid_bg_color.r,
					params.grid_bg_color.g,
					params.grid_bg_color.b);
				ImGui::TextWrapped(
					" Grid Line Color: (%.3f, %.3f, %.3f)",
					params.grid_line_color.r,
					params.grid_line_color.g,
					params.grid_line_color.b);
				break;
			case static_cast<int>(Screen_Debug_Mode::SHADOW_MAP):
				ImGui::TextWrapped(
					" The depths of the scene seen from a directional light: near dark, far light, and white where nothing casts a "
					"shadow; the map is drawn while this view is shown, also with the shadows off");
				break;
			default:
				if (Renderer::is_gbuffer_debug_mode(static_cast<GLuint>(debug_mode_idx)))
				{ // a G-buffer view: what its colors mean, the G-buffer, and how many objects were drawn into it
					switch (static_cast<Screen_Debug_Mode>(debug_mode_idx))
					{
						case Screen_Debug_Mode::GBUFFER_POSITION:
							ImGui::TextWrapped(
								" View-space position: red left to right and green bottom to top (within %.2f units), blue near to far "
								"(from %.2f to "
								"%.2f units)",
								renderer->get_gbuffer_visible_depths().y,
								renderer->get_gbuffer_visible_depths().x,
								renderer->get_gbuffer_visible_depths().y);
							break;
						case Screen_Debug_Mode::GBUFFER_NORMAL:
							ImGui::TextWrapped(" View-space normal: red right, green up, blue towards the camera");
							break;
						case Screen_Debug_Mode::GBUFFER_ALBEDO:
							ImGui::TextWrapped(" Albedo: the color of the object times its albedo map");
							break;
						case Screen_Debug_Mode::GBUFFER_SPECULAR:
							ImGui::TextWrapped(" Specular color (white without a metallic map)");
							break;
						case Screen_Debug_Mode::GBUFFER_SHININESS:
							ImGui::TextWrapped(" Shininess on a logarithmic scale (white: 2047)");
							break;
						case Screen_Debug_Mode::GBUFFER_DEPTH:
							ImGui::TextWrapped(
								" Distance from the camera: near dark, far light (from %.2f to %.2f units)",
								renderer->get_gbuffer_visible_depths().x,
								renderer->get_gbuffer_visible_depths().y);
							break;
						case Screen_Debug_Mode::RENDER_PATH:
							ImGui::TextWrapped(
								" The final image tinted by the path that drew each pixel: green through the G-buffer (forward while "
								"deferred shading is off), orange forward, blue nothing (the sky or the clear color); magenta "
								"lines mark a transparent object, which is drawn forward too, over the color of what is behind it");
							break;
						case Screen_Debug_Mode::PATH_DIFFERENCE:
						{ // the frame is drawn both ways while this view is shown, and the difference of the last frame is measured
							ImGui::TextWrapped(
								" The difference of the frame drawn forward and with deferred shading, %.0f times brighter (black: equal); "
								"the frame is drawn both ways while this view is shown",
								Renderer::PATH_DIFFERENCE_AMPLIFICATION);
							const Renderer::Image_Difference& difference = renderer->get_path_difference();
							if (difference.pixel_count > 0)
								ImGui::TextWrapped(
									" Largest difference of red, green, and blue: %u, %u, %u of 255; %zu of %zu pixels differ, %zu by more "
									"than %u of 255",
									difference.largest.r,
									difference.largest.g,
									difference.largest.b,
									difference.different_pixel_count,
									difference.pixel_count,
									difference.large_difference_pixel_count,
									Renderer::LARGE_IMAGE_DIFFERENCE);
							else
								ImGui::TextWrapped(" Not measured (the frame could not be drawn through the G-buffer)");
							break;
						}
						default: ImGui::TextWrapped(" The final image and every view of the G-buffer"); break;
					}
					if (debug_mode_idx == static_cast<int>(Screen_Debug_Mode::GBUFFER_DEPTH))
						ImGui::TextWrapped(" White: no object drawn through the G-buffer (the far plane)");
					else if (
						debug_mode_idx != static_cast<int>(Screen_Debug_Mode::RENDER_PATH) &&
						debug_mode_idx != static_cast<int>(Screen_Debug_Mode::PATH_DIFFERENCE))
						ImGui::TextWrapped(" Black: no object drawn through the G-buffer");
				}
				else
					std::cerr << "[ERROR::GUI::draw_debug_window] Unknown screen texture debug mode index: " << debug_mode_idx << std::endl;
				break;
		}

		ImGui::Dummy(ImVec2(0.0f, 10.0f)); // add spacing before next section

		// rendering settings section title
		ImGui::PushFont(bold_font);
		ImGui::Text("RENDERING SETTINGS");
		ImGui::PopFont();

		// toggle frustum culling (e.g., to compare the frame time with and without it)
		bool is_frustum_culling_enabled = renderer->get_is_frustum_culling_enabled();
		if (ImGui::Checkbox("Frustum Culling", &is_frustum_culling_enabled))
			renderer->set_is_frustum_culling_enabled(is_frustum_culling_enabled);

		// toggle instanced rendering (e.g., to compare the frame time with and without it)
		bool is_instancing_enabled = renderer->get_is_instancing_enabled();
		if (ImGui::Checkbox("Instancing", &is_instancing_enabled))
			renderer->set_is_instancing_enabled(is_instancing_enabled);

		// toggle deferred shading (e.g., to compare the image and the frame time of both paths)
		bool is_deferred_shading_checked = renderer->get_is_deferred_shading_enabled();
		if (ImGui::Checkbox("Deferred Shading", &is_deferred_shading_checked))
			renderer->set_is_deferred_shading_enabled(is_deferred_shading_checked);
		Tooltip::show_for_item(
			"The opaque objects whose shaders have a G-buffer stage are drawn into the G-buffer and lit once per pixel; the others "
			"are drawn forward");

		// toggle the shadows of the directional lights
		bool is_shadow_mapping_checked = renderer->get_is_shadow_mapping_enabled();
		if (ImGui::Checkbox("Shadows", &is_shadow_mapping_checked))
			renderer->set_is_shadow_mapping_enabled(is_shadow_mapping_checked);
		Tooltip::show_for_item(
			"The opaque objects cast shadows from the directional lights, whose shadow maps are drawn before each frame; the transparent "
			"objects cast none");

		// the size of the shadow maps (also of the ones that the Shadow Map view draws with the shadows off)
		const auto describe_map_size = [](GLuint size) {
			return std::to_string(size) + " x " + std::to_string(size);
		};
		Gui_Widgets::draw_label("Shadow Map Size", MIN_COMBO_WIDTH);
		ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x);
		if (ImGui::BeginCombo("##ShadowMapSize", describe_map_size(renderer->get_shadow_map_size()).c_str()))
		{
			for (const GLuint size : { 1024u, 2048u, 4096u })
			{
				const bool is_selected = size == renderer->get_shadow_map_size();
				if (ImGui::Selectable(describe_map_size(size).c_str(), is_selected))
					renderer->set_shadow_map_size(size);
				if (is_selected)
					ImGui::SetItemDefaultFocus();
			}
			ImGui::EndCombo();
		}
		else // the tooltip would cover the open list
			Tooltip::show_for_item(
				"The width and height of the shadow map of each light, in texels: a larger map has finer edges, and takes "
				"four times the memory for twice the size");

		// the light that alone lights the frame, in both paths (to follow the lighting light by light), or every light
		Gui_Widgets::draw_label("Light Isolation", MIN_COMBO_WIDTH);
		ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x);
		if (ImGui::BeginCombo("##LightIsolation", has_isolated_light ? (*isolated_light)->get_name().c_str() : "All Lights"))
		{
			if (ImGui::Selectable("All Lights", !has_isolated_light))
				renderer->set_isolated_light_id(0);
			for (const auto& node : light_nodes)
			{
				if (!node)
					continue;
				ImGui::PushID(static_cast<int>(node->get_id())); // two lights can have the same name
				const bool is_selected = has_isolated_light && node == *isolated_light;
				if (ImGui::Selectable(node->get_name().c_str(), is_selected))
					renderer->set_isolated_light_id(node->get_id());
				if (is_selected)
					ImGui::SetItemDefaultFocus();
				ImGui::PopID();
			}
			ImGui::EndCombo();
		}

		// print the passes of the next frame and the path of each drawn object in the console
		if (ImGui::Button("Log Frame Breakdown", ImVec2{ ImGui::GetContentRegionAvail().x, BUTTON_HEIGHT }))
			renderer->request_frame_breakdown();

		// next to its label only with room for the longest name, so that it keeps its place when the mode changes
		float longest_mode_width{ 0.0f };
		for (const std::string& mode : debug_modes) longest_mode_width = std::max(longest_mode_width, ImGui::CalcTextSize(mode.c_str()).x);
		Gui_Widgets::draw_label(
			"Screen Texture Debug Mode",
			longest_mode_width + ImGui::GetStyle().FramePadding.x * 2.0f + ImGui::GetFrameHeight());
		// make the combo box take the full width of the window
		ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x);
		// draw a combo box to select the screen texture debug mode (with the current mode as preview)
		if (ImGui::BeginCombo("##ScreenTextureDebugMode", debug_modes[debug_mode_idx].c_str(), ImGuiComboFlags_HeightLarge))
		{ // if the combo box is opened
			for (int n{}; n < debug_modes.size(); n++)
			{                                             // iterate through all debug modes
				bool is_selected = (debug_mode_idx == n); // check if the current mode is selected
				if (ImGui::Selectable(debug_modes[n].c_str(), is_selected))
				{ // if a mode is selected, update the current debug mode locally and in the renderer
					debug_mode_idx    = n;
					params.debug_mode = debug_mode_idx;
					params_changed    = true; // mark the params as changed
				}
				if (is_selected) // whatever mode is selected, set it as the default focus
					ImGui::SetItemDefaultFocus();
			}
			ImGui::EndCombo(); // end the combo box
		}

		// depending on the selected debug mode, draw additional controls
		switch (debug_mode_idx)
		{
			case 0: // normal mode
			{       // draw the outline color palette in a combo box to allow for outline color selection
				draw_outline_color_palette();
			}
			break;
			case 1: // Inverted Colors mode
			{       // draw the outline color palette in a combo box to allow for outline color selection
				draw_outline_color_palette();
			}
			break;
			case 2:    // Picking Colors mode (raw picking buffer visualization)
				break; // no additional controls needed
			case 3:    // Solid Color mode
			{          // draw a color picker to select the solid color
				ImGui::Text("Configuration");
				ImGui::Indent(OPTIONS_INDENT);
				Gui_Widgets::draw_label("Solid Color", MIN_COLOR_FIELDS_WIDTH);
				// use the custom drawColorControl helper to draw the color picker
				if (draw_color_control("##SolidColor", params.solid_color, false))
					params_changed = true; // mark the params as changed
				ImGui::Unindent(OPTIONS_INDENT);
			}
			break;
			case 4: // Grid Overlay mode
			{       // draw controls for each parameter
				ImGui::Text("Configuration");
				ImGui::Indent(OPTIONS_INDENT);
				Gui_Widgets::draw_label("Grid Line Count      ", 100.0f);
				ImGui::SetNextItemWidth(100.0f); // set a fixed width for the input field
				if (ImGui::DragInt(
						"##GridLineCount",
						(int*)&params.grid_line_count,
						0.2f, // a line for every 5 pixels of a drag
						2,
						1000,
						"%d",
						ImGuiSliderFlags_AlwaysClamp))
				{ // if the input field is changed, update the number of grid lines
					// clamp the value to a reasonable range [2, 1000]
					if (params.grid_line_count < 2)
						params.grid_line_count = 2;
					else if (params.grid_line_count > 1000)
						params.grid_line_count = 1000;

					// update the number of grid lines in the params
					params.grid_line_count = params.grid_line_count;
					params_changed         = true; // mark the params as changed
				}
				Gui_Widgets::draw_label("Grid Line Thickness  ", 100.0f);
				ImGui::SetNextItemWidth(100.0f); // set a fixed width for the input field
				if (ImGui::DragFloat(
						"##GridLineThickness",
						&params.grid_line_thickness,
						0.01f, // the change for each pixel of a drag
						1.0f,
						10.0f,
						"%.2f",
						ImGuiSliderFlags_AlwaysClamp))
				{ // if the input field is changed, update the grid line thickness
					// clamp the value to a reasonable range [1.0, 10.0]
					params.grid_line_thickness = std::clamp(params.grid_line_thickness, 1.0f, 10.0f);
					params_changed             = true; // mark the params as changed
				}

				Gui_Widgets::draw_label("Grid Background Color", ImGui::GetFrameHeight());
				// for the background color and the line color,
				// disable the alpha channel and the inputs (only show an RGB color picker)
				if (ImGui::ColorEdit3(
						"##GridBackgroundColor",
						(float*)&params.grid_bg_color,
						ImGuiColorEditFlags_NoInputs | ImGuiColorEditFlags_NoAlpha))
					params_changed = true; // mark the params as changed
				Gui_Widgets::draw_label("Grid Line Color      ", ImGui::GetFrameHeight());
				if (ImGui::ColorEdit3(
						"##GridLineColor",
						(float*)&params.grid_line_color,
						ImGuiColorEditFlags_NoInputs | ImGuiColorEditFlags_NoAlpha))
					params_changed = true; // mark the params as changed
				ImGui::Unindent(OPTIONS_INDENT);
			}
			break;
			case static_cast<int>(Screen_Debug_Mode::SHADOW_MAP): // Shadow Map view
			{                                                     // draw a combo box to choose the light whose map is shown
				const Renderer::Shadow_Map* shown_map = renderer->get_shown_shadow_map();
				Gui_Widgets::draw_label("Light", MIN_COMBO_WIDTH);
				ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x);
				if (ImGui::BeginCombo("##ShadowMapLight", shown_map ? shown_map->light_name.c_str() : "None"))
				{
					for (const Renderer::Shadow_Map& map : renderer->get_shadow_maps())
					{
						ImGui::PushID(static_cast<int>(map.light_id)); // two lights can have the same name
						const bool is_selected = shown_map == &map;
						if (ImGui::Selectable(map.light_name.c_str(), is_selected))
							renderer->set_shown_shadow_map_light_id(map.light_id);
						if (is_selected)
							ImGui::SetItemDefaultFocus();
						ImGui::PopID();
					}
					ImGui::EndCombo();
				}
			}
			break;
			default:
				// the G-buffer views have no controls
				if (!Renderer::is_gbuffer_debug_mode(static_cast<GLuint>(debug_mode_idx)))
					std::cerr << "[ERROR::GUI::draw_debug_window] Unknown screen texture debug mode: " << debug_mode_idx << std::endl;
				break;
		}

		if (params_changed)
		{ // if any of the renderer debug params were changed, apply the changes to the renderer
			renderer->set_screen_debug_params(params);
		}

		ImGui::Dummy(ImVec2(0.0f, 10.0f)); // add spacing before next section

		// shaders section title
		ImGui::PushFont(bold_font);
		ImGui::Text("SHADERS");
		ImGui::PopFont();

		// reload the shaders from their files (e.g., after editing them while the application runs): a shader
		// that fails to compile keeps its previous program, and its errors are printed in the console
		auto& shader_library = Core::get_instance()->get_shader_library();
		if (ImGui::Button("Reload All Shaders", ImVec2{ ImGui::GetContentRegionAvail().x, BUTTON_HEIGHT }))
			shader_library->reload_all();

		// list the shaders of the library, with a button to reload each of them and the result of its last compilation. In a window
		// that is too narrow for the longest name next to its button, each name is above it
		const auto draw_shader_name = [](const Shader& shader) {
			if (shader.get_last_compile_succeeded())
				Gui_Widgets::draw_text(shader.get_name());
			else
				Gui_Widgets::draw_text(shader.get_name() + " (errors, see the console)", Gui_Widgets::ERROR_COLOR);
		};
		float longest_name_width{ 0.0f };
		for (const auto& shader : shader_library->get_shaders())
			longest_name_width = std::max(longest_name_width, ImGui::CalcTextSize(shader->get_name().c_str()).x);
		const float reload_button_width{ ImGui::CalcTextSize("Reload").x + 2.0f * ImGui::GetStyle().FramePadding.x };
		const bool  are_names_beside{ reload_button_width + ImGui::GetStyle().ItemSpacing.x + longest_name_width <=
									  ImGui::GetContentRegionAvail().x };
		for (const auto& shader : shader_library->get_shaders())
		{
			ImGui::PushID(shader->get_name().c_str()); // the buttons have the same label, so they need unique ids
			if (!are_names_beside)
			{
				draw_shader_name(*shader);
				ImGui::Indent(OPTIONS_INDENT);
			}
			if (ImGui::SmallButton("Reload"))
				shader_library->reload(shader->get_name());
			if (are_names_beside)
			{
				ImGui::SameLine();
				draw_shader_name(*shader);
			}
			else
				ImGui::Unindent(OPTIONS_INDENT);
			// a shader with a G-buffer stage has a second program, compiled and reloaded with it, whose result is shown below
			if (const Shader* gbuffer_variant = shader->get_gbuffer_variant())
			{
				ImGui::Indent();
				if (gbuffer_variant->get_last_compile_succeeded())
					Gui_Widgets::draw_note("G-buffer stage");
				else
					Gui_Widgets::draw_text("G-buffer stage (errors, see the console)", Gui_Widgets::ERROR_COLOR);
				ImGui::Unindent();
			}
			ImGui::PopID();
		}

		ImGui::End(); // end the Debug window

		if (debug_window_just_appeared)
		{                                       // if the window just appeared (first frame), prevent it from being focused
			ImGui::SetWindowFocus(nullptr);     // set focus to no window
			debug_window_just_appeared = false; // no longer the first frame
		}
	}
}

void GUI::draw_gbuffer_overview_labels() const
{
	auto core = Core::get_instance();
	if (core->get_renderer()->get_screen_debug_params().debug_mode != static_cast<GLuint>(Screen_Debug_Mode::GBUFFER_OVERVIEW))
		return;

	// the tiles divide the scene viewport (in pixels of the framebuffer, which ImGui measures in its own units) into a grid, as
	// the composite draws them; each name is written at the top-left corner of its tile, on a dark background
	const ImGuiIO&       io{ ImGui::GetIO() };
	const Scene_Viewport viewport{ core->get_scene_viewport() };
	const ImVec2         origin{ viewport.x / io.DisplayFramebufferScale.x, viewport.y / io.DisplayFramebufferScale.y };
	const ImVec2         tile_size{ viewport.width / io.DisplayFramebufferScale.x / Renderer::GBUFFER_OVERVIEW_COLUMNS,
									viewport.height / io.DisplayFramebufferScale.y / Renderer::GBUFFER_OVERVIEW_ROWS };
	for (GLuint tile = 0; tile < Renderer::GBUFFER_OVERVIEW_COLUMNS * Renderer::GBUFFER_OVERVIEW_ROWS; ++tile)
	{
		const char* name = Renderer::get_gbuffer_overview_tile_name(tile);
		if (name[0] == '\0')
			continue; // an empty tile
		draw_scene_label(
			ImVec2{ origin.x + (tile % Renderer::GBUFFER_OVERVIEW_COLUMNS) * tile_size.x + 6.0f,
					origin.y + (tile / Renderer::GBUFFER_OVERVIEW_COLUMNS) * tile_size.y + 5.0f },
			name);
	}
}

void GUI::draw_path_difference_label() const
{
	auto core     = Core::get_instance();
	auto renderer = core->get_renderer();
	if (renderer->get_screen_debug_params().debug_mode != static_cast<GLuint>(Screen_Debug_Mode::PATH_DIFFERENCE))
		return;

	// the difference of the last frame, at the top-left corner of the scene viewport (in pixels of the framebuffer, which ImGui
	// measures in its own units), so that it is read with the image that it describes
	const Renderer::Image_Difference& difference = renderer->get_path_difference();
	char                              text[256];
	if (difference.pixel_count > 0)
		std::snprintf(
			text,
			sizeof(text),
			"Largest difference: %u, %u, %u of 255 (shown %.0f times brighter); %zu pixels differ, %zu by more than %u of 255",
			difference.largest.r,
			difference.largest.g,
			difference.largest.b,
			Renderer::PATH_DIFFERENCE_AMPLIFICATION,
			difference.different_pixel_count,
			difference.large_difference_pixel_count,
			Renderer::LARGE_IMAGE_DIFFERENCE);
	else
		std::snprintf(text, sizeof(text), "Not measured: the frame could not be drawn through the G-buffer");
	const ImGuiIO&       io{ ImGui::GetIO() };
	const Scene_Viewport viewport{ core->get_scene_viewport() };
	draw_scene_label(ImVec2{ viewport.x / io.DisplayFramebufferScale.x + 6.0f, viewport.y / io.DisplayFramebufferScale.y + 5.0f }, text);
}

void GUI::draw_shadow_map_label() const
{
	auto core     = Core::get_instance();
	auto renderer = core->get_renderer();
	if (renderer->get_screen_debug_params().debug_mode != static_cast<GLuint>(Screen_Debug_Mode::SHADOW_MAP))
		return;

	// the map of the last frame, at the top-left corner of the scene viewport (in pixels of the framebuffer, which ImGui measures in
	// its own units)
	std::ostringstream text;
	if (const Renderer::Shadow_Map* map = renderer->get_shown_shadow_map())
		text << map->light_name << ": a box of " << map->projection.get_side() << " x " << map->projection.get_side() << " x "
			 << map->projection.get_depth() << " units, texels of " << map->projection.get_texel_size() << " units";
	else
		text << "No shadow map: no directional light with shadows lights the frame, or nothing casts a shadow";
	const ImGuiIO&       io{ ImGui::GetIO() };
	const Scene_Viewport viewport{ core->get_scene_viewport() };
	draw_scene_label(
		ImVec2{ viewport.x / io.DisplayFramebufferScale.x + 6.0f, viewport.y / io.DisplayFramebufferScale.y + 5.0f },
		text.str().c_str());
}

void GUI::draw_scene_label(const ImVec2& position, const char* text)
{
	ImDrawList*  draw_list = ImGui::GetBackgroundDrawList(); // behind the windows, over the image of the scene
	const ImVec2 text_size = ImGui::CalcTextSize(text);
	draw_list->AddRectFilled(
		ImVec2{ position.x - 4.0f, position.y - 2.0f },
		ImVec2{ position.x + text_size.x + 4.0f, position.y + text_size.y + 2.0f },
		IM_COL32(0, 0, 0, 180),
		3.0f);
	draw_list->AddText(position, IM_COL32(255, 255, 255, 255), text);
}

void GUI::open_material_editor(const std::shared_ptr<Material>& material)
{
	material_editor_open = true;
	if (material && material != edited_material)
	{
		edited_material = material;
		set_material_editor_status("", false); // the status of the last action was about another material
	}
	ImGui::SetWindowFocus("MATERIAL EDITOR"); // bring the window to the front if it is already open
}

void GUI::draw_material_editor_window()
{
	// the file dialog of the textures is drawn even if the window is closed while it is open
	draw_load_material_texture_dialog();
	if (!material_editor_open)
		return;

	auto        core             = Core::get_instance();
	const auto& material_library = core->get_material_library();

	// edit the default material if no material was chosen (e.g., when the window is opened from the View menu)
	if (!edited_material)
		edited_material = material_library->get(Material_Library::DEFAULT_MATERIAL);

	// set the initial size and position of the window (centered on the display)
	const ImGuiIO& io = ImGui::GetIO();
	ImGui::SetNextWindowSize(ImVec2{ MATERIAL_EDITOR_WIDTH, MATERIAL_EDITOR_HEIGHT }, ImGuiCond_Appearing);
	ImGui::SetNextWindowPos(ImVec2{ io.DisplaySize.x * 0.5f, io.DisplaySize.y * 0.5f }, ImGuiCond_Appearing, ImVec2{ 0.5f, 0.5f });

	ImGui::PushFont(bold_font);
	const bool is_expanded = ImGui::Begin("MATERIAL EDITOR", &material_editor_open);
	ImGui::PopFont();
	if (!is_expanded || !edited_material)
	{ // the window is collapsed, or there is no material to edit (not even the default one)
		if (is_expanded)
			ImGui::TextUnformatted("The material library has no materials.");
		ImGui::End();
		return;
	}
	// the material that the window shows in this frame, also if another one is chosen below
	const std::shared_ptr<Material> shown_material = edited_material;
	Material&                       material       = *shown_material;

	// combo box to choose the edited material (the materials with unsaved changes are marked with an asterisk)
	const auto label_of = [this](const Material& library_material) {
		return library_material.get_name() + (unsaved_materials.contains(&library_material) ? " *" : "");
	};
	ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x);
	if (ImGui::BeginCombo("##EditedMaterial", label_of(material).c_str()))
	{
		for (const auto& library_material : material_library->get_materials())
		{
			// the id of each item is its material (not its label, which changes with the asterisk)
			ImGui::PushID(library_material.get());
			const bool        is_selected = library_material == edited_material;
			const std::string item_label  = label_of(*library_material) + "###Material";
			if (ImGui::Selectable(item_label.c_str(), is_selected) && !is_selected)
			{
				edited_material = library_material;
				set_material_editor_status("", false); // the status of the last action was about another material
			}
			if (is_selected)
				ImGui::SetItemDefaultFocus();
			ImGui::PopID();
		}
		ImGui::EndCombo();
	}

	// buttons to create a new material, or a copy of the edited one
	const float half_width = (ImGui::GetContentRegionAvail().x - ImGui::GetStyle().ItemSpacing.x) * 0.5f;
	if (ImGui::Button("New Material", ImVec2{ half_width, 0.0f }))
	{
		new_material_name_buffer.fill('\0');
		new_material_shader_name = material.get_shader() ? material.get_shader()->get_name() : "";
		new_material_folder.reset(); // created in the library, and saved from this window
		ImGui::OpenPopup("New Material");
	}
	if (!new_material_folder)
		draw_create_material_popup();
	ImGui::SameLine();
	if (ImGui::Button("Duplicate", ImVec2{ half_width, 0.0f }))
	{
		// (the controls below still show the original material in this frame, and the copy from the next one)
		edited_material = material_library->duplicate(material);
		unsaved_materials.insert(edited_material.get());
		set_material_editor_status("Created '" + edited_material->get_name() + "' (not saved yet)", false);
	}

	ImGui::Separator();

	// preview of the material as it is while it is edited, with what identifies it next to it
	draw_material_preview(shown_material, {}, EDITOR_PREVIEW_SIZE);
	ImGui::BeginGroup();

	// name of the material (renamed when the field loses the focus or Enter is pressed; the default material cannot be
	// renamed, since the renderer finds it by its name)
	const bool is_default_material = material.get_name() == Material_Library::DEFAULT_MATERIAL;
	Gui_Widgets::draw_label("Name", MIN_NAME_FIELD_WIDTH);
	ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x);
	if (ImGui::GetActiveID() != ImGui::GetID("##MaterialName"))
	{ // while the field is not being edited, it shows the name of the material
		material_name_buffer.fill('\0');
		material.get_name().copy(material_name_buffer.data(), material_name_buffer.size() - 1);
	}
	ImGui::BeginDisabled(is_default_material);
	ImGui::InputText("##MaterialName", material_name_buffer.data(), material_name_buffer.size());
	ImGui::EndDisabled();
	if (is_default_material)
		Tooltip::show_for_item("The default material cannot be renamed");
	if (ImGui::IsItemDeactivatedAfterEdit() && material.get_name() != material_name_buffer.data())
	{
		std::string error;
		if (material_library->rename(material, material_name_buffer.data(), error))
			unsaved_materials.insert(&material);
		else
			set_material_editor_status(error, true);
	}

	// shader, instancing, and descriptor file of the material (not editable)
	Gui_Widgets::draw_text("Shader: " + (material.get_shader() ? material.get_shader()->get_name() : "None"));
	Gui_Widgets::draw_text(material.get_supports_instancing() ? "Instancing: Yes" : "Instancing: No");
	const std::string file = material.get_file_path().empty() ? "Not saved yet" : material.get_file_path().filename().string();
	Gui_Widgets::draw_text("File: " + file);
	if (!material.get_file_path().empty())
		Tooltip::show_for_item(material.get_file_path().string());
	ImGui::EndGroup();

	// controls of the parameters, textures, and environment map of the material (the changes are seen immediately on
	// every object that uses it, since the objects share the material)
	ImGui::Separator();
	draw_material_parameter_controls(material);
	ImGui::Separator();
	draw_material_texture_controls(material);
	ImGui::Separator();
	draw_material_environment_controls(material);
	ImGui::Separator();

	// buttons to save the material to its descriptor file (or to a new file in the materials directory of the assets),
	// and to reload it from its file (discarding its unsaved changes)
	if (ImGui::Button("Save", ImVec2{ half_width, 0.0f }))
	{
		const std::filesystem::path file_path = material.get_file_path().empty()
			? Material_Library::make_new_descriptor_path(material.get_name(), core->get_assets_dir() / "materials")
			: material.get_file_path();
		std::string                 error;
		if (Material_Library::save(material, file_path, error))
		{
			unsaved_materials.erase(&material);
			set_material_editor_status("Saved to " + file_path.filename().string(), false);
		}
		else
			set_material_editor_status("Failed to save: " + error, true);
	}
	ImGui::SameLine();
	ImGui::BeginDisabled(material.get_file_path().empty());
	if (ImGui::Button("Reload From File", ImVec2{ half_width, 0.0f }))
	{
		std::string error;
		if (material_library->reload(material, *core->get_shader_library(), error))
		{
			unsaved_materials.erase(&material);
			set_material_editor_status("Reloaded from " + material.get_file_path().filename().string(), false);
		}
		else
			set_material_editor_status("Failed to reload: " + error, true);
	}
	ImGui::EndDisabled();

	// result of the last action
	if (!material_editor_status.empty())
	{
		const ImVec4& color = material_editor_status_is_error ? Gui_Widgets::ERROR_COLOR : Gui_Widgets::SUCCESS_COLOR;
		Gui_Widgets::draw_text(material_editor_status, color);
	}

	ImGui::End();
}


void GUI::draw_tree_node_recursive(const std::shared_ptr<Node>& node)
{
	if (!node)
		return; // safety check

	// hide gizmo nodes from the tree view to prevent clutter and confusion
	if (node->get_gizmo_type() != Gizmo_Type::NONE)
		return;

	// get selection manager to check if this node is selected
	auto& selection_manager = Core::get_instance()->get_selection_manager();
	bool  is_selected       = (selection_manager->get_selected_node_id() == node->get_id());

	// create flags for the tree node based on its state and type
	ImGuiTreeNodeFlags flags = ImGuiTreeNodeFlags_OpenOnArrow | ImGuiTreeNodeFlags_OpenOnDoubleClick;

	// if the node is selected, add the Selected flag
	if (is_selected)
		flags |= ImGuiTreeNodeFlags_Selected;

	// if the node has no children, make it a leaf node
	if (!node->is_composite())
		flags |= ImGuiTreeNodeFlags_Leaf | ImGuiTreeNodeFlags_NoTreePushOnOpen;

	// if the node is a light, do no show an arrow as if it was a leaf node (gizmos are hidden)
	if (node->get_type() == Node_Type::LIGHT)
		flags |= ImGuiTreeNodeFlags_Leaf | ImGuiTreeNodeFlags_NoTreePushOnOpen;

	// determine icon/prefix based on node type
	std::string node_label;
	switch (node->get_type())
	{
		case Node_Type::CAMERA: node_label = "[CAMERA] " + node->get_name(); break;
		case Node_Type::LIGHT: node_label = "[LIGHT] " + node->get_name(); break;
		case Node_Type::COMPOSITE_MODEL:
		case Node_Type::COMPOSITE_ASSIMP_MODEL:
		case Node_Type::COMPOSITE_SHAPE_MODEL: node_label = "[GROUP] " + node->get_name(); break;
		case Node_Type::MODEL:
		case Node_Type::ASSIMP_MODEL:
		case Node_Type::SHAPE_MODEL: node_label = "[MODEL] " + node->get_name(); break;
		default: node_label = "[UNKNOWN] " + node->get_name(); break;
	}

	// push a unique id for this tree node
	ImGui::PushID(static_cast<int>(node->get_id()));

	// auto-expand only nodes on the selection path (root -> ... -> selected),
	// but not the selected node itself, and do so only once per selection change
	if (scene_graph_auto_open_ids.contains(node->get_id()))
		ImGui::SetNextItemOpen(true, ImGuiCond_Always);

	// draw the tree node and get whether it is open; a node that cannot be selected is listed greyed out (a click on it does
	// not select it, see handle_node_selection)
	const bool is_selectable = node->get_is_selectable();
	if (!is_selectable)
		ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
	const bool is_label_cut =
		ImGui::GetTreeNodeToLabelSpacing() + ImGui::CalcTextSize(node_label.c_str()).x > ImGui::GetContentRegionAvail().x;
	bool node_open = ImGui::TreeNodeEx(node_label.c_str(), flags);
	if (!is_selectable)
		ImGui::PopStyleColor();
	// the whole label, when the window is too narrow for it (unless something is being dragged, which has its own text)
	if (is_label_cut && ImGui::GetDragDropPayload() == nullptr)
		Tooltip::show_for_item(node_label);

	// DRAG SOURCE: only the nodes that can be moved are a drag source
	if (node->get_is_movable() && ImGui::BeginDragDropSource())
	{
		// set payload to carry the node id
		std::uint32_t node_id = node->get_id();
		ImGui::SetDragDropPayload("SCENE_GRAPH_NODE", &node_id, sizeof(node_id));

		// display a preview of the node being dragged
		ImGui::Text("Moving %s", node->get_name().c_str());

		ImGui::EndDragDropSource(); // end the drag source
	}

	// DROP TARGET: every node takes a material dragged from the Assets window (given to it if it is a model), and the nodes that
	// can be parents take the nodes dragged in the Scene Graph
	if (ImGui::BeginDragDropTarget())
	{
		assets_window.accept_material_drop(node);
		if (const ImGuiPayload* payload = node->get_can_be_parent() ? ImGui::AcceptDragDropPayload("SCENE_GRAPH_NODE") : nullptr)
		{
			// get the node manager from the Core instance to resolve node ids to node pointers
			auto&         node_manager    = Core::get_instance()->get_node_manager();
			std::uint32_t dragged_node_id = *(const std::uint32_t*)payload->Data;
			auto          dragged_node    = node_manager->get_node_by_id(dragged_node_id);
			auto          target_node     = node; // the current node in the recursion is the target

			// perform validation before re-parenting
			bool is_valid_operation = true;
			if (!dragged_node || !target_node || dragged_node == target_node)
			{
				is_valid_operation = false; // cannot drop on self or if nodes are invalid
			}
			else if (!target_node->get_can_be_parent())
			{
				std::cerr << "[WARNING::GUI::draw_tree_node_recursive] Invalid drop: Target node '" << target_node->get_name()
						  << "' cannot be a parent" << std::endl;
				is_valid_operation = false;
			}
			else
			{
				// cycle check: a node cannot be parented to its own descendant
				for (auto p = target_node->get_parent(); p; p = p->get_parent())
				{
					if (p == dragged_node)
					{ // if any ancestor of the target node is the dragged node, it's an invalid operation
						std::cerr << "[WARNING::GUI::draw_tree_node_recursive] Invalid drop: "
									 " Cannot parent a node to its own descendant"
								  << std::endl;
						is_valid_operation = false;
						break;
					}
				}
			}

			// if the operation is valid, proceed with re-parenting and transform preservation
			if (is_valid_operation)
			{
				// the world transform of the old parent (the identity for a root node), to keep the node where it is in the world
				glm::mat4 old_parent_world{ 1.0f };

				// re-parent the node
				if (auto old_parent = dragged_node->get_parent())
				{
					old_parent_world = old_parent->get_world_model_matrix();
					old_parent->remove_child(dragged_node);
				}
				target_node->add_child(dragged_node);

				// express the transform of the node (or the position and direction of a light) relative to the new parent
				dragged_node->rebase_transform(old_parent_world, target_node->get_world_model_matrix());

				std::cout << "[INFO::GUI::draw_tree_node_recursive] Reparented node '" << dragged_node->get_name() << "' to '"
						  << target_node->get_name() << "'" << std::endl;
			}
		}

		ImGui::EndDragDropTarget(); // end the drop target
	}

	// consume the pending open request for this node if it exists after drawing the node once
	if (scene_graph_pending_open_ids.contains(node->get_id()))
		scene_graph_pending_open_ids.erase(node->get_id());

	// always scroll the selected row into view (do not gate on auto-open set)
	if (is_selected)
		ImGui::SetScrollHereY();

	// handle selection on click
	if (ImGui::IsItemClicked())
		handle_node_selection(node->get_id());

	// only pop the tree if it was pushed (i.e. node has children)
	const bool tree_pushed = (flags & ImGuiTreeNodeFlags_NoTreePushOnOpen) == 0;

	if (node_open && tree_pushed)
	{ // if the node is open and has childrenn (i.e. tree level was pushed), draw its children recursively
		for (const auto& child : node->get_children())
			if (child)                           // ensure child is valid
				draw_tree_node_recursive(child); // recursive call for child nodes

		ImGui::TreePop(); // end the tree node
	}

	ImGui::PopID(); // pop the unique id
}

void GUI::handle_node_selection(std::uint32_t node_id)
{
	// get the node manager and selection manager from the Core instance
	auto& node_manager      = Core::get_instance()->get_node_manager();
	auto& selection_manager = Core::get_instance()->get_selection_manager();

	// store the original node id for comparison and logging
	std::uint32_t original_node_id = node_id;
	// resolve gizmo to parent light if applicable
	auto node = node_manager->get_node_by_id(node_id);
	if (node && node->get_gizmo_type() != Gizmo_Type::NONE)
	{
		// this is a gizmo, resolve to parent light
		std::uint32_t gizmo_id = node_id; // store the gizmo id for logging
		auto          parent   = node->get_parent();
		if (parent && parent->get_type() == Node_Type::LIGHT)
		{ // if the parent exists and is a light, use its id instead and update the node pointer
			node_id = parent->get_id();
			node    = parent;

			std::cout << "[INFO::GUI::handle_node_selection] Resolved gizmo model '" << node->get_name() << "' (id " << gizmo_id
					  << ") to its parent light '" << node->get_name() << "' (id " << node_id << ")" << std::endl;
		}
		else
		{
			// otherwise, print a warning and return without changing selection
			std::cerr << "[WARNING::GUI::handle_node_selection] Could not resolve gizmo model '" << node->get_name() << "' (id " << gizmo_id
					  << ") to a parent light. Selection will not change" << std::endl;
			return;
		}
	}

	// a node that cannot be selected (for example helper geometry of the scene) is not selected from the Scene Graph either
	if (node && !node->get_is_selectable())
	{
		std::cout << "[INFO::GUI::handle_node_selection] Node '" << node->get_name() << "' (id " << node_id << ") cannot be selected"
				  << std::endl;
		return;
	}

	// if the selected node is already selected, do not proceed (no redundant selection and logging)
	if (selection_manager->get_selected_node_id() == original_node_id)
		return;

	// set the selected node in the selection manager and log the selection
	selection_manager->set_selected_node_id(node_id);

	std::cout << "[INFO::GUI::handle_node_selection] Selected node '" << (node ? node->get_name() : "Unknown") << "' (id " << node_id << ")"
			  << std::endl;
}

void GUI::update_scene_graph_auto_open_set()
{
	// get the node manager and selection manager from the Core instance
	auto& node_manager      = Core::get_instance()->get_node_manager();
	auto& selection_manager = Core::get_instance()->get_selection_manager();

	// get the currently selected node id
	const std::uint32_t selected_id = selection_manager->get_selected_node_id();

	// if selection did not change, do not touch open state (allows manual collapsing)
	if (selected_id == last_auto_open_selected_id)
		return;
	last_auto_open_selected_id = selected_id; // update last selected id

	scene_graph_auto_open_ids.clear(); // clear previous auto-open set

	if (selected_id == 0)
		return; // no selection, nothing to auto-open, return

	// get the currently selected node
	auto selected = selection_manager->get_selected_node(node_manager.get());
	if (!selected)
		return; // safety check, return if selected node is invalid

	// even though gizmo nodes are hidden from the tree view,
	// if a gizmo node is selected, do not auto-open anything
	if (selected->get_gizmo_type() != Gizmo_Type::NONE)
		return;

	// build the chain of node ids from the selected node up to the root
	// (only open the ancestor chain, not the selected node itself, which
	// reveals the selected node but does not auto-expand it)
	for (auto parent = selected->get_parent(); parent; parent = parent->get_parent())
	{
		scene_graph_auto_open_ids.insert(parent->get_id());
		// arm open requests for this selection change
		scene_graph_pending_open_ids.insert(parent->get_id());
	}
}


void GUI::draw_light_controls(Light* light)
{
	if (!light)
		return; // safety check

	if (auto gizmo = light->get_gizmo())
	{                                                         // if the light has a gizmo, create a checkbox to toggle its visibility
		bool is_gizmo_visible = gizmo->get_is_visible();      // get current visibility state
		if (ImGui::Checkbox("Show Gizmo", &is_gizmo_visible)) // if the checkbox state is changed
			gizmo->set_is_visible(is_gizmo_visible);          // update the gizmo visibility accordingly

		ImGui::Separator(); // add a separator after the checkbox
	}

	switch (light->get_light_type()) // switch based on the type of the light
	{
		case Light_Type::DIRECTIONAL_LIGHT: // if the Light is a Directional Light
		{
			// dynamically cast the light to a Directional_Light object
			auto directional_light = dynamic_cast<Directional_Light*>(light);
			// draw controls for the directional light
			draw_directional_light_controls(directional_light);
		}
		break;
		case Light_Type::POINT_LIGHT: // if the Light is a Point Light
		{
			// dynamically cast the light to a Point Light object
			auto point_light = dynamic_cast<Point_Light*>(light);
			// draw controls for the point light
			draw_point_light_controls(dynamic_cast<Point_Light*>(light));
		}
		break;
		case Light_Type::SPOTLIGHT: // if the Light is a Spotlight
		{
			// dynamically cast the light to a Spotlight object
			auto spotlight = dynamic_cast<Spotlight*>(light);
			// draw controls for the spotlight
			draw_spotlight_controls(dynamic_cast<Spotlight*>(light));
		}
		break;
		case Light_Type::UNDEFINED: // if the Light is of an undefined type
			std::cerr << "[ERROR::GUI::draw_light_controls] UNDEFINED light type for light '" << light->get_name() << "'" << std::endl;
			return;
		default: // if the Light is of an unknown type
			std::cerr << "[ERROR::GUI::draw_light_controls] Unknown light type for light '" << light->get_name() << "'" << std::endl;
			return;
	}
}

void GUI::draw_directional_light_controls(Directional_Light* directional_light)
{
	// use PushID to create a unique id for each directional light
	ImGui::PushID(directional_light->get_name().c_str());

	// get the color of the directional light
	glm::vec3 color = directional_light->get_diffuse();
	// create a color picker for the directional light's color
	if (draw_color_control("Albedo", color))
	{                                          // if the color control is used
		directional_light->set_diffuse(color); // set the new color of the directional light
	}

	// the position and the direction of a light that cannot be moved are shown, but cannot be changed
	ImGui::BeginDisabled(!directional_light->get_is_movable());

	// get the position of the directional light (it only serves visualization purposes)
	glm::vec3 pos = directional_light->get_position();
	// create a control for the x, y, and z components of the directional light's position
	if (draw_vec3_control(
			"Position",
			pos,
			false, // this is not a scale control
			MIN_POSITION_VALUE,
			MAX_POSITION_VALUE,
			INPUT_FIELD_WIDTH,
			POSITION_SPEED,
			POSITION_RESET_VALUE))
	{                                         // if the control is used
		directional_light->set_position(pos); // set the new position of the directional light
	}

	// retrieve the gizmo of the directional light and its rotation in Euler angles
	auto gizmo = directional_light->get_gizmo();
	if (gizmo)
	{ // only proceed if the gizmo exists
		glm::vec3 rotation_in_degrees = gizmo->get_rotation_in_euler_angles();
		// create a control for the x, y, and z components of the directional light's rotation
		if (draw_vec3_control(
				"Direction (Rotation)",
				rotation_in_degrees,
				false, // this is not a scale control
				MIN_ROTATION_VALUE,
				MAX_ROTATION_VALUE,
				INPUT_FIELD_WIDTH,
				ROTATION_SPEED,
				ROTATION_RESET_VALUE))
		{ // if the control is used
			// set the new rotation of the directional light's gizmo
			gizmo->set_rotation_in_euler_angles(rotation_in_degrees);
			// update the light's direction based on the gizmo's new forward vector,
			// without causing the gizmo to be re-oriented by set_forward() again
			directional_light->set_direction_only(gizmo->get_forward());
		}
	}

	ImGui::EndDisabled(); // end of the position and the direction

	// the shadows of the light: whether it has them, and only then how they are drawn
	bool has_shadows = directional_light->get_has_shadows();
	if (ImGui::Checkbox("Cast Shadows", &has_shadows))
		directional_light->set_has_shadows(has_shadows);
	Tooltip::show_for_item("The objects cast shadows from this light, while the Shadows check box of the Debug window is on");
	if (has_shadows)
	{
		GLfloat shadow_bias = directional_light->get_shadow_bias();
		ImGui::BeginGroup(); // so that the tooltip is the one of the whole control
		if (draw_float_control(
				"Shadow Bias",
				shadow_bias,
				0.0f,
				Directional_Light::MAX_SHADOW_BIAS,
				INPUT_FIELD_WIDTH,
				SHADOW_BIAS_SPEED,
				Directional_Light::DEFAULT_SHADOW_BIAS))
			directional_light->set_shadow_bias(shadow_bias);
		ImGui::EndGroup();
		Tooltip::show_for_item(
			"Multiplies the distance, calculated for each surface, that keeps it from shadowing itself: a larger value "
			"removes stripes on the lit surfaces, and a smaller one brings a shadow closer to its object");

		int shadow_filter_radius = directional_light->get_shadow_filter_radius();
		Gui_Widgets::draw_label("Shadow Filter Radius", MIN_DRAG_FIELD_WIDTH);
		ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x);
		if (ImGui::DragInt(
				"##ShadowFilterRadius",
				&shadow_filter_radius,
				0.05f,
				0,
				Directional_Light::MAX_SHADOW_FILTER_RADIUS,
				"%d",
				ImGuiSliderFlags_AlwaysClamp))
			directional_light->set_shadow_filter_radius(shadow_filter_radius);
		Tooltip::show_for_item("How far the edges of the shadows are softened, in texels of the shadow map (0 for the sharpest edge)");
	}

	ImGui::PopID(); // use PopID to end the unique id scope for the directional light
}

void GUI::draw_point_light_controls(Point_Light* point_light)
{
	// use PushID to create a unique id for each point light
	ImGui::PushID(point_light->get_name().c_str());

	// get the color of the point light
	glm::vec3 color = point_light->get_diffuse();
	// create a color picker for the point light's color
	if (draw_color_control("Albedo", color))
	{                                    // if the color control is used
		point_light->set_diffuse(color); // set the new color of the point light
	}

	// the position of a light that cannot be moved is shown, but cannot be changed
	ImGui::BeginDisabled(!point_light->get_is_movable());

	// get the position of the point light
	glm::vec3 pos = point_light->get_position();
	// create a control for the x, y, and z components of the point light's position
	if (draw_vec3_control(
			"Position",
			pos,
			false, // this is not a scale control
			MIN_POSITION_VALUE,
			MAX_POSITION_VALUE,
			INPUT_FIELD_WIDTH,
			POSITION_SPEED,
			POSITION_RESET_VALUE))
	{                                   // if the control is used
		point_light->set_position(pos); // set the new position of the point light
	}

	ImGui::EndDisabled(); // end of the position

	ImGui::PopID(); // use PopID to end the unique id scope for the point light
}

void GUI::draw_spotlight_controls(Spotlight* spotlight)
{
	// use PushID to create a unique id for each spotlight
	ImGui::PushID(spotlight->get_name().c_str());

	// get the color of the spotlight
	glm::vec3 color = spotlight->get_diffuse();
	// create a color picker for the spotlight's color
	if (draw_color_control("Albedo", color))
	{                                  // if the color control is used
		spotlight->set_diffuse(color); // set the new color of the spotlight
	}

	// the position and the direction of a light that cannot be moved are shown, but cannot be changed
	ImGui::BeginDisabled(!spotlight->get_is_movable());

	// get the position of the spotlight
	glm::vec3 pos = spotlight->get_position();
	// create a control for the x, y, and z components of the spotlight's position
	if (draw_vec3_control(
			"Position",
			pos,
			false, // this is not a scale control
			MIN_POSITION_VALUE,
			MAX_POSITION_VALUE,
			INPUT_FIELD_WIDTH,
			POSITION_SPEED,
			POSITION_RESET_VALUE))
	{                                 // if the control is used
		spotlight->set_position(pos); // set the new position of the spotlight
	}

	// retrieve the gizmo of the spotlight and its rotation in Euler angles
	auto gizmo = spotlight->get_gizmo();
	if (gizmo)
	{ // only proceed if the gizmo exists
		glm::vec3 rotation_in_degrees = gizmo->get_rotation_in_euler_angles();
		// create a control for the x, y, and z components of the spotlight's rotation
		if (draw_vec3_control(
				"Direction (Rotation)",
				rotation_in_degrees,
				false, // this is not a scale control
				MIN_ROTATION_VALUE,
				MAX_ROTATION_VALUE,
				INPUT_FIELD_WIDTH,
				ROTATION_SPEED,
				ROTATION_RESET_VALUE))
		{ // if the control are used
		  // set the new rotation of the spotlight's gizmo
			gizmo->set_rotation_in_euler_angles(rotation_in_degrees);
			// update the light's direction based on the gizmo's new forward vector,
			// without causing the gizmo to be re-oriented by set_forward again
			spotlight->set_direction_only(gizmo->get_forward());
		}
	}

	ImGui::EndDisabled(); // end of the position and the direction

	// get the inner and outer cut-off angles of the spotlight and
	// convert them from radians (cosine) to degrees for the controls
	float inner_cutoff = glm::degrees(glm::acos(spotlight->get_inner_cutoff()));
	float outer_cutoff = glm::degrees(glm::acos(spotlight->get_outer_cutoff()));
	// create controls for the inner and outer cut-off angles of the spotlight
	Gui_Widgets::draw_text("Cut-Off Angles (in degrees):");
	if (draw_float_control(
			"Inner",
			inner_cutoff,
			MIN_CUTOFF_VALUE,
			outer_cutoff, // inner_cutoff <= outer_cutoff
			INPUT_FIELD_WIDTH,
			CUTOFF_ANGLES_SPEED,
			INNER_CUTOFF_RESET_VALUE))
	{
		// if the control is used, convert back to radians and cosine
		// and set the new inner cut-off angle for the spotlight
		spotlight->set_inner_cutoff(glm::cos(glm::radians(inner_cutoff)));
	}
	if (draw_float_control(
			"Outer",
			outer_cutoff,
			inner_cutoff,
			MAX_CUTOFF_VALUE, // outer_cutoff >= inner_cutoff
			INPUT_FIELD_WIDTH,
			CUTOFF_ANGLES_SPEED,
			OUTER_CUTOFF_RESET_VALUE))
	{
		// if the control is used, convert back to radians and cosine
		// and set the new outer cut-off angle for the spotlight
		spotlight->set_outer_cutoff(glm::cos(glm::radians(outer_cutoff)));
	}

	ImGui::PopID(); // use PopID to end the unique id scope for the spotlight
}

void GUI::draw_model_controls(Node* model)
{
	// use PushID to create a unique id for each model
	ImGui::PushID(model->get_name().c_str());

	// the transform of a node that cannot be moved is shown, but cannot be changed
	ImGui::BeginDisabled(!model->get_is_movable());

	// get the position of the model
	glm::vec3 pos = model->get_position();
	// create a control for the x, y, and z components of the model's position
	if (draw_vec3_control(
			"Position",
			pos,
			false, // this is not a scale control
			MIN_POSITION_VALUE,
			MAX_POSITION_VALUE,
			INPUT_FIELD_WIDTH,
			POSITION_SPEED,
			POSITION_RESET_VALUE))
	{                             // if the control is used
		model->set_position(pos); // set the new position of the model
	}

	// get the rotation in Euler angles
	glm::vec3 rotation_in_degrees = model->get_rotation_in_euler_angles();
	// create a control for the x, y, and z components of the model's rotation
	if (draw_vec3_control(
			"Rotation",
			rotation_in_degrees,
			false, // this is not a scale control
			MIN_ROTATION_VALUE,
			MAX_ROTATION_VALUE,
			INPUT_FIELD_WIDTH,
			ROTATION_SPEED,
			ROTATION_RESET_VALUE))
	{                                                             // if the control is used
		model->set_rotation_in_euler_angles(rotation_in_degrees); // set the new rotation of the model
	}

	// get the scale of the model
	glm::vec3 scale = model->get_scale();
	// if the model is a shape, use a faster speed for scaling, otherwise use the default speed
	float speed = model->get_type() == Node_Type::SHAPE_MODEL ? SCALE_SPEED * 5.0f : SCALE_SPEED;
	// create a control for the x, y, and z components of the model's scale
	if (draw_vec3_control(
			"Scale",
			scale,
			true, // this is the scale control
			MIN_SCALE_VALUE,
			MAX_SCALE_VALUE,
			INPUT_FIELD_WIDTH,
			speed,
			SCALE_RESET_VALUE))
	{                            // if the control is used
		model->set_scale(scale); // set the new scale of the model
	}

	ImGui::EndDisabled(); // end of the transform

	// below the transform, which keeps its place whatever the material shows (a node that cannot be moved can still change both)
	draw_shadow_caster_control(*model);
	draw_material_section(*model);

	ImGui::PopID(); // use PopID to end the unique id scope for the model
}

void GUI::draw_shadow_caster_control(Node& model)
{
	// the nearest group or model around this one that is set to cast no shadows (if any), which decides for what is inside it
	auto blocking_node = model.get_parent();
	while (blocking_node && blocking_node->get_is_shadow_caster()) blocking_node = blocking_node->get_parent();

	bool casts_shadows = model.casts_shadows();
	ImGui::BeginDisabled(blocking_node != nullptr);
	if (ImGui::Checkbox("Casts Shadows", &casts_shadows))
		model.set_is_shadow_caster(casts_shadows);
	ImGui::EndDisabled();
	Tooltip::show_for_item("It casts shadows, with everything inside it, while the Shadows check box of the Debug window is on");
	if (blocking_node)
	{
		Gui_Widgets::draw_note("It is inside '" + blocking_node->get_name() + "', which casts no shadows.");
	}
}

void GUI::draw_material_section(Node& model)
{
	ImGui::Separator();
	ImGui::PushFont(bold_font);
	ImGui::Text("MATERIAL");
	ImGui::PopFont();

	if (model.get_meshes().empty())
	{ // nothing of the node itself is drawn with a material
		const bool is_group = !model.get_children().empty() || model.get_type() == Node_Type::COMPOSITE_MODEL ||
			model.get_type() == Node_Type::COMPOSITE_ASSIMP_MODEL || model.get_type() == Node_Type::COMPOSITE_SHAPE_MODEL;
		Gui_Widgets::draw_note(is_group ? "A material is given to a model, not to a group." : "This model has no meshes.");
		return;
	}

	// the materials that draw the meshes of the model (the one of the model, their own, or the default one), each once
	const Renderer*                        renderer = Core::get_instance()->get_renderer();
	std::vector<std::shared_ptr<Material>> materials;
	bool                                   has_mesh_material{ false }; // whether a mesh has a material of its own
	for (const auto& mesh : model.get_meshes())
	{
		if (!mesh)
			continue;
		has_mesh_material   = has_mesh_material || mesh->get_material() != nullptr;
		const auto material = renderer->get_mesh_material(model, *mesh);
		if (material && std::find(materials.begin(), materials.end(), material) == materials.end())
			materials.push_back(material);
	}
	if (materials.empty())
		return;

	const auto& material_library = Core::get_instance()->get_material_library();
	const auto  assigned         = model.get_material();
	const bool  has_several      = !assigned && materials.size() > 1;
	if (has_several)
	{ // each mesh keeps its own material, so each one is listed with its own Edit button
		ImGui::Text("Mesh Materials (%zu)", materials.size());
		for (const auto& material : materials)
		{
			ImGui::PushID(material.get());
			draw_material_header(
				material,
				model.get_material_overrides(),
				MESH_PREVIEW_SIZE,
				material->get_shader() ? material->get_shader()->get_name() : "No shader");
			if (ImGui::Button("Edit", ImVec2{ ImGui::GetContentRegionAvail().x, 0.0f }))
				open_material_editor(material);
			ImGui::PopID();
		}
	}
	else
	{
		const auto& material = materials.front();
		std::string detail   = material->get_shader() ? material->get_shader()->get_name() : "No shader";
		if (!assigned) // where the material comes from, when it is not assigned to the model
			detail += has_mesh_material ? ", from the mesh" : ", used by default";
		draw_material_header(material, model.get_material_overrides(), MODEL_PREVIEW_SIZE, detail);
	}

	// combo box to assign a material of the material library to the model at runtime, which replaces the materials
	// of all its meshes (or to go back to "Mesh Materials": the meshes' own materials, e.g., those of an imported
	// model, or the default material). The entry is not named "Default", since the default material of the library
	// is also listed, and ImGui identifies the items by their labels
	const std::string preview = assigned ? assigned->get_name() : "Mesh Materials";
	ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x);
	if (ImGui::BeginCombo("##Material", preview.c_str()))
	{
		if (ImGui::Selectable("Mesh Materials", !assigned))
		{
			model.set_material(nullptr);
			log_material_assignment(model, nullptr);
		}
		Tooltip::show_for_item("Each mesh is drawn with its own material (e.g., an imported one) or the Default material");
		for (const auto& library_material : material_library->get_materials())
		{
			const bool is_selected = library_material == assigned;
			if (ImGui::Selectable(library_material->get_name().c_str(), is_selected))
			{
				model.set_material(library_material);
				log_material_assignment(model, library_material);
			}
			if (is_selected)
				ImGui::SetItemDefaultFocus();
		}
		ImGui::EndCombo();
	}

	// buttons to edit the material in the Material Editor and to remove the one that is assigned (with several mesh
	// materials there is none to remove, and each has its Edit button above)
	if (!has_several)
	{
		const float half_width = (ImGui::GetContentRegionAvail().x - ImGui::GetStyle().ItemSpacing.x) * 0.5f;
		if (ImGui::Button("Edit", ImVec2{ half_width, 0.0f }))
			open_material_editor(materials.front());
		ImGui::SameLine();
		ImGui::BeginDisabled(!assigned);
		if (ImGui::Button("Clear", ImVec2{ half_width, 0.0f }))
		{
			model.set_material(nullptr);
			log_material_assignment(model, nullptr);
		}
		Tooltip::show_for_item("Removes the assigned material: each mesh is drawn with its own material or the Default material");
		ImGui::EndDisabled();
	}
	else
		Gui_Widgets::draw_note("A change applies to all of them.");

	draw_object_parameter_controls(model);
}

void GUI::log_material_assignment(const Node& model, const std::shared_ptr<Material>& material) const
{
	std::cout << "[INFO::GUI::log_material_assignment] "
			  << (material ? "Assigned the material '" + material->get_name() + "' to" : std::string{ "Removed the assigned material of" })
			  << " the node '" << model.get_name() << "' (id " << model.get_id() << ")"
			  << (material ? "" : ": its meshes use their own materials") << std::endl;
}

void GUI::draw_material_preview(const std::shared_ptr<Material>& material, const Material_Parameters& overrides, float size)
{
	const ImVec2 position{ ImGui::GetCursorScreenPos() };
	ImGui::Dummy(ImVec2{ size, size });
	// while it is scrolled out of the view (e.g., to change a parameter at the end of the window) it is not asked for, so not drawn
	if (ImGui::IsItemVisible())
		icon_images.draw_material(ImGui::GetWindowDrawList(), material, overrides, position, size);
	Gui_Widgets::same_line_if_fits(MIN_PREVIEW_TEXT_WIDTH);
}

void GUI::draw_material_header(
	const std::shared_ptr<Material>& material,
	const Material_Parameters&       overrides,
	float                            preview_size,
	const std::string&               detail)
{
	draw_material_preview(material, overrides, preview_size);
	ImGui::BeginGroup();
	const bool is_unsaved = unsaved_materials.contains(material.get());
	ImGui::PushFont(bold_font);
	Gui_Widgets::draw_text(material->get_name() + (is_unsaved ? " *" : ""));
	ImGui::PopFont();
	if (is_unsaved)
		Tooltip::show_for_item("The material has unsaved changes");
	Gui_Widgets::draw_note(detail);
	ImGui::EndGroup();
}


void GUI::draw_object_parameter_controls(Node& model)
{
	// the materials that draw the meshes of the model (the one of the model, their own, or the default one), each once
	const Renderer*                        renderer = Core::get_instance()->get_renderer();
	std::vector<std::shared_ptr<Material>> materials;
	for (const auto& mesh : model.get_meshes())
	{
		const auto material = mesh ? renderer->get_mesh_material(model, *mesh) : nullptr;
		if (material && std::find(materials.begin(), materials.end(), material) == materials.end())
			materials.push_back(material);
	}
	if (materials.empty())
		return;

	// what the model can change: the parameters of the shaders of its materials, with the value that it is drawn with
	const Material_Parameters           overrides  = model.get_material_overrides();
	const std::vector<Object_Parameter> parameters = Object_Parameters::get_parameters(materials, overrides);
	if (parameters.empty())
		Gui_Widgets::draw_note("The shaders have no material parameters.");

	// each control shows the value that the model is drawn with, and changes the model's own (its override), never the
	// material's. A parameter that a material blocks is disabled, with the reason
	for (const auto& parameter : parameters)
	{
		ImGui::PushID(parameter.name.c_str());
		ImGui::BeginDisabled(!parameter.disabled_reason.empty());
		// the label of a parameter that the model overrides is highlighted, with a button that removes the override at the right of
		// the line, or below a label that leaves it no room (the value of the material is written below the control)
		const std::string label = String_Utils::to_sentence_case(parameter.name);
		if (parameter.is_overridden)
		{
			Gui_Widgets::draw_text(label, Gui_Widgets::HIGHLIGHT_COLOR);
			Tooltip::show_for_item("The model has its own value: the material gives another");
			Gui_Widgets::same_line_if_fits(BUTTON_WIDTH);
			ImGui::SetCursorPosX(ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x - BUTTON_WIDTH);
			if (ImGui::Button("Reset", ImVec2{ BUTTON_WIDTH, 0.0f }))
			{
				model.remove_material_override(parameter.name);
				std::cout << "[INFO::GUI::draw_object_parameter_controls] Removed the override '" << parameter.name << "' of the node '"
						  << model.get_name() << "' (id " << model.get_id() << "): its materials give the value" << std::endl;
			}
			Tooltip::show_for_item("The model is drawn with the value of its material again");
		}
		else
			Gui_Widgets::draw_text(label);
		Material_Value value = parameter.value;
		ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x);
		if (draw_parameter_value_control(parameter.name, value))
		{
			model.set_material_override(parameter.name, value);
			pending_override_log =
				"'" + parameter.name + "' of the node '" + model.get_name() + "' (id " + std::to_string(model.get_id()) + ")";
		}
		ImGui::EndDisabled();
		if (parameter.is_overridden)
			Gui_Widgets::draw_note("Material: " + Object_Parameters::describe_value(parameter.name, parameter.material_value));
		if (!parameter.disabled_reason.empty())
			Gui_Widgets::draw_note(parameter.disabled_reason);
		ImGui::PopID();
	}

	// what the model overrides, as a whole (the controls above mark each one)
	if (!parameters.empty())
	{
		const std::size_t overridden_count = Object_Parameters::count_overridden(parameters);
		if (overridden_count > 0)
			Gui_Widgets::draw_note(
				"The model overrides " + std::to_string(overridden_count) + " of " + std::to_string(parameters.size()) + " parameters.");
		else
			Gui_Widgets::draw_note("No overrides: the model is drawn with the values of its materials.");
	}

	// button that removes every override of the model, so that its materials give all the values again
	ImGui::BeginDisabled(overrides.empty());
	if (ImGui::Button("Reset to Material", ImVec2{ ImGui::GetContentRegionAvail().x, 0.0f }))
	{
		for (const auto& [parameter_name, value] : overrides) model.remove_material_override(parameter_name);
		std::cout << "[INFO::GUI::draw_object_parameter_controls] Removed " << overrides.size() << " override(s) of the node '"
				  << model.get_name() << "' (id " << model.get_id() << "): its materials give all its values" << std::endl;
	}
	Tooltip::show_for_item("The model is drawn with the values of its materials again");
	ImGui::EndDisabled();

	// a drag changes the value on every frame, so the override is logged once, when the control is let go
	if (!pending_override_log.empty() && !ImGui::IsAnyItemActive())
	{
		std::cout << "[INFO::GUI::draw_object_parameter_controls] Changed the override " << pending_override_log << std::endl;
		pending_override_log.clear();
	}
}

bool GUI::draw_parameter_value_control(const std::string& parameter_name, Material_Value& value)
{
	// the control of a parameter, by the type of its value (vectors whose name contains "color" are colors, and the
	// opacity goes from 0 to 1)
	const bool is_color = Object_Parameters::is_color(parameter_name, value);
	if (auto* float_value = std::get_if<float>(&value))
		return parameter_name == Material::OPACITY_PARAMETER
			? ImGui::DragFloat("##Value", float_value, OPACITY_SPEED, 0.0f, 1.0f, "%.3f", ImGuiSliderFlags_AlwaysClamp)
			: ImGui::DragFloat("##Value", float_value, 0.01f * std::max(1.0f, std::abs(*float_value)));
	if (auto* bool_value = std::get_if<bool>(&value))
		return ImGui::Checkbox("##Value", bool_value);
	if (auto* vec2_value = std::get_if<glm::vec2>(&value))
		return ImGui::DragFloat2("##Value", &vec2_value->x, 0.01f);
	if (auto* vec3_value = std::get_if<glm::vec3>(&value))
		return is_color ? ImGui::ColorEdit3("##Value", &vec3_value->x) : ImGui::DragFloat3("##Value", &vec3_value->x, 0.01f);
	if (auto* vec4_value = std::get_if<glm::vec4>(&value))
		return is_color ? ImGui::ColorEdit4("##Value", &vec4_value->x) : ImGui::DragFloat4("##Value", &vec4_value->x, 0.01f);
	return false;
}

void GUI::draw_create_material_popup()
{
	ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, ImVec2{ 0.5f, 0.5f });
	if (ImGui::BeginPopupModal("New Material", NULL, ImGuiWindowFlags_AlwaysAutoResize))
	{
		auto        core             = Core::get_instance();
		const auto& material_library = core->get_material_library();
		const auto& shader_library   = core->get_shader_library();

		// name of the new material (made unique by the material library, e.g., "Wood (2)")
		ImGui::Text("Name");
		ImGui::SameLine();
		ImGui::SetNextItemWidth(POPUP_WIDTH * 0.75f);
		if (ImGui::IsWindowAppearing())
			ImGui::SetKeyboardFocusHere();
		ImGui::InputTextWithHint("##NewMaterialName", "New Material", new_material_name_buffer.data(), new_material_name_buffer.size());

		// the first material of each shader, whose settings that depend on the shader (instanced rendering and the
		// environment map) the new materials of the shader copy
		const auto& materials               = material_library->get_materials();
		const auto  find_material_of_shader = [&materials](const std::shared_ptr<Shader>& shader) {
			const auto it =
				std::find_if(materials.begin(), materials.end(), [&shader](const auto& other) { return other->get_shader() == shader; });
			return it != materials.end() ? *it : nullptr;
		};

		// shader of the new material: the shaders that draw materials first (those with material parameters or texture
		// slots, whether or not a material of the library uses them yet), and then the other shaders (the renderer's own
		// shaders, such as the picking shader), grayed out, since a material would have nothing to set in them
		ImGui::Text("Shader");
		ImGui::SameLine();
		ImGui::SetNextItemWidth(POPUP_WIDTH * 0.75f);
		if (ImGui::BeginCombo("##NewMaterialShader", new_material_shader_name.c_str()))
		{
			for (const bool list_material_shaders : { true, false })
			{
				if (!list_material_shaders)
					ImGui::Separator();
				for (const auto& shader : shader_library->get_shaders())
				{
					if (Material::is_material_shader(*shader) != list_material_shaders)
						continue;
					const bool is_selected = shader->get_name() == new_material_shader_name;
					if (!list_material_shaders)
						ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
					if (ImGui::Selectable(shader->get_name().c_str(), is_selected))
						new_material_shader_name = shader->get_name();
					if (!list_material_shaders)
					{
						ImGui::PopStyleColor();
						Tooltip::show_for_item("This shader has no material parameters (e.g., an internal shader of the renderer)");
					}
					if (is_selected)
						ImGui::SetItemDefaultFocus();
				}
			}
			ImGui::EndCombo();
		}
		ImGui::TextColored(
			Gui_Widgets::NOTE_COLOR,
			"The parameters of the shader start at their defaults. Instancing and the\n"
			"environment map are those of the first material of the shader.");

		const auto shader = shader_library->get(new_material_shader_name);
		ImGui::BeginDisabled(!shader);
		if (ImGui::Button("Create", ImVec2(POPUP_BUTTON_WIDTH, POPUP_BUTTON_HEIGHT)))
		{
			// the new material has every parameter of its shader (with its default value), and the settings that depend on
			// the shader of the first material of the shader, if any (whether a shader supports instanced rendering, or
			// samples an environment map, is declared by its materials)
			const auto        material_of_shader  = find_material_of_shader(shader);
			const bool        supports_instancing = material_of_shader && material_of_shader->get_supports_instancing();
			const std::string name                = new_material_name_buffer[0] != '\0' ? new_material_name_buffer.data() : "New Material";
			const auto        material            = material_library->add(
				std::make_shared<Material>(name, shader, Material::get_shader_parameters(*shader), supports_instancing));
			if (material_of_shader)
				material->set_environment(material_of_shader->get_environment_mode(), material_of_shader->get_environment_resolution());
			if (new_material_folder && assets_window.save_new_material(material, *new_material_folder))
			{ // asked from the Assets window: saved in its folder, and opened in the Material Editor
				open_material_editor(material);
				set_material_editor_status("Created '" + material->get_name() + "' and saved it", false);
			}
			else
			{
				open_material_editor(material);
				unsaved_materials.insert(material.get());
				set_material_editor_status("Created '" + material->get_name() + "' (not saved yet)", false);
			}
			new_material_folder.reset();
			ImGui::CloseCurrentPopup();
		}
		ImGui::EndDisabled();
		ImGui::SameLine();
		if (ImGui::Button("Cancel", ImVec2(POPUP_BUTTON_WIDTH, POPUP_BUTTON_HEIGHT)) || Gui_Widgets::is_dialog_cancelled())
			ImGui::CloseCurrentPopup();

		ImGui::EndPopup();
	}
}

void GUI::draw_load_material_texture_dialog()
{
	// set the size and position of the file dialog (centered on the display)
	const ImGuiIO& io = ImGui::GetIO();
	ImGui::SetNextWindowSize(ImVec2(FILE_DIALOG_POPUP_WIDTH, FILE_DIALOG_POPUP_HEIGHT), ImGuiCond_Appearing);
	ImGui::SetNextWindowPos(
		ImVec2(io.DisplaySize.x * 0.5f - FILE_DIALOG_POPUP_WIDTH * 0.5f, io.DisplaySize.y * 0.5f - FILE_DIALOG_POPUP_HEIGHT * 0.5f),
		ImGuiCond_Appearing);

	if (ImGuiFileDialog::Instance()->Display("ChooseMaterialTextureDlgKey"))
	{
		if (ImGuiFileDialog::Instance()->IsOk() && texture_dialog_material)
		{ // load the chosen image file as the texture of the slot
			std::string file_path = ImGuiFileDialog::Instance()->GetFilePathName();
			std::replace(file_path.begin(), file_path.end(), '\\', '/');
			const std::filesystem::path path{ file_path };
			auto                        texture = std::make_shared<Texture>(path.filename().string(), file_path, Texture_Type::UNDEFINED);
			if (texture->get_texture_id() != 0)
			{
				texture_dialog_material->set_texture(texture_dialog_slot, texture);
				unsaved_materials.insert(texture_dialog_material.get());
				set_material_editor_status("Loaded " + path.filename().string() + " as the " + texture_dialog_slot, false);
			}
			else
				set_material_editor_status("Failed to load the texture " + file_path, true);
		}
		texture_dialog_material.reset();
		ImGuiFileDialog::Instance()->Close();
	}
}

void GUI::draw_material_parameter_controls(Material& material)
{
	ImGui::PushFont(bold_font);
	ImGui::Text("PARAMETERS");
	ImGui::PopFont();

	// the parameters of the shader (with their default values), and those of the material, which may include parameters that
	// the shader does not use (e.g., after changing the shader's code)
	const Material_Parameters shader_parameters =
		material.get_shader() ? Material::get_shader_parameters(*material.get_shader()) : Material_Parameters{};
	Material_Parameters all_parameters = material.get_parameters();
	all_parameters.insert(shader_parameters.begin(), shader_parameters.end()); // keeps the values of the material
	if (all_parameters.empty())
		Gui_Widgets::draw_note("The shader has no material parameters.");

	// the check box of a parameter: when it is unchecked, the material blocks the overrides of the parameter by objects
	const auto draw_override_check_box = [this, &material](const std::string& parameter_name) {
		bool is_allowed = material.is_override_allowed(parameter_name);
		if (ImGui::Checkbox("Objects Can Override", &is_allowed))
		{
			material.set_is_override_allowed(parameter_name, is_allowed);
			unsaved_materials.insert(&material);
		}
		Tooltip::show_for_item("When unchecked, objects drawn with this material use its value, not their own");
		ImGui::Spacing(); // it ends the controls of the parameter, apart from the name of the next one
	};

	std::string parameter_to_remove;
	for (auto& [parameter_name, value] : all_parameters)
	{
		ImGui::PushID(parameter_name.c_str());
		const bool is_set  = material.get_parameters().contains(parameter_name);
		const bool is_used = shader_parameters.contains(parameter_name);

		// a parameter that the material does not set uses its default value (the shader's, or else zero), until it is set with
		// the button
		if (!is_set)
		{
			Gui_Widgets::draw_note(String_Utils::to_sentence_case(parameter_name) + " (not set: default)");
			ImGui::SameLine(ImGui::GetContentRegionAvail().x - BUTTON_WIDTH + ImGui::GetCursorPosX());
			if (ImGui::Button("Set", ImVec2{ BUTTON_WIDTH, 0.0f }))
			{
				material.set_parameter(parameter_name, value);
				unsaved_materials.insert(&material);
			}
			draw_override_check_box(parameter_name);
			ImGui::PopID();
			continue;
		}

		// the control of the parameter, by the type of its value
		const std::string label = String_Utils::to_sentence_case(parameter_name);
		ImGui::TextUnformatted(is_used ? label.c_str() : (label + " (not used by the shader)").c_str());
		ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x - BUTTON_WIDTH - ImGui::GetStyle().ItemSpacing.x);
		const bool changed = draw_parameter_value_control(parameter_name, value);
		if (changed)
		{
			material.set_parameter(parameter_name, value);
			unsaved_materials.insert(&material);
		}

		// button to remove the parameter from the material (the shader then uses its default value)
		ImGui::SameLine();
		if (ImGui::Button("Remove", ImVec2{ BUTTON_WIDTH, 0.0f }))
			parameter_to_remove = parameter_name;
		draw_override_check_box(parameter_name);
		ImGui::PopID();
	}

	// the blocked names that are parameters of neither the material nor its shader (e.g., a typing mistake in the
	// descriptor), listed so that they can be allowed again (a copy of the names, since the check boxes change them)
	const std::set<std::string> blocked_names = material.get_blocked_overrides();
	for (const auto& parameter_name : blocked_names)
	{
		if (all_parameters.contains(parameter_name))
			continue;
		ImGui::PushID(parameter_name.c_str());
		Gui_Widgets::draw_note(String_Utils::to_sentence_case(parameter_name) + " (not used by the shader)");
		draw_override_check_box(parameter_name);
		ImGui::PopID();
	}

	if (!parameter_to_remove.empty())
	{
		material.remove_parameter(parameter_to_remove);
		unsaved_materials.insert(&material);
	}
}

void GUI::draw_material_texture_controls(Material& material)
{
	ImGui::PushFont(bold_font);
	ImGui::Text("TEXTURES");
	ImGui::PopFont();

	const auto& slots = material.get_shader() ? material.get_shader()->get_texture_slots() : std::vector<std::string>{};
	if (slots.empty())
		Gui_Widgets::draw_note("The shader has no texture slots.");

	for (const auto& slot : slots)
	{
		ImGui::PushID(slot.c_str());
		const auto        it          = material.get_textures().find(slot);
		const bool        has_texture = it != material.get_textures().end() && it->second;
		const std::string texture_name =
			has_texture ? std::filesystem::path{ it->second->get_texture_path() }.filename().string() : std::string{ "None" };
		ImGui::Text("%s: %s", slot.c_str(), texture_name.c_str());
		if (has_texture)
			Tooltip::show_for_item(it->second->get_texture_path());

		// buttons to load an image file as the texture of the slot, and to clear the slot
		ImGui::SameLine(ImGui::GetContentRegionAvail().x - 2.0f * BUTTON_WIDTH - ImGui::GetStyle().ItemSpacing.x + ImGui::GetCursorPosX());
		if (ImGui::Button("Load", ImVec2{ BUTTON_WIDTH, 0.0f }))
		{
			texture_dialog_material = edited_material;
			texture_dialog_slot     = slot;
			IGFD::FileDialogConfig fileDialogConfig;
			fileDialogConfig.path              = Core::get_instance()->get_assets_dir().string(); // there is no folder of textures yet
			fileDialogConfig.countSelectionMax = 1;
			fileDialogConfig.flags             = ImGuiFileDialogFlags_Modal;
			ImGuiFileDialog::Instance()
				->OpenDialog("ChooseMaterialTextureDlgKey", "Choose Texture Image File", ".png,.jpg,.jpeg,.tga,.bmp", fileDialogConfig);
		}
		ImGui::SameLine();
		ImGui::BeginDisabled(!has_texture);
		if (ImGui::Button("Clear", ImVec2{ BUTTON_WIDTH, 0.0f }))
		{
			material.remove_texture(slot);
			unsaved_materials.insert(&material);
		}
		ImGui::EndDisabled();
		ImGui::PopID();
	}
}

void GUI::draw_material_environment_controls(Material& material)
{
	ImGui::PushFont(bold_font);
	ImGui::Text("ENVIRONMENT MAP");
	ImGui::PopFont();

	// environment map sampled by the shader (used only by shaders that sample u_environment_map)
	static constexpr std::array<const char*, 3> MODE_NAMES{ "None", "Skybox", "Dynamic" };
	int                                         mode_index = static_cast<int>(material.get_environment_mode());
	ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x * 0.5f);
	if (ImGui::Combo("Mode", &mode_index, MODE_NAMES.data(), static_cast<int>(MODE_NAMES.size())))
	{
		material.set_environment(static_cast<Environment_Mode>(mode_index), material.get_environment_resolution());
		unsaved_materials.insert(&material);
	}

	// resolution of the faces of the dynamic cubemaps (powers of two, since a change recreates the cubemaps)
	ImGui::BeginDisabled(material.get_environment_mode() != Environment_Mode::DYNAMIC);
	ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x * 0.5f);
	const std::string resolution_label = std::to_string(material.get_environment_resolution());
	if (ImGui::BeginCombo("Resolution", resolution_label.c_str()))
	{
		for (unsigned int resolution = Material::MIN_ENVIRONMENT_RESOLUTION; resolution <= Material::MAX_ENVIRONMENT_RESOLUTION;
			 resolution *= 2)
		{
			const bool is_selected = resolution == material.get_environment_resolution();
			if (ImGui::Selectable(std::to_string(resolution).c_str(), is_selected) &&
				material.set_environment(material.get_environment_mode(), resolution))
				unsaved_materials.insert(&material);
			if (is_selected)
				ImGui::SetItemDefaultFocus();
		}
		ImGui::EndCombo();
	}
	ImGui::EndDisabled();
}

void GUI::set_material_editor_status(const std::string& status, bool is_error)
{
	material_editor_status          = status;
	material_editor_status_is_error = is_error;

	// the status is on screen only until the next action, so it is also logged (an error is a warning: it is a handled
	// condition, and the smoke tests fail on any error line)
	if (status.empty())
		return;
	if (is_error)
		std::cerr << "[WARNING::GUI::set_material_editor_status] " << status << std::endl;
	else
		std::cout << "[INFO::GUI::set_material_editor_status] " << status << std::endl;
}

bool GUI::draw_color_control(const std::string& label, glm::vec3& color, bool show_label, float color_picker_width)
{
	bool value_changed{ false }; // flag to indicate if the color has changed

	ImGuiIO& io        = ImGui::GetIO();     // get ImGui IO object for font and style settings
	auto     bold_font = io.Fonts->Fonts[0]; // get the bold font from the ImGui IO object

	ImGui::PushID(label.c_str()); // create a unique id for the label to avoid conflicts with other controls

	if (show_label) // if indicated, display the label for the control
		ImGui::Text("%s", label.c_str());

	ImGui::SetNextItemWidth(color_picker_width); // set the width of the color picker
	if (ImGui::ColorEdit3("##color", (float*)&color))
	{                         // if the color picker is used
		value_changed = true; // set the value_changed flag to true
	}

	ImGui::PopID(); // end the unique id scope for the label

	return value_changed; // return whether the color has changed
}

bool GUI::draw_vec3_control(
	const std::string& label,
	glm::vec3&         values,
	bool               scale_controls,
	float              min_input_field_value,
	float              max_input_field_value,
	float              input_field_width,
	float              speed,
	float              reset_value,
	float              reset_button_width,
	float              reset_button_height)
{
	bool value_changed{ false }; // flag to indicate if any value has changed

	ImGui::PushID(label.c_str()); // create a unique id for the label to avoid conflicts with other controls

	ImGui::Text("%s", label.c_str()); // display the label for the control

	// if the controls are for scaling, display a checkbox to enable proportional scaling
	if (scale_controls)
		ImGui::Checkbox("Proportional", &proportional_scaling);

	// store previous values so that we can check if any value has changed
	glm::vec3 previous_values = values;

	// each component is a drag field: a drag changes the value by the speed for each pixel that the mouse moves (Shift faster, Alt
	// slower), and a double click or Ctrl+click types a value, which is kept within the limits
	constexpr std::array<const char*, 3> COMPONENT_NAMES{ "X", "Y", "Z" };
	// the names of the components are indented, unless the fields would have to give up some of their width
	const ImGuiStyle& style{ ImGui::GetStyle() };
	const float line_width{ ImGui::CalcTextSize("  X  ").x + input_field_width + 2.0f * (ImGui::GetFrameHeight() + style.ItemSpacing.x) +
							2.0f * style.ItemSpacing.x + reset_button_width };
	const char* const name_format{ line_width <= ImGui::GetContentRegionAvail().x ? "  %s  " : "%s" };
	for (int component{ 0 }; component < 3; ++component)
	{
		ImGui::PushID(component); // a unique id scope for each component
		ImGui::Text(name_format, COMPONENT_NAMES[component]);
		ImGui::SameLine();
		ImGui::SetNextItemWidth(drag_field_width(input_field_width, reset_button_width));
		if (ImGui::DragFloat(
				"##value",
				&values[component],
				speed,
				min_input_field_value,
				max_input_field_value,
				"%.3f",
				ImGuiSliderFlags_AlwaysClamp))
			value_changed = true;
		ImGui::SameLine();
		if (draw_reset_button(reset_button_width, reset_button_height))
		{                                    // if the Reset button is pressed
			values[component] = reset_value; // reset the component to the reset value
			value_changed     = true;
		}
		ImGui::PopID(); // end the unique id scope for the component
	}

	ImGui::PopID(); // end the unique id scope for the label

	// clamp values to the specified range (a reset value can be outside of it)
	values.x = std::clamp(values.x, min_input_field_value, max_input_field_value);
	values.y = std::clamp(values.y, min_input_field_value, max_input_field_value);
	values.z = std::clamp(values.z, min_input_field_value, max_input_field_value);

	// if proportional scaling is enabled, adjust the other components accordingly
	if (scale_controls && proportional_scaling)
	{
		if (values.x != previous_values.x)
		{
			values.y = values.z = values.x;
			value_changed       = true;
		}
		else if (values.y != previous_values.y)
		{
			values.x = values.z = values.y;
			value_changed       = true;
		}
		else if (values.z != previous_values.z)
		{
			values.x = values.y = values.z;
			value_changed       = true;
		}
	}

	// update the value_changed flag if any of the components have changed
	if (values.x != previous_values.x || values.y != previous_values.y || values.z != previous_values.z)
		value_changed = true;

	return value_changed;
}

bool GUI::draw_float_control(
	const std::string& label,
	float&             value,
	float              min_input_field_value,
	float              max_input_field_value,
	float              input_field_width,
	float              speed,
	float              reset_value,
	float              reset_button_width,
	float              reset_button_height)
{
	bool value_changed{ false }; // flag to indicate if the value has changed

	ImGui::PushID(label.c_str()); // create a unique id for the label to avoid conflicts with other controls

	// a drag field (as in draw_vec3_control): a drag changes the value by the speed for each pixel, and a double click or Ctrl+click
	// types a value, which is kept within the limits. In a window too narrow for the three, the field and the button are below the label
	Gui_Widgets::draw_label(label, MIN_DRAG_FIELD_WIDTH + ImGui::GetStyle().ItemSpacing.x + reset_button_width);
	ImGui::SetNextItemWidth(drag_field_width(input_field_width, reset_button_width));
	if (ImGui::DragFloat("##val", &value, speed, min_input_field_value, max_input_field_value, "%.2f", ImGuiSliderFlags_AlwaysClamp))
		value_changed = true;
	ImGui::SameLine();
	if (draw_reset_button(reset_button_width, reset_button_height))
	{                                // if the Reset button is pressed
		value         = reset_value; // reset the value to the reset value
		value_changed = true;        // set the value_changed flag to true
	}

	// clamp the value to the specified range (a reset value can be outside of it)
	value = std::clamp(value, min_input_field_value, max_input_field_value);

	ImGui::PopID(); // end the unique id scope for the label

	return value_changed;
}

void GUI::draw_remove_node_button(
	Node*                  node,
	std::vector<uint32_t>& nodes_to_remove_ids,
	const std::string&     label,
	float                  button_width,
	float                  button_height)
{
	std::string button_label = "Remove " + label;
	if (ImGui::Button(button_label.c_str(), ImVec2(button_width, button_height)))
	{                                                  // if the button is clicked
		nodes_to_remove_ids.push_back(node->get_id()); // add the node id to the list of nodes to remove

		std::cout << "[INFO::GUI::draw_remove_node_button] Node '" << node->get_name() << "' (id " << node->get_id()
				  << ") marked for removal" << std::endl;
	}
}

/*
 * Frame_Timer.h
 * This file defines the Frame_Timer class, which measures how long each frame takes: in total, in the processor, and in the
 * graphics card, as a whole and for each of its passes (see Frame_Pass). Any application can use the one of its renderer (see
 * Renderer::get_frame_timer), and write the result as a table (see make_csv).
 *
 * It is off until it is started, and while it is off it calls nothing of OpenGL. The times of the graphics card come from timestamps, which
 * the card writes when it has finished everything that was asked of it before. They are read many frames later, once they are there,
 * and those of many frames at once (see READ_INTERVAL), so that the measurement changes the time of a frame as little as possible.
 */

#pragma once

#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include <glad/glad.h> // holds all OpenGL type declarations

// Passes of a frame that are measured, in the order in which they are drawn
enum class Frame_Pass
{
	SHADOW_MAPS = 0,
	ENVIRONMENT_MAPS,  // the captures of the dynamic environment maps
	GBUFFER,           // the G-buffer of deferred shading
	DEFERRED_LIGHTING, // its lighting pass, with the copy of its depth
	FORWARD_OPAQUE,    // the opaque nodes that are drawn forward
	SKYBOX,
	TRANSPARENT_NODES,
	GIZMOS,
	COMPOSITE, // with the outline of the selection
	GUI
};

class Frame_Timer
{
public:
	// Public Constants
	// ----------------
	// number of passes (the values of Frame_Pass go from 0 to this number minus 1)
	static constexpr std::size_t PASS_COUNT{ 10 };
	// number of frames whose timestamps are read at once: even when they are there, asking the driver for them can make the
	// processor wait, so only one frame of this number pays for it
	static constexpr std::size_t READ_INTERVAL{ 128 };

	// Public Types
	// ------------
	// Times of a frame, in milliseconds
	struct Frame_Times
	{
		double total_ms{ 0.0 }; // from the start of the frame to its end, with the swap of the buffers
		double cpu_ms{ 0.0 };   // what the processor takes to prepare the frame, without the swap, which can wait for the card
		// from the start of the first pass to the end of the last command of the frame in the graphics card (nothing if the driver
		// has no timestamps). When the card is faster than the processor, it includes the time in which the card waits for more work
		std::optional<double> gpu_ms;
		// the part of each pass (indexed by Frame_Pass), or nothing for a pass that the frame does not have. The card can start a pass
		// before it ends the one before, so the division among passes is approximate
		std::array<std::optional<double>, PASS_COUNT> gpu_pass_ms{};
	};

	// Constructors
	// ------------
	Frame_Timer()                   = default;
	Frame_Timer(const Frame_Timer&) = delete; // copy constructor (a timer owns its OpenGL queries)

	// Operator overloads
	// ------------------
	Frame_Timer& operator=(const Frame_Timer&) = delete; // copy assignment operator

	// Public Static Methods
	// ---------------------
	// Returns the name of a pass, as the table of make_csv writes it (e.g., "shadow_maps"), or "unknown" for a value that is not one
	static const char* get_pass_name(Frame_Pass pass);
	// Returns the milliseconds between two timestamps, in nanoseconds, of a counter of the given number of bits, which starts again
	// from 0 after its largest value (at most once between the two)
	static double get_elapsed_ms(std::uint64_t start, std::uint64_t end, GLint counter_bits);
	// Returns the value below which the given fraction of the values is (0.5 for the median, 0.95 for the 95th percentile),
	// interpolated between the two nearest ones, or 0 without values. The fraction is kept between 0 and 1
	static double get_percentile(std::vector<double> values, double fraction);
	// Returns a table of the frames as comma-separated values: a line "# name: value" for each detail (e.g., the scene and the
	// graphics card), a line with the names of the columns, and a line for each frame, counted from 1, with its times in
	// milliseconds and an empty value for what it does not have. The numbers have a decimal point in any language of the system
	static std::string make_csv(std::span<const Frame_Times> frames, std::span<const std::pair<std::string, std::string>> details = {});

	// Public Methods
	// --------------
	// Starts to measure from the next frame on, and forgets the frames that it had. The frames of the first seconds, counted from that
	// frame, are measured but not kept: a graphics card that was idle takes some time to reach its speed. The OpenGL context must
	// be current, as for the other methods that do not say otherwise
	void start(double warm_up_seconds = 0.0);
	// Waits for the times of the frames that the graphics card has not finished yet, and stops. A frame that has not ended is left out
	void stop();
	// Releases the OpenGL queries, if there are any, and stops without waiting. The frames that it has are kept
	void deallocate_resources();

	// Marks of a frame, in this order. Core::run marks the frames and the GUI, and the renderer its other passes. They do nothing
	// while the timer is off (then they need no OpenGL context)
	void begin_frame();
	// A pass that is drawn twice in a frame has the times of the second one
	void begin_pass(Frame_Pass pass);
	// has_pass: whether there was something to draw, so that the frame has the pass
	void end_pass(Frame_Pass pass, bool has_pass = true);
	// The frame is prepared, before the swap of the buffers
	void end_frame_work();
	void end_frame();

	// Getters
	bool get_is_running() const { return is_running; }
	// Whether the current frame, or the last one between two frames, is one of the warm-up
	bool get_is_warming_up() const { return is_running && is_warming_up; }
	// The frames that were measured after the warm-up, from the first to the last. While the timer runs, the last ones are missing,
	// until they are read (see READ_INTERVAL and stop)
	const std::vector<Frame_Times>& get_frames() const { return frames; }

private:
	// Private Types
	// -------------
	using Clock = std::chrono::steady_clock;

	// A frame whose times are not complete: its queries (the start and the end of each pass, and the end of the frame)
	struct Timed_Frame
	{
		static constexpr std::size_t QUERY_COUNT{ 2 * PASS_COUNT + 1 };
		static constexpr std::size_t END_QUERY{ 2 * PASS_COUNT };

		std::array<GLuint, QUERY_COUNT> queries{};
		std::array<bool, PASS_COUNT>    has_pass{};
		std::optional<std::size_t>      first_query; // the start of the first pass that was marked
		bool                            is_prepared{ false };
		bool                            is_in_warm_up{ false };
		Frame_Times                     times{};
	};

	// Private Attributes
	// ------------------
	bool                             is_running{ false };
	bool                             is_warming_up{ false };
	double                           warm_up_seconds{ 0.0 };
	GLint                            counter_bits{ 0 }; // of the timestamps of the driver (0 if it has none)
	std::optional<Clock::time_point> first_frame_start;
	Clock::time_point                frame_start{};
	Clock::time_point                work_start{};
	std::optional<Timed_Frame>       current_frame;   // the frame that has begun and has not ended
	std::deque<Timed_Frame>          pending_frames;  // the frames that the graphics card may not have finished, the oldest first
	std::vector<Timed_Frame>         reusable_frames; // finished frames, whose queries are used again
	std::vector<Frame_Times>         frames;          // see get_frames

	// Private Static Methods
	// ----------------------
	// Returns the milliseconds from a point in time until now
	static double get_ms_since(Clock::time_point start);

	// Private Methods
	// ---------------
	// Asks the graphics card for a timestamp, in a query of the current frame
	void mark(std::size_t query);
	// Takes the times of the pending frames that the graphics card has finished, in order, or of all of them, waiting for it
	void collect_finished_frames(bool is_waiting);
};

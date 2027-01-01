/*
 * Frame_Timer.cpp
 * This file implements the Frame_Timer class, which measures how long each frame takes in the processor and in the graphics card.
 */

#include "Frame_Timer.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <iostream>
#include <system_error>

namespace
{
	// Adds a number to a text with four decimals (a tenth of a microsecond, for milliseconds), always with a decimal point
	void append_number(std::string& text, double value)
	{
		char       buffer[64];
		const auto written = std::to_chars(buffer, buffer + sizeof(buffer), value, std::chars_format::fixed, 4);
		if (written.ec == std::errc{})
			text.append(buffer, written.ptr);
	}
}

// Public Static Methods
// ---------------------
const char* Frame_Timer::get_pass_name(Frame_Pass pass)
{
	switch (pass)
	{
		case Frame_Pass::SHADOW_MAPS: return "shadow_maps";
		case Frame_Pass::ENVIRONMENT_MAPS: return "environment_maps";
		case Frame_Pass::GBUFFER: return "gbuffer";
		case Frame_Pass::DEFERRED_LIGHTING: return "deferred_lighting";
		case Frame_Pass::FORWARD_OPAQUE: return "forward_opaque";
		case Frame_Pass::SKYBOX: return "skybox";
		case Frame_Pass::TRANSPARENT_NODES: return "transparent";
		case Frame_Pass::GIZMOS: return "gizmos";
		case Frame_Pass::COMPOSITE: return "composite";
		case Frame_Pass::GUI: return "gui";
		default: return "unknown";
	}
}

double Frame_Timer::get_elapsed_ms(std::uint64_t start, std::uint64_t end, GLint counter_bits)
{
	// the difference of two unsigned numbers is right also when the counter has started again, once the bits that it does not have
	// are left out
	const std::uint64_t mask = counter_bits >= 64 ? ~std::uint64_t{ 0 } : (std::uint64_t{ 1 } << std::max(0, counter_bits)) - 1;
	return static_cast<double>((end - start) & mask) / 1.0e6;
}

double Frame_Timer::get_percentile(std::vector<double> values, double fraction)
{
	if (values.empty())
		return 0.0;
	std::sort(values.begin(), values.end());

	const double      position = std::clamp(fraction, 0.0, 1.0) * static_cast<double>(values.size() - 1);
	const std::size_t lower    = static_cast<std::size_t>(position);
	const std::size_t upper    = std::min(lower + 1, values.size() - 1);
	return std::lerp(values[lower], values[upper], position - static_cast<double>(lower));
}

std::string Frame_Timer::make_csv(std::span<const Frame_Times> frames, std::span<const std::pair<std::string, std::string>> details)
{
	std::string text;
	for (const auto& [name, value] : details) text += "# " + name + ": " + value + "\n";

	text += "frame,total_ms,cpu_ms,gpu_ms";
	for (std::size_t pass{ 0 }; pass < PASS_COUNT; ++pass)
		text += std::string{ ",gpu_" } + get_pass_name(static_cast<Frame_Pass>(pass)) + "_ms";
	text += "\n";

	const auto append_optional = [&text](const std::optional<double>& value) {
		text += ",";
		if (value)
			append_number(text, *value);
	};
	for (std::size_t i{ 0 }; i < frames.size(); ++i)
	{
		const Frame_Times& times = frames[i];
		text += std::to_string(i + 1);
		append_optional(times.total_ms);
		append_optional(times.cpu_ms);
		append_optional(times.gpu_ms);
		for (const auto& pass_ms : times.gpu_pass_ms) append_optional(pass_ms);
		text += "\n";
	}
	return text;
}

// Public Methods
// --------------
void Frame_Timer::start(double warm_up_seconds)
{
	deallocate_resources();
	frames.clear();
	first_frame_start.reset();

	// a driver can have no timestamps, and then it says that their counter has 0 bits
	counter_bits = 0;
	glGetQueryiv(GL_TIMESTAMP, GL_QUERY_COUNTER_BITS, &counter_bits);
	if (counter_bits == 0)
		std::cerr << "[WARNING::FRAME_TIMER::start] The OpenGL driver has no timestamps, so the times of the graphics card are not measured"
				  << std::endl;

	this->warm_up_seconds = std::max(0.0, warm_up_seconds);
	is_warming_up         = this->warm_up_seconds > 0.0;
	is_running            = true;
	std::cout << "[INFO::FRAME_TIMER::start] Measuring the time of the frames, after a warm-up of " << this->warm_up_seconds << " s"
			  << std::endl;
}

void Frame_Timer::stop()
{
	if (!is_running)
		return;
	collect_finished_frames(true);
	deallocate_resources();
}

void Frame_Timer::deallocate_resources()
{
	const auto delete_queries = [](Timed_Frame& frame) {
		if (frame.queries.front())
			glDeleteQueries(static_cast<GLsizei>(frame.queries.size()), frame.queries.data());
	};
	if (current_frame)
		delete_queries(*current_frame);
	for (auto& frame : pending_frames) delete_queries(frame);
	for (auto& frame : reusable_frames) delete_queries(frame);
	current_frame.reset();
	pending_frames.clear();
	reusable_frames.clear();
	is_running = false;
}

void Frame_Timer::begin_frame()
{
	if (!is_running)
		return;

	// reading the times of the earlier frames is part of the total of this one, but not of the work of the processor
	frame_start = Clock::now();
	if (pending_frames.size() >= READ_INTERVAL)
		collect_finished_frames(false);
	if (!first_frame_start)
		first_frame_start = frame_start;
	is_warming_up = std::chrono::duration<double>(frame_start - *first_frame_start).count() < warm_up_seconds;

	// the queries of a finished frame, or new ones when the graphics card has not finished any, so that nothing waits for it. A frame
	// that began and did not end is left out
	if (!current_frame)
	{
		if (reusable_frames.empty())
		{
			current_frame = Timed_Frame{};
			if (counter_bits > 0)
				glGenQueries(static_cast<GLsizei>(current_frame->queries.size()), current_frame->queries.data());
		}
		else
		{
			current_frame = reusable_frames.back();
			reusable_frames.pop_back();
		}
	}
	current_frame->has_pass.fill(false);
	current_frame->first_query.reset();
	current_frame->is_prepared   = false;
	current_frame->is_in_warm_up = is_warming_up;
	current_frame->times         = Frame_Times{};

	work_start = Clock::now();
}

void Frame_Timer::begin_pass(Frame_Pass pass)
{
	if (!current_frame)
		return;
	const std::size_t query = 2 * static_cast<std::size_t>(pass);
	if (!current_frame->first_query)
		current_frame->first_query = query;
	mark(query);
}

void Frame_Timer::end_pass(Frame_Pass pass, bool has_pass)
{
	if (!current_frame)
		return;
	const std::size_t index = static_cast<std::size_t>(pass);
	mark(2 * index + 1);
	current_frame->has_pass[index] = has_pass;
}

void Frame_Timer::end_frame_work()
{
	if (!current_frame)
		return;
	current_frame->times.cpu_ms = get_ms_since(work_start);
	mark(Timed_Frame::END_QUERY);
	current_frame->is_prepared = true;
}

void Frame_Timer::end_frame()
{
	if (!current_frame || !current_frame->is_prepared)
		return;
	current_frame->times.total_ms = get_ms_since(frame_start);
	pending_frames.push_back(*current_frame);
	current_frame.reset();
}

// Private Static Methods
// ----------------------
double Frame_Timer::get_ms_since(Clock::time_point start)
{
	return std::chrono::duration<double, std::milli>(Clock::now() - start).count();
}

// Private Methods
// ---------------
void Frame_Timer::mark(std::size_t query)
{
	if (counter_bits > 0)
		glQueryCounter(current_frame->queries[query], GL_TIMESTAMP);
}

void Frame_Timer::collect_finished_frames(bool is_waiting)
{
	while (!pending_frames.empty())
	{
		Timed_Frame& frame = pending_frames.front();
		if (counter_bits > 0)
		{
			// the end of the frame is its last timestamp, so the others are there when it is
			GLint is_available{ GL_FALSE };
			if (!is_waiting)
				glGetQueryObjectiv(frame.queries[Timed_Frame::END_QUERY], GL_QUERY_RESULT_AVAILABLE, &is_available);
			if (!is_waiting && !is_available)
				return;

			const auto read = [&frame](std::size_t query) {
				GLuint64 timestamp{ 0 };
				glGetQueryObjectui64v(frame.queries[query], GL_QUERY_RESULT, &timestamp);
				return static_cast<std::uint64_t>(timestamp);
			};
			if (frame.first_query)
				frame.times.gpu_ms = get_elapsed_ms(read(*frame.first_query), read(Timed_Frame::END_QUERY), counter_bits);
			for (std::size_t pass{ 0 }; pass < PASS_COUNT; ++pass)
				if (frame.has_pass[pass])
					frame.times.gpu_pass_ms[pass] = get_elapsed_ms(read(2 * pass), read(2 * pass + 1), counter_bits);
		}

		if (!frame.is_in_warm_up)
			frames.push_back(frame.times);
		reusable_frames.push_back(frame);
		pending_frames.pop_front();
	}
}

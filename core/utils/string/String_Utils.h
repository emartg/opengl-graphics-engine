/*
 * String_Utils.h
 * This file defines the String_Utils class, which provides static utility methods
 * whose functionality revolves around string manipulation and formatting.
 */

#pragma once

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

// Forward declaration of classes to avoid cyclic includes and allow virtual interfaces and pointers
class Node;

class String_Utils
{
public:
	// Public Static Methods
	// ---------------------
	// Converts the input string to uppercase and returns the result
	static std::string to_uppercase(const std::string& input_string);

	// Converts the input string to uppercase in-place and returns the result
	static std::string to_uppercase_from_copy(std::string input_string);

	// Converts the input string to lowercase and returns the result
	static std::string to_lowercase(const std::string& input_string);

	// Converts the input string to lowercase in-place and returns the result
	static std::string to_lowercase_from_copy(std::string input_string);

	// Returns the file extension (including the dot) from the given filename
	static std::string get_file_extension(const std::string& filename);

	// Returns the filename with extension from the given filepath
	static std::string get_filename_with_extension(const std::string& filepath);

	// Returns the filename without extension from the given filepath
	static std::string get_filename_without_extension(const std::string& filepath);

	// Returns the filename without extension or path from the given filepath
	static std::string get_filename_without_extension_or_path(const std::string& filepath);

	// Returns the directory path from the given filepath
	static std::string get_directory_path(const std::string& filepath);

	// Builds "{id: N} <existing name>" and returns it
	static std::string generate_id_prefixed_name(Node& node);

	// Convenience overload for shared_ptr usage
	static std::string generate_id_prefixed_name(const std::shared_ptr<Node>& node);

	// Converts a filename to a clean display name:
	// - Removes extension
	// - Replaces underscores with spaces
	// - Capitalizes the first letter of each word (title case)
	static std::string to_clean_display_name(const std::string& filename);

	// Converts a name of the code (e.g., a material parameter such as "double_sided") to a label in sentence case:
	// underscores become spaces and the first letter is capitalized ("Double sided"). The rest keeps its case
	static std::string to_sentence_case(const std::string& name);

	// Returns true if the text is a valid GLSL identifier that a program can declare (e.g., the name of a member
	// of a uniform struct): a letter or underscore followed by letters, digits, or underscores, which does not
	// start with the reserved "gl_" prefix nor contain two consecutive underscores (also reserved)
	static bool is_glsl_identifier(const std::string& text);

	// Splits a text (UTF-8) into at most max_lines lines of at most max_characters characters each, to show a long name in a
	// narrow space. A line ends after a space, an underscore, a hyphen, or a slash, or before a dot, when that does not leave
	// less than half of it empty, and inside a word otherwise; a space at the end of a line is left out. When the text does
	// not fit, the last line ends with "..." (counted in its characters). A character is never cut into its bytes. Returns
	// no line for an empty text, or when max_characters or max_lines is 0
	static std::vector<std::string> split_into_lines(const std::string& text, std::size_t max_characters, std::size_t max_lines);
};

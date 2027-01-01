## CMakeLists.txt for the App executable, that uses the Core and Platform libraries
## to create a simple OpenGL application

# Collect source files from the app directory
set(SOURCES_DIR ${CMAKE_CURRENT_SOURCE_DIR})
file(GLOB_RECURSE SOURCES CONFIGURE_DEPENDS ${SOURCES_DIR}/*.cpp)

# Output each file in the list of sources for the App executable (debugging purposes)
message(STATUS "[APP] Source files:")
foreach(SOURCE ${SOURCES})
	message(STATUS "[APP] Source file: ${SOURCE}")
endforeach()

# Create the App executable
add_executable(App ${SOURCES})

# Include directories for the App executable
target_include_directories(App PRIVATE
	${CMAKE_CURRENT_SOURCE_DIR}
)

# Link libraries to the App executable
# (the Platform library provides the Core library, GLFW, and ImGui)
target_link_libraries(App PRIVATE Engine::Platform)
target_compile_features(App PRIVATE cxx_std_23)

# What a measurement of the frames (the --measure option) says of the program that made it
target_compile_definitions(App PRIVATE
	APP_ENGINE_VERSION="${PROJECT_VERSION}"
	APP_BUILD_TYPE="$<CONFIG>"
	APP_COMPILER="${CMAKE_CXX_COMPILER_ID} ${CMAKE_CXX_COMPILER_VERSION}"
)

# Paths with any letter on Windows (with the call of main to std::setlocale)
engine_use_utf8_code_page(App)

# Stage the runtime dependencies (DLLs) beside the executable for local runs (MinGW only, see the function).
# Resources and assets are not copied: the Core locates them at runtime (beside the executable, in the
# installation layout, in the working directory, or in the Engine's source tree for development builds).
engine_stage_runtime_dependencies(App)

# Install the runtime dependencies (DLLs) staged beside the executable, by vcpkg (MSVC) or by
# engine_stage_runtime_dependencies (MinGW), beside the installed executable too (Windows only)
if(WIN32)
	install(DIRECTORY "$<TARGET_FILE_DIR:App>/"
		DESTINATION ${CMAKE_INSTALL_BINDIR}
		COMPONENT App
		FILES_MATCHING PATTERN "*.dll"
	)
endif()

# Install the MSVC runtime libraries beside the executable too, so that the installed App runs on
# computers without the Visual C++ Redistributable (e.g., the package attached to the releases)
if(MSVC)
	set(CMAKE_INSTALL_SYSTEM_RUNTIME_DESTINATION ${CMAKE_INSTALL_BINDIR})
	set(CMAKE_INSTALL_SYSTEM_RUNTIME_COMPONENT App)
	include(InstallRequiredSystemLibraries)
endif()

# Smoke tests: render a fixed number of frames of a scene and exit (the example scene, and a few frames of each
# other scene; the stress scene with each surface and with many lights, and with few objects to keep them fast).
# They fail if the App exits with an error code or prints an error message, and they require a display
# with OpenGL 4.5 support (e.g., a virtual X server with Mesa's llvmpipe software renderer on Linux).
# The names of the scenes must match the registry of scenes (see scenes/Scenes.cpp)
if(ENGINE_BUILD_TESTS)
	add_test(NAME App_Smoke_Test COMMAND App --frames 120)
	add_test(NAME App_Scene_workshop_Smoke_Test COMMAND App --scene workshop --frames 10)
	set(_app_smoke_tests App_Smoke_Test App_Scene_workshop_Smoke_Test)
	set(_app_stress_arguments --scene stress --objects 10 --seed 1 --frames 10)
	foreach(_surface opaque transparent mirror)
		add_test(NAME App_Scene_stress_${_surface}_Smoke_Test COMMAND App ${_app_stress_arguments} --surface ${_surface})
		list(APPEND _app_smoke_tests App_Scene_stress_${_surface}_Smoke_Test)
	endforeach()
	add_test(NAME App_Scene_stress_lights_Smoke_Test COMMAND App ${_app_stress_arguments} --lights 64)
	list(APPEND _app_smoke_tests App_Scene_stress_lights_Smoke_Test)
	# the options that choose how a frame is drawn, all of them with another value than the default
	add_test(NAME App_Render_Options_Smoke_Test
		COMMAND App --render-path forward --shadows off --window-size 800x600 --no-gui --frames 10)
	list(APPEND _app_smoke_tests App_Render_Options_Smoke_Test)
	# the measurement of the frames, with a warm-up (the App fails if it does not measure every frame)
	add_test(NAME App_Measure_Smoke_Test
		COMMAND App ${_app_stress_arguments} --no-gui --warm-up 1 --measure ${CMAKE_CURRENT_BINARY_DIR}/measure_smoke_test.csv)
	list(APPEND _app_smoke_tests App_Measure_Smoke_Test)
	set_tests_properties(${_app_smoke_tests} PROPERTIES
		FAIL_REGULAR_EXPRESSION "\\[ERROR"
		TIMEOUT 300
		LABELS smoke
	)

	# the assets directory can be chosen on the command line (here, the engine's own), and it must exist
	add_test(NAME App_Assets_Dir_Smoke_Test COMMAND App --assets-dir ${ENGINE_ROOT_DIR}/assets --frames 10)
	set_tests_properties(App_Assets_Dir_Smoke_Test PROPERTIES
		FAIL_REGULAR_EXPRESSION "\\[ERROR"
		TIMEOUT 300
		LABELS smoke
	)
	add_test(NAME App_Missing_Assets_Dir_Test COMMAND App --assets-dir ${CMAKE_BINARY_DIR}/missing_assets_directory)
	set_tests_properties(App_Missing_Assets_Dir_Test PROPERTIES WILL_FAIL TRUE LABELS smoke)

	# the names of the folders and the files can have the letters of any language: the assets that the example scene needs,
	# in a folder with accents, Greek, and Japanese letters, and with a file whose name has them too
	set(_app_any_letter "café_Ελλάδα_日本語")
	set(_app_any_letter_dir "${CMAKE_CURRENT_BINARY_DIR}/${_app_any_letter}")
	file(COPY ${ENGINE_ROOT_DIR}/assets/materials DESTINATION ${_app_any_letter_dir})
	file(COPY ${ENGINE_ROOT_DIR}/assets/skyboxes/faces/sample/day_sky DESTINATION ${_app_any_letter_dir}/skyboxes/faces/sample)
	configure_file(${ENGINE_ROOT_DIR}/assets/shapes/cube.shape.json ${_app_any_letter_dir}/shapes/${_app_any_letter}.shape.json COPYONLY)
	add_test(NAME App_Any_Letter_Smoke_Test COMMAND App --assets-dir ${_app_any_letter_dir} --frames 10)
	set_tests_properties(App_Any_Letter_Smoke_Test PROPERTIES
		FAIL_REGULAR_EXPRESSION "\\[ERROR"
		TIMEOUT 300
		LABELS smoke
	)

	# an unknown scene must be rejected (with an error code) before the window is created, so no display is needed
	add_test(NAME App_Unknown_Scene_Test COMMAND App --scene unknown-scene)
	set_tests_properties(App_Unknown_Scene_Test PROPERTIES WILL_FAIL TRUE LABELS smoke)
	# and so must an unknown surface of the objects of the stress scene
	add_test(NAME App_Unknown_Surface_Test COMMAND App --scene stress --surface unknown-surface)
	set_tests_properties(App_Unknown_Surface_Test PROPERTIES WILL_FAIL TRUE LABELS smoke)
	# and a size of the window without a height
	add_test(NAME App_Wrong_Window_Size_Test COMMAND App --window-size 800)
	set_tests_properties(App_Wrong_Window_Size_Test PROPERTIES WILL_FAIL TRUE LABELS smoke)
	# and a measurement without the number of frames
	add_test(NAME App_Measure_Without_Frames_Test COMMAND App --measure ${CMAKE_CURRENT_BINARY_DIR}/measure_without_frames.csv)
	set_tests_properties(App_Measure_Without_Frames_Test PROPERTIES WILL_FAIL TRUE LABELS smoke)
endif()

# Install the App, the resources, and the assets in the App component, so that they can be installed without the
# Core and Platform libraries (e.g., cmake --install <build dir> --component App)
install(TARGETS App RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR} COMPONENT App)
install(DIRECTORY ${ENGINE_ROOT_DIR}/resources/ DESTINATION ${CMAKE_INSTALL_DATADIR}/EngineProject/resources COMPONENT App)
install(DIRECTORY ${ENGINE_ROOT_DIR}/assets/ DESTINATION ${CMAKE_INSTALL_DATADIR}/EngineProject/assets COMPONENT App)

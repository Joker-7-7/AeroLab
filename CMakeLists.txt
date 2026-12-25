cmake_minimum_required(VERSION 3.24)
if(POLICY CMP0207)
    cmake_policy(SET CMP0207 NEW)
endif()
project(AeroLab VERSION 0.4.0 LANGUAGES CXX)
set(example_models examples/Nozzle.stl examples/Manta.stl)
foreach(model IN LISTS example_models)
    configure_file("${model}" "${model}" COPYONLY)
endforeach()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
if(MSVC)
    add_compile_options(/utf-8 /permissive- /Zc:__cplusplus /MP)
endif()

list(PREPEND CMAKE_PREFIX_PATH "$ENV{QT6DIR}" "$ENV{VTK_DIR}" "$ENV{GTest_DIR}")
option(BUILD_GUI "Build the Qt Quick interactive viewer" ON)
if(BUILD_GUI)
    find_package(Qt6 6.5 REQUIRED COMPONENTS Quick QuickControls2 LinguistTools)
    set(viewer_modules GUISupportQtQuick InteractionStyle RenderingOpenGL2)
endif()
find_package(VTK 9.3 REQUIRED COMPONENTS
    CommonCore CommonDataModel FiltersCore FiltersSources IOGeometry ImagingStencil
    ${viewer_modules})
find_package(OpenMP QUIET COMPONENTS CXX)

add_library(FlowCore
    src/AngleStudy.hpp src/AngleStudy.cpp src/Comparison.hpp src/Comparison.cpp
    src/Flow.hpp src/GridStudy.hpp src/GridStudy.cpp src/Lattice.hpp src/Geometry.cpp src/Solver.cpp
    src/Refinement.cpp src/Refinement.hpp
    src/Streamlines.cpp src/Slice.hpp src/Slice.cpp src/Validation.hpp src/Validation.cpp)
target_include_directories(FlowCore PUBLIC src)
target_link_libraries(FlowCore PRIVATE VTK::CommonCore VTK::CommonDataModel
    VTK::FiltersCore VTK::FiltersSources VTK::IOGeometry VTK::ImagingStencil)
if(OpenMP_CXX_FOUND)
    target_link_libraries(FlowCore PRIVATE OpenMP::OpenMP_CXX)
endif()

add_executable(FlowValidation src/Validate.cpp)
target_link_libraries(FlowValidation PRIVATE FlowCore)

# Optional CSV diagnostics. FlowTests covers the stability regressions in the default build.
add_executable(FlowStability EXCLUDE_FROM_ALL tests/Stability.cpp)
target_link_libraries(FlowStability PRIVATE FlowCore)

if(BUILD_GUI)
    add_library(FlowUi STATIC src/FlowView.hpp src/FlowView.cpp src/Scene.hpp src/Scene.cpp)
    set_target_properties(FlowUi PROPERTIES AUTOMOC ON)
    target_link_libraries(FlowUi PUBLIC FlowCore Qt6::Quick Qt6::QuickControls2
        VTK::GUISupportQtQuick VTK::InteractionStyle VTK::RenderingOpenGL2
        PRIVATE VTK::FiltersSources)
    vtk_module_autoinit(TARGETS FlowUi MODULES ${VTK_LIBRARIES})

    qt_add_executable(AeroLab WIN32 MACOSX_BUNDLE src/Main.cpp)
    target_link_libraries(AeroLab PRIVATE FlowUi)
    vtk_module_autoinit(TARGETS AeroLab MODULES ${VTK_LIBRARIES})

    set(qml_files qml/Main.qml qml/Parameter.qml qml/ShapeButton.qml qml/Metric.qml qml/FlowError.qml
        qml/ForceChart.qml qml/GridReport.qml qml/AngleReport.qml qml/ComparisonReport.qml qml/ValidationTable.qml)
    qt_add_translations(FlowUi
        TS_FILES qml/translations/qml_ru.ts
        SOURCES ${qml_files}
        RESOURCE_PREFIX "/qml/i18n"
        LUPDATE_OPTIONS -locations none -source-language en)
    qt_add_resources(AeroLab "interface" PREFIX "/" FILES ${qml_files})

    if(WIN32)
        if(MSVC)
            set(CMAKE_INSTALL_SYSTEM_RUNTIME_DESTINATION .)
            set(CMAKE_INSTALL_OPENMP_LIBRARIES ${OpenMP_CXX_FOUND})
            include(InstallRequiredSystemLibraries)
        endif()
        install(TARGETS AeroLab RUNTIME_DEPENDENCY_SET desktop_dlls RUNTIME DESTINATION .)
        install(RUNTIME_DEPENDENCY_SET desktop_dlls
            DIRECTORIES "$<TARGET_FILE_DIR:VTK::CommonCore>" "$<TARGET_FILE_DIR:Qt6::Core>"
            PRE_EXCLUDE_REGEXES "^api-ms-" "^ext-ms-"
            POST_EXCLUDE_REGEXES ".*[Ss]ystem32/.*"
            RUNTIME DESTINATION .)
        install(CODE "
            execute_process(COMMAND \"$<TARGET_FILE:Qt6::windeployqt>\"
                --qmldir \"${CMAKE_CURRENT_SOURCE_DIR}/qml\" --no-translations --no-compiler-runtime --verbose 0
                \"\${CMAKE_INSTALL_PREFIX}/$<TARGET_FILE_NAME:AeroLab>\"
                COMMAND_ERROR_IS_FATAL ANY)")
        install(FILES ${example_models} DESTINATION examples)
    elseif(APPLE)
        # macdeployqt resolves @rpath dependencies from the installed executable.
        # CMake omits in-tree prefixes like the CI build of VTK from automatic install paths.
        set_target_properties(AeroLab PROPERTIES
            MACOSX_BUNDLE_GUI_IDENTIFIER io.github.joker-7-7.AeroLab
            MACOSX_BUNDLE_BUNDLE_VERSION ${PROJECT_VERSION}
            MACOSX_BUNDLE_SHORT_VERSION_STRING ${PROJECT_VERSION}
            INSTALL_RPATH "@executable_path/../Frameworks;$<TARGET_FILE_DIR:VTK::CommonCore>")
        install(TARGETS AeroLab BUNDLE DESTINATION .)
        install(FILES ${example_models} DESTINATION AeroLab.app/Contents/Resources/examples)
        install(CODE "
            execute_process(COMMAND \"$<TARGET_FILE:Qt6::macdeployqt>\"
                \"\${CMAKE_INSTALL_PREFIX}/AeroLab.app\" \"-qmldir=${CMAKE_CURRENT_SOURCE_DIR}/qml\"
                -always-overwrite
                COMMAND_ERROR_IS_FATAL ANY)")
    endif()
endif()

include(CTest)
if(BUILD_TESTING)
    set(GTEST_SOURCE_DIR "" CACHE PATH "Optional local GoogleTest source tree")
    if(GTEST_SOURCE_DIR)
        set(gtest_force_shared_crt ON CACHE BOOL "" FORCE)
        set(BUILD_GMOCK OFF CACHE BOOL "" FORCE)
        set(INSTALL_GTEST OFF CACHE BOOL "" FORCE)
        add_subdirectory("${GTEST_SOURCE_DIR}" googletest EXCLUDE_FROM_ALL)
    else()
        find_package(GTest CONFIG REQUIRED)
    endif()
    include(GoogleTest)
    add_executable(FlowTests tests/FlowTests.cpp)
    target_link_libraries(FlowTests PRIVATE FlowCore GTest::gtest_main)
    gtest_discover_tests(FlowTests DISCOVERY_MODE PRE_TEST)
    if(BUILD_GUI)
        find_package(Qt6 REQUIRED COMPONENTS Test)
        add_executable(ViewerTests tests/ViewerTests.cpp)
        target_link_libraries(ViewerTests PRIVATE FlowUi GTest::gtest Qt6::Test)
        qt_add_resources(ViewerTests "viewer_test_ui" PREFIX "/" FILES ${qml_files})
        vtk_module_autoinit(TARGETS ViewerTests MODULES ${VTK_LIBRARIES})
        foreach(test IN ITEMS Viewer.OpenGL Viewer.Window Viewer.Language Viewer.GridStudy Viewer.AngleStudy
                Viewer.Comparison Viewer.Validation Viewer.FlowSlice Scene.ForceVectors)
            add_test(NAME ${test} COMMAND ViewerTests --gtest_filter=${test})
            set_tests_properties(${test} PROPERTIES LABELS "gui" TIMEOUT 90)
        endforeach()
        # Includes the full Fine simulation, which can run without OpenMP.
        set_tests_properties(Viewer.GridStudy PROPERTIES TIMEOUT 600)
        set_tests_properties(Viewer.AngleStudy PROPERTIES TIMEOUT 180)
        set_tests_properties(Viewer.Comparison PROPERTIES TIMEOUT 240)
        set_tests_properties(Viewer.Validation PROPERTIES TIMEOUT 300)
        if(NOT OpenMP_CXX_FOUND)
            # Viewer.Window runs several simulations including the refined STL grid.
            set_tests_properties(Viewer.Window PROPERTIES TIMEOUT 180)
        endif()
    endif()
endif()

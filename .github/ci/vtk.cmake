# Build the modules requested by AeroLab and their transitive dependencies.
set(BUILD_SHARED_LIBS ON CACHE BOOL "")
set(VTK_BUILD_TESTING OFF CACHE STRING "")
set(VTK_ENABLE_REMOTE_MODULES OFF CACHE BOOL "")
set(VTK_QT_VERSION 6 CACHE STRING "")
set(VTK_GROUP_ENABLE_StandAlone DONT_WANT CACHE STRING "")
set(VTK_GROUP_ENABLE_Rendering DONT_WANT CACHE STRING "")
foreach(module IN ITEMS CommonCore CommonDataModel FiltersCore FiltersSources
                        IOGeometry ImagingStencil GUISupportQtQuick InteractionStyle RenderingOpenGL2)
    set(VTK_MODULE_ENABLE_VTK_${module} YES CACHE STRING "")
endforeach()

# Two MSBuild projects can each compile two translation units concurrently.
set(CMAKE_CXX_MP_FLAG ON CACHE BOOL "")
set(CMAKE_CXX_MP_NUM_PROCESSORS 2 CACHE STRING "")

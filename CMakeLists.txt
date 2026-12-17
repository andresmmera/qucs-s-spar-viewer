PROJECT(qucs-s-spar-viewer CXX C)
CMAKE_MINIMUM_REQUIRED(VERSION 3.10)
cmake_policy(VERSION 3.10)

SET(QUCS_NAME "qucs-s")      # Name of Qucs-S. This is needed to keep the QSettings on the same directory as Qucs-S

# Determine latest Qucs-S version using a 3-tier fallback:
#   1. Parent directory VERSION file  -> built as part of the Qucs-S source tree
#   2. Download from GitHub           -> standalone build with Internet access
#   3. Hardcoded fallback             -> standalone build, no Internet access
set(_QUCS_S_VERSION_FALLBACK "26.1.1")

if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/../VERSION")
    # Tier 1: Check if the SP Viewer is part of the Qucs-S tree.
    file(STRINGS "${CMAKE_CURRENT_SOURCE_DIR}/../VERSION" QUCS_S_VERSION)
    string(STRIP "${QUCS_S_VERSION}" QUCS_S_VERSION)
    message(STATUS "Qucs-S version from parent VERSION file: ${QUCS_S_VERSION}")
else()
    # Tier 2: Standalone build — try to fetch the version file from the Qucs-S repo GitHub
    set(_QUCS_S_VERSION_URL "https://raw.githubusercontent.com/ra3xdh/qucs_s/current/VERSION")
    set(_QUCS_S_VERSION_FILE "${CMAKE_BINARY_DIR}/qucs_s_upstream_version.txt")
    file(DOWNLOAD "${_QUCS_S_VERSION_URL}" "${_QUCS_S_VERSION_FILE}"
        TIMEOUT 5
        STATUS _DOWNLOAD_STATUS
        TLS_VERIFY ON
    )
    list(GET _DOWNLOAD_STATUS 0 _DOWNLOAD_STATUS_CODE)
    if(_DOWNLOAD_STATUS_CODE EQUAL 0)
        file(STRINGS "${_QUCS_S_VERSION_FILE}" QUCS_S_VERSION)
        string(STRIP "${QUCS_S_VERSION}" QUCS_S_VERSION)
        message(STATUS "Qucs-S version fetched from GitHub: ${QUCS_S_VERSION}")
    else()
        # Tier 3: Standalone build and no Internet — use hardcoded fallback
        set(QUCS_S_VERSION "${_QUCS_S_VERSION_FALLBACK}")
        message(WARNING "Could not fetch Qucs-S version from GitHub, using fallback: ${QUCS_S_VERSION}")
    endif()
endif()

#use top VERSION file
file (STRINGS ${PROJECT_SOURCE_DIR}/VERSION QUCS_VERSION)

if(DEFINED CI_VERSION)
    set(PROJECT_VERSION "${CI_VERSION}")
else()
    set(PROJECT_VERSION "${QUCS_VERSION}")
endif()

message(STATUS "Configuring ${PROJECT_NAME} (GUI): VERSION ${PROJECT_VERSION}")

set(PROJECT_VENDOR "Qucs-S team. This program is licensed under the GNU GPL")
set(PROJECT_COPYRIGHT_YEAR "2026")
set(PROJECT_DOMAIN_FIRST "qucs")
set(PROJECT_DOMAIN_SECOND "org")


add_compile_definitions(HAVE_CONFIG_H)
SET(CMAKE_POSITION_INDEPENDENT_CODE ON)

#configure the header config.h
CONFIGURE_FILE (
    "${PROJECT_SOURCE_DIR}/config.h.cmake"
    "${PROJECT_BINARY_DIR}/config.h"
)


INCLUDE_DIRECTORIES("${PROJECT_BINARY_DIR}")

find_package(Qt6 REQUIRED COMPONENTS Core Gui Widgets PrintSupport)
# Qt SVG is optional. It's only needed to export the schematic as SVG
find_package(Qt6 OPTIONAL_COMPONENTS Svg)
include_directories(
      ${Qt6Core_INCLUDE_DIRS}
      ${Qt6Gui_INCLUDE_DIRS}
      ${Qt6Widgets_INCLUDE_DIRS}
      )


find_package(Qt6 REQUIRED COMPONENTS Core Gui Widgets)
include_directories(
      ${Qt6Core_INCLUDE_DIRS}
      ${Qt6Gui_INCLUDE_DIRS}
      ${Qt6Widgets_INCLUDE_DIRS}
      )

if(Qt6_FOUND)
    set(QT_VERSION ${Qt6Core_VERSION})
endif()

if (${QT_VERSION} VERSION_LESS "6.7.0")
    set(CMAKE_CXX_STANDARD 17)
else()
    set(CMAKE_CXX_STANDARD 20)
endif()
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if (CMAKE_BUILD_TYPE STREQUAL "Debug")
    if (CMAKE_CXX_COMPILER_ID STREQUAL "MSVC")
        add_compile_definitions(_CRT_SECURE_NO_WARNINGS _SCL_SECURE_NO_WARNINGS)
        add_compile_options(/permissive- /Zc:__cplusplus /Zc:preprocessor /MP /Od /vmg)
        add_compile_options(/wd4244 /wd4267 /wd4312)
        add_compile_options(/fsanitize=address)
        add_link_options(/fsanitize=address)
    else()
        add_compile_options(-Wall -Wextra -O0 -g)
        add_compile_options(-fsanitize=address -fno-omit-frame-pointer)
        add_link_options(-fsanitize=address)
        if (CMAKE_CXX_COMPILER_ID MATCHES "^AppleClang$|^Clang$")
            add_compile_options(-Wno-ignored-attributes)
        endif()
    endif()
elseif(CMAKE_BUILD_TYPE STREQUAL "Release")
    if (CMAKE_CXX_COMPILER_ID STREQUAL "MSVC")
        add_compile_definitions(_CRT_SECURE_NO_WARNINGS _SCL_SECURE_NO_WARNINGS)
        string(REGEX REPLACE "/W1" "/w" CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS}")
        add_compile_options(/permissive- /Zc:__cplusplus /Zc:preprocessor /MP /vmg)
        add_link_options(/OPT:REF /OPT:ICF)
    else()
        add_compile_options(-w)
    endif()
endif()

ADD_DEFINITIONS(${QT_DEFINITIONS})

file(GLOB SCHEMATIC_SOURCES
     src/Schematic/*.cpp
     src/Schematic/Export/*.cpp
     src/Schematic/Export/QucsS/*.cpp
     src/Schematic/Export/QucsS/Microstrip/*.cpp
     src/Schematic/PaintingFunctions/*.cpp
     src/Schematic/PaintingFunctions/Microstrip/*.cpp
     src/Schematic/PaintingFunctions/IdealTransmissionLines/*.cpp
)

file(GLOB SCHEMATIC_HEADERS
     src/Schematic/*.h
)

file(GLOB MISC_SOURCES
     src/Misc/*.cpp
)

file(GLOB MISC_HEADERS
     src/Misc/*.h
)

file(GLOB SPAR_SOURCES
     src/SPAR/*.cpp
)

file(GLOB SPAR_HEADERS
     src/SPAR/*.h
)

file(GLOB SPAR_SPECIAL_COMPONENTS
    src/SPAR/SpecialComponents/*.cpp
    src/SPAR/SpecialComponents/MicrostripComponents/*.cpp
)


file(GLOB UI_SOURCES
     src/UI/*.cpp
     src/UI/CustomWidgets/*.cpp
)

file(GLOB UI_HEADERS
     src/UI/*.h
     src/UI/CustomWidgets/*.h
)

file(GLOB PLOT_WIDGETS_SOURCES # Chart widgets (rectangular plot, Smith Chart, polar plot)
     src/UI/PlotWidgets/*.cpp
)

file(GLOB PLOT_WIDGETS_HEADERS # Chart widgets (rectangular plot, Smith Chart, polar plot)
     src/UI/PlotWidgets/*.h
)

file(GLOB QCUSTOMPLOT_SOURCE
     src/UI/PlotWidgets/QCustomPlot/qcustomplot.cpp
)

file(GLOB QCUSTOMPLOT_HEADER
     src/UI/PlotWidgets/QCustomPlot/qcustomplot.h
)

## TOOLS
file(GLOB TOOLS_SOURCES
     src/Tools/DesignTools/Filtering/*.cpp
     src/Tools/DesignTools/Filtering/DirectCoupledFilters/*.cpp
     src/Tools/DesignTools/PowerCombining/*.cpp
     src/Tools/DesignTools/AttenuatorDesign/*.cpp
     src/Tools/DesignTools/NetlistScratchPad/*.cpp
     src/Tools/DesignTools/SimulationSetup/*.cpp
     src/Tools/DesignTools/MatchingNetwork/*.cpp
     src/Tools/DesignTools/TransmissionLineSynthesis/*.cpp
)

file(GLOB TOOLS_HEADERS
     src/Tools/DesignTools/Filtering/*.h
     src/Tools/DesignTools/Filtering/DirectCoupledFilters/*.h
     src/Tools/DesignTools/PowerCombining/*.h
     src/Tools/DesignTools/AttenuatorDesign/*.h
     src/Tools/DesignTools/NetlistScratchPad/*.h
     src/Tools/DesignTools/SimulationSetup/*.h
     src/Tools/DesignTools/MatchingNetwork/*.h
     src/Tools/DesignTools/TransmissionLineSynthesis/*.h
)

## CALCULATORS
file(GLOB CALCULATORS_SOURCES
    src/Tools/Calculators/RF/ReflectionCalculators/gamma_calculator/*.cpp
    src/Tools/Calculators/RF/ReflectionCalculators/impedance_calculator/*.cpp
    src/Tools/Calculators/RF/ReflectionCalculators/SWR_S11_calculator/*.cpp
    src/Tools/Calculators/RF/OctaveBandwidthwCalculator/*.cpp
    src/Tools/Calculators/RF/RFPowerConverter/*.cpp
    src/Tools/Calculators/RF/FrequencyToWavelength/*.cpp
    src/Tools/Calculators/RF/FreeSpaceLoss/*.cpp
    src/Tools/Calculators/RF/FrequencyPlanning/ImageFrequency/*.cpp
    src/Tools/Calculators/RF/FrequencyPlanning/SecondaryImage/*.cpp
    src/Tools/Calculators/General/VoltageDivider/*.cpp
    src/Tools/Calculators/General/EquivalentCalculators/ParallelInductors/*.cpp
    src/Tools/Calculators/General/EquivalentCalculators/ParallelResistors/*.cpp
    src/Tools/Calculators/General/EquivalentCalculators/SeriesCapacitors/*.cpp

)

file(GLOB CALCULATORS_HEADERS
    src/Tools/Calculators/RF/ReflectionCalculators/gamma_calculator/*.h
    src/Tools/Calculators/RF/ReflectionCalculators/impedance_calculator/*.h
    src/Tools/Calculators/RF/ReflectionCalculators/SWR_S11_calculator/*.h
    src/Tools/Calculators/RF/OctaveBandwidthwCalculator/*.h
    src/Tools/Calculators/RF/RFPowerConverter/*.h
    src/Tools/Calculators/RF/FrequencyToWavelength/*.h
    src/Tools/Calculators/RF/FreeSpaceLoss/*.h
    src/Tools/Calculators/RF/FrequencyPlanning/ImageFrequency/*.h
    src/Tools/Calculators/RF/FrequencyPlanning/SecondaryImage/*.h
    src/Tools/Calculators/General/VoltageDivider/*.h
    src/Tools/Calculators/General/EquivalentCalculators/ParallelInductors/*.h
    src/Tools/Calculators/General/EquivalentCalculators/ParallelResistors/*.h
    src/Tools/Calculators/General/EquivalentCalculators/SeriesCapacitors/*.h
)

set(spar_viewer_sources
    src/main.cpp
    ${UI_SOURCES}
    ${PLOT_WIDGETS_SOURCES}
    ${CUSTOM_WIDGETS_SOURCES}
    ${SCHEMATIC_SOURCES}
    ${SPAR_SOURCES}
    ${SPAR_SPECIAL_COMPONENTS}
    ${MISC_SOURCES}
    ${TOOLS_SOURCES}
    ${CALCULATORS_SOURCES}
    ${QCUSTOMPLOT_SOURCE}
)

set(spar_viewer_moc_headers
    ${UI_HEADERS}
    ${PLOT_WIDGETS_HEADERS}
    ${CUSTOM_WIDGETS_HEADERS}
    ${SCHEMATIC_HEADERS}
    ${SPAR_HEADERS}
    ${MISC_HEADERS}
    ${TOOLS_HEADERS}
    ${CALCULATORS_HEADERS}
    ${QCUSTOMPLOT_HEADER}
)

SET(RESOURCES src/qucs-s-spar-viewer.qrc)

QT6_WRAP_CPP( spar_viewer_moc_sources ${spar_viewer_moc_headers} )
QT6_ADD_RESOURCES(RESOURCES_SRCS ${RESOURCES})

IF(APPLE)
  # set information on Info.plist file
	SET(MACOSX_BUNDLE_INFO_STRING "${PROJECT_NAME} ${PROJECT_VERSION}")
  SET(MACOSX_BUNDLE_BUNDLE_VERSION "${PROJECT_NAME} ${PROJECT_VERSION}")
  SET(MACOSX_BUNDLE_LONG_VERSION_STRING "${PROJECT_NAME} ${PROJECT_VERSION}")
  SET(MACOSX_BUNDLE_SHORT_VERSION_STRING "${PROJECT_VERSION}")
  SET(MACOSX_BUNDLE_COPYRIGHT "${PROJECT_COPYRIGHT_YEAR} ${PROJECT_VENDOR}")
  SET(MACOSX_BUNDLE_GUI_IDENTIFIER "${PROJECT_DOMAIN_SECOND}.${PROJECT_DOMAIN_FIRST}")
  SET(MACOSX_BUNDLE_BUNDLE_NAME "${PROJECT_NAME}")
  SET(MACOSX_BUNDLE_ICON_FILE qucs-s-spar-viewer.icns)

  # set where in the bundle to put the icns file
  SET_SOURCE_FILES_PROPERTIES(${CMAKE_CURRENT_SOURCE_DIR}/src/bitmaps/qucs-s-spar-viewer.icns PROPERTIES MACOSX_PACKAGE_LOCATION Resources)
  # include the icns file in the target
  SET(spar_viewer_sources ${spar_viewer_sources} ${CMAKE_CURRENT_SOURCE_DIR}/src/bitmaps/qucs-s-spar-viewer.icns)

ENDIF(APPLE)

ADD_EXECUTABLE( ${QUCS_NAME}spar-viewer MACOSX_BUNDLE WIN32
  ${spar_viewer_sources}
  ${spar_viewer_moc_sources}
  ${RESOURCES_SRCS}
)

target_include_directories(${QUCS_NAME}spar-viewer
    PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/src
)

TARGET_LINK_LIBRARIES( ${QUCS_NAME}spar-viewer Qt6::Core Qt6::Gui Qt6::Widgets Qt6::PrintSupport)
IF(TARGET Qt6::Svg)
  TARGET_LINK_LIBRARIES( ${QUCS_NAME}spar-viewer Qt6::Svg)
  TARGET_COMPILE_DEFINITIONS( ${QUCS_NAME}spar-viewer PRIVATE HAVE_QT_SVG)
ENDIF()
SET_TARGET_PROPERTIES(${QUCS_NAME}spar-viewer PROPERTIES POSITION_INDEPENDENT_CODE TRUE)
#INSTALL (TARGETS ${QUCS_NAME}spar-viewer DESTINATION bin)
#
# Prepare the installation
#
SET(plugin_dest_dir bin)
SET(qtconf_dest_dir bin)
SET(APPS "${CMAKE_INSTALL_PREFIX}/bin/${QUCS_NAME}spar-viewer")
IF(APPLE)
  SET(plugin_dest_dir ${QUCS_NAME}spar-viewer.app/Contents/MacOS)
  SET(qtconf_dest_dir ${QUCS_NAME}spar-viewer.app/Contents/Resources)
  SET(APPS "${CMAKE_INSTALL_PREFIX}/bin/${QUCS_NAME}spar-viewer.app")
ENDIF(APPLE)

IF(WIN32)
  SET(APPS "${CMAKE_INSTALL_PREFIX}/bin/${QUCS_NAME}spar-viewer.exe")
ENDIF(WIN32)

#
# Install the Qucs application, on Apple, the bundle is
# installed as on other platforms it'll go into the bin directory.
#
INSTALL(TARGETS ${QUCS_NAME}spar-viewer
    BUNDLE DESTINATION bin COMPONENT Runtime
    RUNTIME DESTINATION bin COMPONENT Runtime
    )

#
# Install themes folder next to the binary
#
IF(APPLE)
    # For macOS bundle - install inside the app bundle
    INSTALL(DIRECTORY ${CMAKE_SOURCE_DIR}/src/themes
        DESTINATION bin/${QUCS_NAME}spar-viewer.app/Contents/MacOS
        COMPONENT Runtime
        FILES_MATCHING PATTERN "*.qss"
        PATTERN "*.txt"
    )
ELSEIF(WIN32)
    # For Windows - install next to the .exe
    INSTALL(DIRECTORY ${CMAKE_SOURCE_DIR}/src/themes
        DESTINATION bin
        COMPONENT Runtime
        FILES_MATCHING PATTERN "*.qss"
        PATTERN "*.txt"
    )
ELSE()
    # For Linux - install next to the binary
    INSTALL(DIRECTORY ${CMAKE_SOURCE_DIR}/src/themes
        DESTINATION bin
        COMPONENT Runtime
        FILES_MATCHING PATTERN "*.qss"
        PATTERN "*.txt"
    )
ENDIF()

#
# Install needed Qt plugins by copying directories from the qt installation
# One can cull what gets copied by using 'REGEX "..." EXCLUDE'
#
IF(APPLE AND QT_PLUGINS_DIR)
  INSTALL(DIRECTORY "${QT_PLUGINS_DIR}/imageformats" DESTINATION bin/${plugin_dest_dir}/plugins COMPONENT Runtime)
ENDIF()
#
# install a qt.conf file
# this inserts some cmake code into the install script to write the file
#
IF(APPLE)
INSTALL(CODE "
    file(WRITE \"\${CMAKE_INSTALL_PREFIX}/bin/${qtconf_dest_dir}/qt.conf\" \"\")
    " COMPONENT Runtime)
ENDIF()

#--------------------------------------------------------------------------------
# Use BundleUtilities to get all other dependencies for the application to work.
# It takes a bundle or executable along with possible plugins and inspects it
# for dependencies.  If they are not system dependencies, they are copied.

# directories to look for dependencies
IF(APPLE)
  SET(DIRS ${QT_LIBRARY_DIRS})
ENDIF()

# Now the work of copying dependencies into the bundle/package
# The quotes are escaped and variables to use at install time have their $ escaped
# An alternative is the do a configure_file() on a script and use install(SCRIPT  ...).
# Note that the image plugins depend on QtSvg and QtXml, and it got those copied
# over.
IF(APPLE)
INSTALL(CODE "
    file(GLOB_RECURSE QTPLUGINS
      \"\${CMAKE_INSTALL_PREFIX}/bin/${plugin_dest_dir}/plugins/*${CMAKE_SHARED_LIBRARY_SUFFIX}\")
    include(BundleUtilities)
    fixup_bundle(\"${APPS}\" \"\${QTPLUGINS}\" \"${DIRS}\")
    " COMPONENT Runtime)
ENDIF()


#
# Install Sphinx documentation
#
IF(APPLE)
    # For macOS bundle
    INSTALL(DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}/docs/help/build/html/
        DESTINATION bin/${QUCS_NAME}spar-viewer.app/Contents/Resources/doc
        COMPONENT Runtime
        PATTERN ".buildinfo" EXCLUDE
        PATTERN ".doctrees" EXCLUDE
        PATTERN "*.inv" EXCLUDE
    )
ELSE()
    # For Linux and Windows
    INSTALL(DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}/docs/help/build/html/
        DESTINATION share/${QUCS_NAME}spar-viewer/doc
        COMPONENT Runtime
        PATTERN ".buildinfo" EXCLUDE
        PATTERN ".doctrees" EXCLUDE
        PATTERN "*.inv" EXCLUDE
    )
ENDIF()

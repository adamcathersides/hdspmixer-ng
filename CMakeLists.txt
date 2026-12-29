# SPDX-License-Identifier: GPL-2.0-or-later
cmake_minimum_required(VERSION 3.22)
project(hdspmixer-ng VERSION 1.1.0 LANGUAGES CXX)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "Release, Debug or RelWithDebInfo" FORCE)
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_AUTOMOC ON)
add_compile_options(-Wall -Wextra)

find_package(Qt6 6.6 REQUIRED COMPONENTS Core DBus Network WebSockets Gui Qml Quick QuickControls2 Test QuickTest)
find_package(ALSA REQUIRED)
include(GNUInstallDirs)

# Mixer rules. Links neither Qt nor ALSA.
add_library(core STATIC
    src/core/control_value.cpp
    src/core/gain.cpp
    src/core/groups.cpp
    src/core/history.cpp
    src/core/layout.cpp
    src/core/mixer.cpp
    src/core/param.cpp
    src/core/takeover.cpp
    src/core/target.cpp
)
target_include_directories(core PUBLIC src)
set_target_properties(core PROPERTIES AUTOMOC OFF)

# OSC packets and addresses. Links neither Qt nor ALSA.
add_library(osc STATIC
    src/osc/address.cpp
    src/osc/packet.cpp
    src/osc/pattern.cpp
)
target_link_libraries(osc PUBLIC core)
set_target_properties(osc PROPERTIES AUTOMOC OFF)

# Access to a card's mixer and meters.
add_library(card STATIC
    src/card/alsa_card.cpp
    src/card/backend.h
    src/card/gain_writer.cpp
    src/card/controls.cpp
    src/card/sim_card.cpp
)
target_link_libraries(card PUBLIC core Qt6::Core PRIVATE ALSA::ALSA)

# Tests a card with its own meters.
add_library(cardtest STATIC
    src/cardtest/alsa_tone.cpp
    src/cardtest/card_test.cpp
    src/cardtest/command.cpp
    src/cardtest/sim_loop.cpp
    src/cardtest/tone.h
)
target_link_libraries(cardtest PUBLIC card Qt6::Core PRIVATE ALSA::ALSA)

# What MIDI needs, whatever delivers it.
add_library(midi STATIC
    src/midi/learn.cpp
    src/midi/mapping.cpp
    src/midi/ports.cpp src/midi/ports.h
)
target_link_libraries(midi PUBLIC core Qt6::Core)

# The devices, by the ALSA sequencer. Only this calls that.
add_library(midi_alsa STATIC
    src/midi/alsa_ports.cpp
    src/midi/port_worker.cpp
)
target_link_libraries(midi_alsa PUBLIC midi PRIVATE ALSA::ALSA)

# The socket protocol, for both ends.
add_library(ipc STATIC
    src/ipc/frame.cpp
    src/ipc/messages.cpp
    src/ipc/network_settings.cpp
    src/ipc/osc_settings.cpp
)
target_link_libraries(ipc PUBLIC core midi Qt6::Core Qt6::Network)

# The background service's state and logic.
add_library(service STATIC
    src/service/card_settings.cpp
    src/service/channel_groups.cpp
    src/service/control_key.cpp
    src/service/engine.cpp
    src/service/json_file.cpp
    src/service/log_file.cpp
    src/service/network_socket.cpp
    src/service/osc_peer.cpp
    src/service/osc_remote.cpp
    src/service/osc_service.cpp
    src/service/osc_socket.cpp
    src/service/mapping_file.cpp
    src/service/midi_clients.cpp
    src/service/midi_control.cpp
    src/service/midi_feedback.cpp
    src/service/midi_mappings.h
    src/service/server.cpp
    src/service/service.cpp
    src/service/snapshots.cpp
    src/service/stop.cpp
    src/service/store.cpp
    src/service/web_server.cpp
    src/service/web_service.cpp
)
# What browsers get. The names are those in web_server.cpp.
qt_add_resources(service web PREFIX /web FILES
    src/web/index.html src/web/mixer.css src/web/themes.js src/web/mixer.js
    src/web/menus.js src/web/pages.js
    data/hdspmixerng.svg src/app/fonts/BarlowSemiCondensed-Medium.ttf
)
target_link_libraries(service PUBLIC core card midi osc ipc Qt6::Core Qt6::Network Qt6::WebSockets)

# What the user interface binds to. Needs no display.
add_library(client STATIC
    src/client/card_model.cpp
    src/client/control_names.cpp
    src/client/meter_store.cpp
    src/client/midi_model.cpp
    src/client/network_model.cpp
    src/client/osc_model.cpp
    src/client/mixer_client.cpp
    src/client/snapshot_model.cpp
    src/client/strip_model.cpp
    src/client/web_model.cpp
)
target_link_libraries(client PUBLIC core ipc Qt6::Core Qt6::Network)

qt_extract_metatypes(client) # for the QML names given to its types in ui

# The user interface: the QML module Hdspmixer and the C++ types it uses.
set(ui_singletons CardTexts ShownGroup Theme Tips)
set(ui_components
    GroupEntry GroupGrid GroupMark HistoryButtons MenuEntry PopupMenu SnapshotList SnapshotMenu SnapshotRow
    ControlPanel DragArea EditableText Fader FocusRing Label LevelField LinkButton
    LevelSlider LinkRings Main MainLevel MasterSwitch MasterSwitches MatrixCells MatrixColumnHeader MatrixRowHeader MatrixView MessageView MeterChannel MeterPoint MeterView MiniButton MiniWindow
    MixerRow MixerView MonitorLights MonitorSection NameField OutputButton OutputMenu PairStrip PanControl PanelLevel PanelSection
    RoleBadge RouteMark ScrollHandle Scroller StatusBar Strip StripMenu TalkButton Talkback Tip
    ToggleButton ViewButtons ViewSwitch
    CardPage ChoiceGrid ClickGuard
    HelpButton HelpPage PageAction PagePart SettingsButton SettingsPage SidePage ThemePreview ThemeValues
    LoginQuestion LoginSetting NoticeAction NoticeBar NetworkSetting OscSetting WebSetting SettingSwitch
    Heading Note PortField
    LearnArea LearnBar LearnEntries LearnMenu
    ChoiceRow MidiSettings
    Bevel Box ButtonGround HeaderBox Light PeakBox RibbedCap Ridge SectionTitle TickBox
)
set(ui_themes DarkTheme LightTheme ContrastTheme ClassicTheme SolarizedDarkTheme SolarizedLightTheme
    BevelValues CapValues PlateValues)
foreach(name IN LISTS ui_singletons ui_components)
    list(APPEND ui_qml src/app/qml/${name}.qml)
    set_source_files_properties(src/app/qml/${name}.qml PROPERTIES QT_RESOURCE_ALIAS ${name}.qml)
endforeach()
foreach(name IN LISTS ui_themes)
    list(APPEND ui_qml src/app/qml/themes/${name}.qml)
    set_source_files_properties(src/app/qml/themes/${name}.qml PROPERTIES QT_RESOURCE_ALIAS ${name}.qml)
endforeach()
foreach(name IN LISTS ui_singletons)
    set_source_files_properties(src/app/qml/${name}.qml PROPERTIES QT_QML_SINGLETON_TYPE TRUE)
endforeach()
foreach(weight IN ITEMS Medium SemiBold)
    set(font src/app/fonts/BarlowSemiCondensed-${weight}.ttf)
    list(APPEND ui_fonts ${font})
    set_source_files_properties(${font} PROPERTIES QT_RESOURCE_ALIAS fonts/${weight}.ttf)
endforeach()
foreach(name IN ITEMS LiberationSans-Regular LiberationSans-Bold)
    list(APPEND ui_fonts src/app/fonts/${name}.ttf)
    set_source_files_properties(src/app/fonts/${name}.ttf PROPERTIES QT_RESOURCE_ALIAS fonts/${name}.ttf)
endforeach()
qt_add_library(ui STATIC)
option(HDSPMIXER_ANY_QT "Run with later versions of Qt than this one, for packages" OFF)
if(HDSPMIXER_ANY_QT)
    # Machine code made from QML uses private functions of Qt. Bytecode does not,
    # and another Qt makes its own.
    set_target_properties(ui PROPERTIES QT_QMLCACHEGEN_ARGUMENTS "--only-bytecode")
endif()
qt_add_qml_module(ui
    URI Hdspmixer
    VERSION 1.0
    RESOURCE_PREFIX /qt/qml
    OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/qml/Hdspmixer
    IMPORTS QtQuick QtQuick.Templates
    SOURCES
        src/app/background.cpp src/app/background.h
        src/app/held_key.cpp src/app/held_key.h
        src/app/levels.cpp src/app/levels.h
        src/app/login_start.cpp src/app/login_start.h
        src/app/look.cpp src/app/look.h
        src/app/matrix_item.cpp src/app/matrix_item.h
        src/app/meter_ballistics.h
        src/app/meter_item.cpp src/app/meter_item.h
        src/app/peak_level.cpp src/app/peak_level.h
        src/app/qml_types.h
        src/app/service_launcher.cpp src/app/service_launcher.h
        src/app/theme_colors.h
        src/app/strip_data.cpp src/app/strip_data.h
        src/app/tray.cpp src/app/tray.h src/app/tray_bus.h
        src/app/window_memory.cpp src/app/window_memory.h
    QML_FILES ${ui_qml}
    RESOURCES ${ui_fonts}
)
# The generated code includes the headers without a folder.
target_include_directories(ui PRIVATE src/app src/client)
target_link_libraries(ui PUBLIC core client Qt6::DBus Qt6::Quick Qt6::QuickControls2)

add_executable(hdspmixer-ng src/app/main.cpp)
target_link_libraries(hdspmixer-ng PRIVATE ui uiplugin)
target_compile_definitions(hdspmixer-ng PRIVATE HDSPMIXER_VERSION="${PROJECT_VERSION}")

add_executable(hdspmixerd src/service/main.cpp)
target_link_libraries(hdspmixerd PRIVATE service midi_alsa cardtest)
target_compile_definitions(hdspmixerd PRIVATE HDSPMIXER_VERSION="${PROJECT_VERSION}")

configure_file(data/hdspmixerd.service hdspmixerd.service @ONLY)
install(TARGETS hdspmixerd hdspmixer-ng RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
install(FILES data/hdspmixer-ng.desktop DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
install(FILES data/hdspmixerng.svg DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/scalable/apps)
install(FILES COPYING src/app/fonts/OFL.txt src/app/fonts/OFL-Liberation.txt DESTINATION ${CMAKE_INSTALL_DOCDIR})
# Not CMAKE_INSTALL_LIBDIR: systemd does not look in lib64 or lib/<architecture>.
install(FILES ${CMAKE_CURRENT_BINARY_DIR}/hdspmixerd.service DESTINATION lib/systemd/user)

# Shows what the real card does. Only reads.
add_executable(probe tools/probe.cpp)
target_link_libraries(probe PRIVATE card)

enable_testing()

# hdsp_add_test(<name> [libraries...]) builds tests/<name>.cpp as a QtTest
# executable and registers it with ctest.
function(hdsp_add_test name)
    add_executable(${name} tests/${name}.cpp)
    target_link_libraries(${name} PRIVATE Qt6::Test ${ARGN})
    add_test(NAME ${name} COMMAND ${name})
endfunction()

hdsp_add_test(tst_gain core)
hdsp_add_test(tst_layout core)
hdsp_add_test(tst_mixer core)
hdsp_add_test(tst_history core)
hdsp_add_test(tst_groups core)
hdsp_add_test(tst_osc osc)
hdsp_add_test(tst_osc_address osc)
hdsp_add_test(tst_control_value core)
hdsp_add_test(tst_takeover core)
hdsp_add_test(tst_card card)
hdsp_add_test(tst_alsa_convert card)
hdsp_add_test(tst_card_test cardtest)
target_compile_definitions(tst_card_test PRIVATE HDSPMIXERD_PATH="$<TARGET_FILE:hdspmixerd>")
add_dependencies(tst_card_test hdspmixerd)
# Has its own versions of some ALSA functions, so that it needs no card.
hdsp_add_test(tst_compat service ALSA::ALSA)
add_test(NAME tst_compat_symbols COMMAND ${CMAKE_COMMAND} -DNM=${CMAKE_NM}
    -DPROGRAM=$<TARGET_FILE:tst_compat> -P ${CMAKE_SOURCE_DIR}/tests/check_alsa_symbols.cmake)
# Without that, tst_compat does not run.
set_tests_properties(tst_compat_symbols PROPERTIES FIXTURES_SETUP alsa_stand_in)
set_tests_properties(tst_compat PROPERTIES FIXTURES_REQUIRED alsa_stand_in)
add_executable(tst_engine tests/tst_engine.cpp)
target_link_libraries(tst_engine PRIVATE Qt6::Test service)
foreach(part RANGE 1 4)
    add_test(NAME tst_engine_${part} COMMAND tst_engine --part ${part}/4)
endforeach()
hdsp_add_test(tst_osc_remote service)
hdsp_add_test(tst_osc_service service)
hdsp_add_test(tst_web_service service)
hdsp_add_test(tst_card_settings service)
hdsp_add_test(tst_osc_socket service)
hdsp_add_test(tst_control_key service)
hdsp_add_test(tst_json_file service)
hdsp_add_test(tst_mapping_file service)
hdsp_add_test(tst_midi_random service)
hdsp_add_test(tst_midi_control service)
hdsp_add_test(tst_midi_feedback service)
hdsp_add_test(tst_alsa_ports midi_alsa ALSA::ALSA)
hdsp_add_test(tst_server service)
target_compile_definitions(tst_server PRIVATE HDSPMIXERD_PATH="$<TARGET_FILE:hdspmixerd>")
add_dependencies(tst_server hdspmixerd)
hdsp_add_test(tst_client client service)

hdsp_add_test(tst_app ui service)
target_compile_definitions(tst_app PRIVATE SOURCE_DIR="${CMAKE_SOURCE_DIR}")
hdsp_add_test(tst_login_start ui)
hdsp_add_test(tst_tray ui)
hdsp_add_test(tst_matrix_item ui service)
target_sources(tst_matrix_item PRIVATE tests/ui_rig.h)
hdsp_add_test(tst_app_launch ui uiplugin service)
target_compile_definitions(tst_app_launch PRIVATE
    HDSPMIXERD_PATH="$<TARGET_FILE:hdspmixerd>" HDSPMIXER_PATH="$<TARGET_FILE:hdspmixer-ng>")
add_dependencies(tst_app_launch hdspmixerd hdspmixer-ng)
add_executable(tst_qml tests/tst_qml.cpp tests/ui_rig.h)
target_link_libraries(tst_qml PRIVATE ui uiplugin service Qt6::QuickTest)
target_compile_definitions(tst_qml PRIVATE QUICK_TEST_SOURCE_DIR="${CMAKE_SOURCE_DIR}/tests/qml")
# One test per file, so that they can run at the same time.
file(GLOB qml_tests CONFIGURE_DEPENDS tests/qml/tst_*.qml)
foreach(file IN LISTS qml_tests)
    cmake_path(GET file STEM name)
    string(REPLACE tst_ tst_qml_ name ${name})
    add_test(NAME ${name} COMMAND tst_qml -input ${file})
    list(APPEND ui_tests ${name})
endforeach()
list(APPEND ui_tests tst_app tst_login_start tst_tray tst_app_launch tst_matrix_item)
# None of them may open windows on somebody's desktop.
set_tests_properties(${ui_tests} PROPERTIES ENVIRONMENT QT_QPA_PLATFORM=offscreen)

# What meters look like, at some scales. Only OpenGL draws them.
foreach(scale IN ITEMS 1 1.25)
    add_test(NAME tst_app_pixels_${scale} COMMAND tst_app segmentPixels shadedPixels colours)
    set_tests_properties(tst_app_pixels_${scale} PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=rhi;QSG_RHI_BACKEND=opengl;QT_SCALE_FACTOR=${scale}"
        SKIP_REGULAR_EXPRESSION "SKIP   :")
endforeach()

# The long ones first, so that none is left to run alone at the end. In seconds, about.
foreach(cost IN ITEMS tst_qml_midi_learn=47 tst_qml_talkback_endings=40 tst_client=38
        tst_qml_strip_pushed_away=38 tst_qml_main=34 tst_qml_settings=33 tst_server=33 tst_qml_snapshots=32
        tst_qml_snapshots_double_click=32 tst_qml_matrix=31 tst_qml_strip_moving=29
        tst_qml_matrix_gestures=27 tst_qml_strip=24 tst_qml_midi_settings=24 tst_qml_control_panel=20 tst_qml_talkback=20 tst_qml_classic=19 tst_qml_login=18)
    string(REPLACE "=" ";" cost ${cost})
    list(GET cost 0 name)
    list(GET cost 1 seconds)
    set_tests_properties(${name} PROPERTIES COST ${seconds})
endforeach()

# Warnings while a file is loaded belong to no test function.
set_tests_properties(${ui_tests} PROPERTIES FAIL_REGULAR_EXPRESSION "QWARN")

# Pictures and frame times of the user interface with a simulated card.
add_executable(screenshot tools/screenshot.cpp tests/ui_rig.h)
target_link_libraries(screenshot PRIVATE ui uiplugin service)

# Not a test: timing depends on what else the machine does.
add_executable(bench_latency tests/bench_latency.cpp)
target_link_libraries(bench_latency PRIVATE service)

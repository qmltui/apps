# Qt Multimedia is optional: with it qtape plays media files, streams, and live
# audio inputs; without it only the procedural synth source is available.
find_package(Qt6 OPTIONAL_COMPONENTS Multimedia Gui QUIET)

set_source_files_properties(qml/Theme.qml PROPERTIES QT_QML_SINGLETON_TYPE TRUE)

set(qtape_sources
    src/AudioEngine.h
    src/AudioEngine.cpp
    src/SpectrumAnalyzer.h
    src/SpectrumAnalyzer.cpp
    src/DspProcessor.h
    src/DspProcessor.cpp
    src/PcmAudioSink.h
    src/PcmAudioSink.cpp
    src/DemoSynth.h
    src/DemoSynth.cpp
    src/Playlist.h
    src/Playlist.cpp
    src/TagReader.h
    src/TagReader.cpp
    src/FileBrowserModel.h
    src/FileBrowserModel.cpp
    src/LyricsModel.h
    src/LyricsModel.cpp
    src/SessionState.h
    src/SessionState.cpp
    src/WaveformTrace.h
    src/WaveformTrace.cpp
    src/ScopeArt.h
    src/ScopeArt.cpp
    src/StudioArt.h
    src/StudioArt.cpp
    src/WaveformScanner.h
    src/WaveformScanner.cpp
)
set(qtape_qml_files
    qml/Main.qml
    qml/Theme.qml
    qml/MainDeck.qml
    qml/ShadeBar.qml
    qml/EqDeck.qml
    qml/PlaylistDeck.qml
    qml/SpectrumDeck.qml
    qml/VisualizerDeck.qml
    qml/LyricsView.qml
    qml/AddTrackDialog.qml
    qml/JumpToFileDialog.qml
    qml/HelpDialog.qml
    qml/KeyMapBar.qml
    qml/KeyHint.qml
    qml/VuMeter.qml
)

set(_qtape_have_image OFF)
if(TARGET QmlTui::Image AND TARGET Qt6::Gui)
    set(_qtape_have_image ON)
    list(APPEND qtape_qml_files qml/AlbumArtTile.qml)
else()
    set_source_files_properties(qml/AlbumArtFallback.qml
        PROPERTIES QT_RESOURCE_ALIAS "qml/AlbumArtTile.qml")
    list(APPEND qtape_qml_files qml/AlbumArtFallback.qml)
endif()

function(qtape_add_executable target uri main_source)
    set(module_output_directory)
    if(ARGC GREATER 3)
        set(module_output_directory OUTPUT_DIRECTORY "${ARGV3}")
    endif()
    set(_module_deps
        DEPENDENCIES
    )
    set(_module_import_paths)
    get_target_property(_core_is_imported QmlTui::Core IMPORTED)
    if(_core_is_imported)
        list(APPEND _module_deps QmlTui QmlTui.Controls)
        if(QmlTui_QML_IMPORT_PATH)
            list(APPEND _module_import_paths "${QmlTui_QML_IMPORT_PATH}")
        endif()
    else()
        list(APPEND _module_deps
            TARGET QmlTui::Core
            TARGET QmlTui::Controls
        )
    endif()
    if(_qtape_have_image)
        get_target_property(_image_is_imported QmlTui::Image IMPORTED)
        if(_image_is_imported)
            list(APPEND _module_deps QmlTui.Image)
            if(QmlTuiImage_QML_IMPORT_PATH)
                list(APPEND _module_import_paths "${QmlTuiImage_QML_IMPORT_PATH}")
            endif()
        else()
            list(APPEND _module_deps TARGET QmlTuiImage)
        endif()
    endif()
    if(_module_import_paths)
        list(REMOVE_DUPLICATES _module_import_paths)
        list(APPEND _module_deps IMPORT_PATH ${_module_import_paths})
    endif()

    qt_add_executable(${target} ${main_source})
    qt_add_qml_module(${target}
        URI ${uri}
        ${module_output_directory}
        RESOURCE_PREFIX "/qt/qml"
        SOURCES ${qtape_sources}
        QML_FILES ${qtape_qml_files}
        ${_module_deps}
    )
    target_include_directories(${target} PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
    target_link_libraries(${target} PRIVATE Qt6::Core Qt6::Qml QmlTui::Core QmlTui::Controls)
    if(_qtape_have_image)
        target_link_libraries(${target} PRIVATE Qt6::Gui QmlTui::Image)
        target_compile_definitions(${target} PRIVATE QTAPE_HAVE_IMAGE=1)
    else()
        target_compile_definitions(${target} PRIVATE QTAPE_HAVE_IMAGE=0)
    endif()
    if(TARGET Qt6::Multimedia)
        target_link_libraries(${target} PRIVATE Qt6::Multimedia)
        target_compile_definitions(${target} PRIVATE QTAPE_HAVE_MULTIMEDIA=1)
    else()
        target_compile_definitions(${target} PRIVATE QTAPE_HAVE_MULTIMEDIA=0)
    endif()
endfunction()

if(TARGET Qt6::Multimedia)
    message(STATUS "qtape: Qt Multimedia found, file playback, live monitor, and PCM sink enabled")
else()
    message(STATUS "qtape: Qt Multimedia not found, procedural synth source only")
endif()
if(_qtape_have_image)
    message(STATUS "qtape: QmlTui::Image found, album cover art rendering enabled")
else()
    message(STATUS "qtape: QmlTui::Image not found, ASCII deck fallback enabled")
endif()

qtape_add_executable(qmltui_qtape QTape src/main.cpp)

if(BUILD_TESTING AND TARGET QmlTui::Runner)
    target_link_libraries(qmltui_qtape PRIVATE QmlTui::Runner)

    qmltui_add_scenario(
        NAME qtape_demo_smoke
        TARGET qmltui_qtape
        SCRIPT "${CMAKE_CURRENT_SOURCE_DIR}/tests/qtape.js"
        COLUMNS 120
        ROWS 36
        LABELS AgentSmoke
    )

    qmltui_add_scenario(
        NAME qtape_idle_budget
        TARGET qmltui_qtape
        SCRIPT "${CMAKE_CURRENT_SOURCE_DIR}/tests/idle_budget.js"
        COLUMNS 120
        ROWS 36
        CLOCK REAL
        LABELS AgentSmoke
    )

    qmltui_add_scenario(
        NAME qtape_demo
        TARGET qmltui_qtape
        SCRIPT "${CMAKE_CURRENT_SOURCE_DIR}/tests/demo.js"
        COLUMNS 120
        ROWS 36
        CLOCK REAL
        RECORD qtape.cast
        LABELS Demo
    )
endif()

if(BUILD_TESTING)
    qt_add_executable(test_qtape_dsp tests/qtape_dsp.cpp ${qtape_sources})
    target_include_directories(test_qtape_dsp PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
    target_link_libraries(test_qtape_dsp PRIVATE
        Qt6::Core
        Qt6::Qml
        Qt6::Test
        QmlTui::Core
    )
    if(_qtape_have_image)
        target_link_libraries(test_qtape_dsp PRIVATE Qt6::Gui)
        target_compile_definitions(test_qtape_dsp PRIVATE QTAPE_HAVE_IMAGE=1)
    else()
        target_compile_definitions(test_qtape_dsp PRIVATE QTAPE_HAVE_IMAGE=0)
    endif()
    if(TARGET Qt6::Multimedia)
        target_link_libraries(test_qtape_dsp PRIVATE Qt6::Multimedia)
        target_compile_definitions(test_qtape_dsp PRIVATE QTAPE_HAVE_MULTIMEDIA=1)
    else()
        target_compile_definitions(test_qtape_dsp PRIVATE QTAPE_HAVE_MULTIMEDIA=0)
    endif()
    add_test(NAME qtape_dsp COMMAND test_qtape_dsp)
    set_tests_properties(qtape_dsp PROPERTIES LABELS AgentSmoke)
endif()

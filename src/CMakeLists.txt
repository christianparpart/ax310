# SPDX-License-Identifier: Apache-2.0
# The driver library carries its own build description; this file only knows the
# application, which is the layer allowed to depend on Qt.
add_subdirectory(ax310)
add_subdirectory(tools)
add_subdirectory(checks)

# The Qt layer lives in a library rather than straight in the executable, so the
# interface can be rendered by something other than the application -- which is
# what makes headless GUI tests possible at all. ax310_app becomes a main() that
# links it.
add_library(ax310_gui STATIC
    app/ButtonShortcuts.cpp
    app/ButtonShortcuts.hpp
    app/DesktopApplications.cpp
    app/DesktopApplications.hpp
    app/DeviceBridge.cpp
    app/DeviceBridge.hpp
    app/Settings.cpp
    app/Settings.hpp
)

target_link_libraries(ax310_gui PUBLIC
    ax310
    Qt6::Core
    Qt6::Gui
    Qt6::Qml
    Qt6::Quick
    Qt6::Concurrent
)

set_target_properties(ax310_gui PROPERTIES
    AUTOMOC ON
    AUTOUIC ON
    AUTORCC ON
    POSITION_INDEPENDENT_CODE ON
)

# Theme.qml is a singleton; without this the QML engine will not treat it as one.
set_source_files_properties(gui/Theme.qml PROPERTIES QT_QML_SINGLETON_TYPE TRUE)

qt_add_qml_module(ax310_gui
    URI "AX310.App"
    VERSION 1.0
    # The engine searches :/qt/qml for compiled-in modules. Left at the default
    # the resources land at :/AX310/App and whether the module resolves comes down
    # to the Qt version -- it did locally on 6.11 and did not in CI on 6.10, with
    # "module AX310.App is not installed" at every import.
    RESOURCE_PREFIX "/qt/qml"
    # No plugin, because there is nothing for one to do: every type in this module
    # is a QML file, and the only C++ object the interface uses is a context
    # property. A plugin would exist solely to be loaded, and loading it out of a
    # static library is what broke in CI.
    NO_PLUGIN
    QML_FILES
        gui/Theme.qml
        gui/RingGauge.qml
        gui/ParamSlider.qml
        gui/ActionTile.qml
        gui/ButtonEditor.qml
        gui/MixerView.qml
        gui/EffectsView.qml
        gui/Main.qml
        gui/ScreenUI.qml
    # Bundled because the panel is rendered to a JPEG and pushed to hardware: its
    # appearance cannot depend on what a host machine happens to have installed.
    # The Nerd Font is subset from 2.2 MB a weight to under 80 KB -- it keeps the
    # Latin set and the six icons the interface draws, and drops several thousand
    # glyphs for tools this project will never mention.
    RESOURCES
        gui/fonts/BarlowCondensed-SemiBold.ttf
        gui/fonts/BarlowCondensed-Bold.ttf
        gui/fonts/JetBrainsMonoNF-Regular.ttf
        gui/fonts/JetBrainsMonoNF-Medium.ttf
        gui/fonts/JetBrainsMonoNF-Bold.ttf
)

# Regenerates the screenshots in README.md. Renders the same QML the application
# does, with no deck and no display, so the documentation can be brought back into
# agreement with the interface by anyone with a checkout.
add_executable(ax310_screenshot app/Screenshot.cpp)
target_link_libraries(ax310_screenshot PRIVATE ax310_gui)
ax310_place_runtime_dlls(ax310_screenshot)
set_target_properties(ax310_screenshot PROPERTIES AUTOMOC ON)

add_executable(ax310_app app/main.cpp)
target_link_libraries(ax310_app PRIVATE ax310_gui Qt6::Network Qt6::Widgets)
ax310_place_runtime_dlls(ax310_app)
set_target_properties(ax310_app PROPERTIES AUTOMOC ON)


# Qt generates the QML cache loader, and at -O3 GCC reports a -Wnull-dereference
# false positive inside QHash from it. It is generated code we neither wrote nor
# can fix, so it alone is exempt from -Werror; every first-party source is not.
if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
    set_source_files_properties(
        "${CMAKE_CURRENT_BINARY_DIR}/.rcc/qmlcache/ax310_gui_qmlcache_loader.cpp"
        TARGET_DIRECTORY ax310_gui
        PROPERTIES COMPILE_OPTIONS "-Wno-error=null-dereference"
    )
endif()

# Headless rendering tests. The interface is driven by a scripted FakeHidTransport
# rather than a deck, so the whole path from wire bytes to pixels runs with no
# hardware attached -- which is the only way the rendering gets checked when the
# machine with the deck on it is not available.
if(AX310_BUILD_TESTS)
    add_executable(ax310_gui_test
        app/ButtonShortcuts_test.cpp
        app/DesktopApplications_test.cpp
        app/DeviceBridge_test.cpp
        app/GuiRender_test.cpp
        app/GuiTestMain.cpp
        app/Settings_test.cpp
    )

    target_link_libraries(ax310_gui_test PRIVATE ax310_gui Catch2::Catch2)
    target_include_directories(ax310_gui_test PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/tests")

    # Through a generated header rather than a compile definition: a path quoted
    # on a command line has to survive whatever the toolchain does with quoting,
    # and the native and cross MSVC drivers disagreed about it.
    #
    # Beside the target rather than inside a preset's branch. The test main
    # includes it unconditionally, so a configuration that builds that file has
    # to have it -- and TSan, which registers no CTest entries and so skips the
    # block below, builds it too.
    set(AX310_BUNDLED_FONT_DIR "${CMAKE_CURRENT_SOURCE_DIR}/gui/fonts")
    configure_file(app/BundledFonts.hpp.in
                   "${CMAKE_CURRENT_BINARY_DIR}/generated/BundledFonts.hpp" @ONLY)
    target_include_directories(ax310_gui_test PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/generated")
    set_target_properties(ax310_gui_test PROPERTIES AUTOMOC ON)

    # Built under every preset, but registered with CTest under all but TSan.
    #
    # ThreadSanitizer reports a data race between the main thread and Qt's own
    # QQmlThread on every one of these -- a Qt-internal allocation freed on
    # another Qt thread, with no frame of ours anywhere in the trace. TSan cannot
    # see the synchronisation inside a Qt that was not itself built instrumented,
    # so these are artefacts of the tooling rather than findings, and scoring them
    # as failures would teach everyone to ignore a red TSan run.
    #
    # Our own threading is still covered there: the driver's tests exercise the
    # write mutex and the poll loop and they do run under TSan. And the GUI tests
    # still run under ASan and UBSan, which do not have this blind spot.
    if(ENABLE_SANITIZER_THREAD)
        message(STATUS "ax310_gui_test builds but is not run under TSan; Qt is not instrumented")
    else()
        include(Catch)
        # DL_PATHS is not decoration on Windows. catch_discover_tests runs the
        # binary with --list-tests at BUILD time to enumerate the cases, and this
        # one links Qt -- so without the directory holding Qt6Core.dll on the
        # search path the build fails at 0xc0000135, STATUS_DLL_NOT_FOUND, with
        # no output and nothing naming Qt. It is ignored where it is not needed.
        # The fonts this project bundles, as a path the test binary can hand to
        # Qt on a platform whose font database is otherwise empty.

        ax310_place_runtime_dlls(ax310_gui_test)
        catch_discover_tests(ax310_gui_test
            PROPERTIES SKIP_RETURN_CODE 4
            DL_PATHS "$<TARGET_FILE_DIR:Qt6::Core>")

        # Our own headers go first, and .clang-format is what decides that. It
        # arrived from another project naming that project's libraries, so
        # <ax310/...> matched nothing and sorted last -- and clang-format moved
        # this project's headers to the bottom of every file it touched, one at a
        # time, until somebody noticed in review. This is what notices now.
        # Registered off Windows only. This checks the repository's source, so one
        # platform checking it is enough -- and Windows would use whichever
        # clang-format it finds first, which is the one bundled with Visual
        # Studio. A different version formats differently, so it would report
        # files as wrong that are not.
        if(NOT WIN32)
            add_test(NAME "includes are ordered the way .clang-format says"
                     COMMAND "${CMAKE_COMMAND}" -E env python3
                             "${PROJECT_SOURCE_DIR}/scripts/check-include-order.py")
            set_tests_properties("includes are ordered the way .clang-format says"
                                 PROPERTIES SKIP_RETURN_CODE 4)
        endif()

        # Comments that narrate the code's own history go stale in a way nothing
        # detects, because they were never true of the code in front of you. A
        # written convention did not stop this project growing several; this does.
        # Unlike its sibling it invokes nothing external, so it runs everywhere and
        # has no skip path.
        add_test(NAME "comments say what the code is, not what it was"
                 COMMAND "${CMAKE_COMMAND}" -E env python3
                         "${PROJECT_SOURCE_DIR}/scripts/check-comment-history.py")

        # Answering --help must cost nothing and touch nothing.
        #
        # Qt's QCommandLineParser::process() prints the help and calls ::exit(),
        # which never runs ~QGuiApplication -- and so never releases the platform
        # theme the desktop environment loaded during construction. That turns the
        # most harmless command the program has into a LeakSanitizer report. Under
        # a sanitised preset this fails if process() comes back; elsewhere it still
        # checks that --help answers with no display attached.
        #
        # The second half of the regex is about the deck rather than the leak: a
        # question asked on the command line must not open the hardware, and the
        # driver announces it by name when it does. That half can only fire on a
        # machine with a deck attached, which is exactly where it matters.
        #
        # It is the exit code that carries the verdict, so this deliberately does
        # not set PASS_REGULAR_EXPRESSION: that property makes CTest ignore the
        # return code, which is the one thing here worth reading.
        add_test(NAME "asking for help is not a leak" COMMAND ax310_app --help)
        set_tests_properties("asking for help is not a leak" PROPERTIES
            ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
            FAIL_REGULAR_EXPRESSION "Sanitizer;Opened AX310")

        # A command line this program will not run has to say so.
        #
        # Qt's parser collects anything that is not an option as a positional
        # argument and reports nothing at all about it, so without the check this
        # guards, `ax310_app garbage` opens the deck and starts a session without
        # a word -- a misspelt option reaching the hardware. Both halves are
        # checked here: the message, and the
        # refusal. If the check regresses the binary starts the interface instead
        # and never returns, which the timeout scores as the failure it is.
        add_test(NAME "an argument that is not an option is refused, out loud"
                 COMMAND ax310_app garbage)
        set_tests_properties("an argument that is not an option is refused, out loud" PROPERTIES
            ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
            TIMEOUT 30
            PASS_REGULAR_EXPRESSION "error: Unexpected argument 'garbage'."
            FAIL_REGULAR_EXPRESSION "Sanitizer;Opened AX310")

        # A second run of the same binary, against a real windowing system.
        #
        # Everything above runs offscreen, which is what lets it work on a machine
        # with no screen -- and an offscreen window is not the thing the deck's
        # panel is. That one is created on a real compositor and never mapped, and
        # grabbing it repeatedly is where components have twice behaved
        # differently: first drawing nothing after the first grab, then taking a
        # new geometry and keeping an old colour. Both went to the hardware while
        # the whole suite was green.
        #
        # It skips itself where there is no display, which includes CI. Leak
        # detection is off for it alone: it brings up the GL driver, Wayland and
        # DBus, and LeakSanitizer reports 25 kB across those with no frame of ours
        # in any trace. The other sanitiser checks still apply.
        add_test(NAME "the deck's frames keep their arcs (native backend)"
                 COMMAND ax310_gui_test "[native]")
        set_tests_properties("the deck's frames keep their arcs (native backend)" PROPERTIES
            ENVIRONMENT "AX310_TEST_NATIVE_BACKEND=1;ASAN_OPTIONS=detect_leaks=0"
            SKIP_RETURN_CODE 4)
    endif()

endif()

cmake_minimum_required(VERSION 3.21)

project(
        YaMusic
        VERSION 1.0.39
        LANGUAGES CXX
)
message(STATUS "YaMusic source version: ${PROJECT_VERSION}")

# Пути в file(GET_RUNTIME_DEPENDENCIES) нормализуются до подстановки в
# POST_EXCLUDE_REGEXES — иначе на Windows исключения по System32 не
# срабатывают из-за обратных слешей.
if(POLICY CMP0207)
    cmake_policy(SET CMP0207 NEW)
endif()


# =============================================================
# Project settings
# =============================================================

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
include(cmake/SanitizerProfile.cmake)
option(YAMUSIC_STANDALONE_TESTS "Build only Qt-free regression tests" OFF)
if(YAMUSIC_STANDALONE_TESTS)
  include(cmake/StandaloneTests.cmake)
  return()
endif()

if(WIN32)
    enable_language(RC)
endif()
if(APPLE)
    enable_language(OBJCXX)
endif()

# =============================================================
# Qt
# =============================================================

find_package(
        Qt6 6.9
        REQUIRED COMPONENTS
        Quick
        Gui
        Network
        Multimedia
)

if(UNIX AND NOT APPLE)

    find_package(
            Qt6 6.9
            REQUIRED COMPONENTS
            DBus
    )

endif()

# Каталог модулей CMake (включая FindTagLib.cmake) — объявляем до
# find_package(TagLib), чтобы модуль был найден по имени.
list(PREPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")

# TagLib — запись тегов и вложенного артворка в скачанные файлы.
find_package(TagLib REQUIRED)

qt_standard_project_setup(REQUIRES 6.9)

# =============================================================
# Paths
# =============================================================

set(YAMUSIC_ROOT
        "${CMAKE_CURRENT_SOURCE_DIR}"
)

set(YAMUSIC_QML_ROOT
        "${YAMUSIC_ROOT}/qml"
)

set(YAMUSIC_DATA_ROOT
        "${YAMUSIC_ROOT}/data"
)

set(YAMUSIC_RESOURCES_ROOT
        "${YAMUSIC_ROOT}/resources"
)

# =============================================================
# Icons
# =============================================================

set(YAMUSIC_ICON_ICNS
        "${YAMUSIC_RESOURCES_ROOT}/YaMusic.icns"
)

set(YAMUSIC_ICON_ICO
        "${YAMUSIC_RESOURCES_ROOT}/YaMusic.ico"
)

set(YAMUSIC_ICON_SVG
        "${YAMUSIC_RESOURCES_ROOT}/YaMusic.svg"
)

# =============================================================
# Windows icon resource
# =============================================================

if(WIN32)
    if(NOT EXISTS "${YAMUSIC_ICON_ICO}")
        message(FATAL_ERROR "Application icon missing: ${YAMUSIC_ICON_ICO}")
    endif()
    set(YAMUSIC_RC "${CMAKE_CURRENT_BINARY_DIR}/YaMusic.rc")
    configure_file("${CMAKE_CURRENT_SOURCE_DIR}/packaging/windows/YaMusic.rc.in" "${YAMUSIC_RC}" @ONLY)
    set_source_files_properties("${YAMUSIC_RC}" PROPERTIES
        OBJECT_DEPENDS "${YAMUSIC_ICON_ICO}")
endif()

# =============================================================
# macOS icon
# =============================================================

if(APPLE AND EXISTS "${YAMUSIC_ICON_ICNS}")

    set_source_files_properties(
            "${YAMUSIC_ICON_ICNS}"
            PROPERTIES
            MACOSX_PACKAGE_LOCATION
            "Resources"
    )

endif()

# =============================================================
# C++ sources
# =============================================================

set(
        YAMUSIC_SOURCES

        main.cpp

        # Core
        src/Core/AppController.cpp
        src/Core/AppController+Catalog.cpp
        src/Core/AppController+Library.cpp
        src/Core/AppController+Personal.cpp
        src/Core/AppController+Playback.cpp
        src/Core/AppController+Search.cpp
        src/Core/AppController+Selection.cpp
        src/Core/AudioQualityController.cpp

        src/Core/AlbumController.cpp
        src/Core/ArtistController.cpp
        src/Core/AccentController.cpp
        src/Core/CrashReporter.cpp
        src/Core/CoverCacheController.cpp
        src/Core/CoverDiskCache.cpp
        src/Core/GenreController.cpp
        src/Core/StationsController.cpp
        src/Core/LibraryController.cpp
        src/Core/LyricsController.cpp
        src/Core/PersonalController.cpp
        src/Core/PersonalController+MyWave.cpp
        src/Core/PersonalController+Playback.cpp
        src/Core/PersonalController+RecentlyPlayed.cpp
        src/Core/PersonalController+Recommendations.cpp
        src/Core/PlayerAccentService.cpp
        src/Core/SearchController.cpp
        src/Core/AuthController.cpp
        src/Core/ThemeController.cpp
        src/Core/PlaybackSettingsController.cpp
        src/Core/PreloadController.cpp
        src/Core/UpdateController.cpp
        src/Core/StatsController.cpp

        # Models
        src/Models/Account.cpp
        src/Models/PersonalPlaylist.cpp
        src/Models/Playlist.cpp
        src/Models/Track.cpp

        # Download
        src/Download/DownloadService.cpp
        src/Download/TagWriter.cpp

        # Crash (отчёты о падениях)
        src/Crash/CrashHandler.cpp

        # Player / playback
        src/Player/PlayerService.cpp
        src/Player/StreamProxy.cpp
        src/Player/TrackCache.cpp
        src/Playback/PlaybackController.cpp
        src/Playback/Preloader.cpp

        # Queue
        src/Queue/QueueService.cpp

        # Media Controls (base + factory)
        src/MediaControls/SystemMediaControls.cpp
        src/MediaControls/MediaControlsFactory.cpp

        # Yandex
        src/Yandex/AccountParser.cpp
        src/Yandex/Parsers.cpp
        src/Yandex/YandexClient.cpp
        src/Yandex/YandexServiceBase.cpp

        # Yandex Account
        src/Yandex/Account/AccountService.cpp

        # Yandex Auth
        src/Yandex/Auth/YandexAuth.cpp
        src/Yandex/Auth/YandexTokenStorage.cpp

        # Yandex Catalog
        src/Yandex/Catalog/AlbumModel.cpp
        src/Yandex/Catalog/AlbumService.cpp
        src/Yandex/Catalog/AiService.cpp
        src/Yandex/Catalog/AiTopCache.h
        src/Yandex/Catalog/ArtistAlbumsModel.cpp
        src/Yandex/Catalog/ArtistModel.cpp
        src/Yandex/Catalog/ArtistService.cpp
        src/Yandex/Catalog/CoverImageProvider.cpp
        src/Yandex/Catalog/CensorService.cpp
        src/Yandex/Catalog/GeniusLyrics.cpp
        src/Yandex/Catalog/GenreModel.cpp
        src/Yandex/Catalog/GenreService.cpp
        src/Yandex/Catalog/SearchModel.cpp
        src/Yandex/Catalog/SearchParser.cpp
        src/Yandex/Catalog/SearchResult.cpp
        src/Yandex/Catalog/SearchService.cpp
        src/Yandex/Catalog/SearchAlbumsModel.cpp
        src/Yandex/Catalog/SearchArtistsModel.cpp
        src/Yandex/Catalog/SearchPlaylistsModel.cpp
        src/Yandex/Catalog/SimilarArtistsModel.cpp
        src/Yandex/Catalog/SimilarTracksModel.cpp
        src/Yandex/Catalog/StationService.cpp
        src/Yandex/Catalog/GenreStationModel.cpp
        src/Yandex/Catalog/TrackListModelBase.cpp
        src/Yandex/Catalog/TrackService.cpp

        # Yandex Personal
        src/Yandex/Personal/LibraryPlaylistsModel.cpp
        src/Yandex/Personal/LikedAlbumsModel.cpp
        src/Yandex/Personal/LikedArtistsModel.cpp
        src/Yandex/Personal/LikedTracksModel.cpp
        src/Yandex/Personal/LikesService.cpp
        src/Yandex/Personal/MyWaveModel.cpp
        src/Yandex/Personal/NewPlaylistsService.cpp
        src/Yandex/Personal/PersonalLanding.cpp
        src/Yandex/Personal/PersonalPlaylistsModel.cpp
        src/Yandex/Personal/PlaylistModel.cpp
        src/Yandex/Personal/PlaylistService.cpp
        src/Yandex/Personal/RecentListeningModel.cpp
        src/Yandex/Personal/RecentListeningService.cpp
        src/Yandex/Personal/YandexPersonal.cpp

        # Ynison (история прослушивания)
        src/Ynison/WebSocketClient.cpp
        src/Ynison/YnisonClient.cpp
        src/Ynison/YnisonReporter.cpp

        # Update (обновление приложения)
        src/Update/UpdateChecker.cpp
        src/Update/UpdateInstaller.cpp
)

# =============================================================
# Platform-specific sources
# =============================================================

if(APPLE)

    list(
            APPEND YAMUSIC_SOURCES
            src/MediaControls/MediaControlsMacOS.mm
    )

    set_source_files_properties(
            src/MediaControls/MediaControlsMacOS.mm
            PROPERTIES
            LANGUAGE
            OBJCXX
    )

endif()

if(UNIX AND NOT APPLE)

    list(
            APPEND YAMUSIC_SOURCES
            src/MediaControls/MediaControlsMPRIS.cpp
    )

endif()

if(WIN32)

    list(
            APPEND YAMUSIC_SOURCES
            src/MediaControls/MediaControlsSMTC.cpp
    )

    # C++/WinRT (winrt/*.h) is required for full SMTC and only
    # available when targeting the Windows SDK (MSVC, not MinGW).
    # The projection headers live in the SDK's cppwinrt subfolder,
    # which is NOT in the default INCLUDE path.
    find_path(CPPWINRT_INCLUDE_DIR
        NAMES "winrt/Windows.Media.SystemMediaTransportControls.h"
        HINTS
            "$ENV{WindowsSdkDir}Include/$ENV{WindowsSDKVersion}cppwinrt"
    )

    # Fallback: заголовки лежат в Include/<версия>/cppwinrt. Берём самую
    # новую версию SDK, чтобы не зависеть от WindowsSdkDir/WindowsSDKVersion
    # (в обычной VS/Qt Creator-сборке они не всегда выставлены).
    if(NOT CPPWINRT_INCLUDE_DIR)
        set(_yamusic_cppwinrt_patterns)
        if(DEFINED ENV{WindowsSdkDir} AND NOT "$ENV{WindowsSdkDir}" STREQUAL "")
            list(APPEND _yamusic_cppwinrt_patterns
                "$ENV{WindowsSdkDir}Include/*/cppwinrt")
        endif()
        list(APPEND _yamusic_cppwinrt_patterns
            "C:/Program Files (x86)/Windows Kits/10/Include/*/cppwinrt"
            "C:/Program Files/Windows Kits/10/Include/*/cppwinrt")
        file(GLOB _yamusic_cppwinrt_dirs ${_yamusic_cppwinrt_patterns})
        list(SORT _yamusic_cppwinrt_dirs)
        list(REVERSE _yamusic_cppwinrt_dirs)
        foreach(_candidate IN LISTS _yamusic_cppwinrt_dirs)
            if(EXISTS "${_candidate}/winrt/Windows.Media.SystemMediaTransportControls.h")
                set(CPPWINRT_INCLUDE_DIR "${_candidate}")
                break()
            endif()
        endforeach()
    endif()

    if(NOT CPPWINRT_INCLUDE_DIR)
        message(STATUS "C++/WinRT headers not found - using Win32 global media hotkeys")
    endif()

endif()

# =============================================================
# Executable
# =============================================================

qt_add_executable(
        appYaMusic
        ${YAMUSIC_SOURCES}
)

# Версия приложения из project(): её читает апдейтер, чтобы сравнивать
# с версиями релизов на GitHub.
target_compile_definitions(
        appYaMusic
        PRIVATE
        YAMUSIC_VERSION="${PROJECT_VERSION}"
)

# The portable launcher is a plain Win32 executable with no Qt dependency.
option(YAMUSIC_PORTABLE_LAUNCHER "Build standalone grouped-package launcher" OFF)
if(WIN32 AND MINGW AND YAMUSIC_PORTABLE_LAUNCHER)
    add_executable(YaMusicLauncher WIN32 packaging/windows/portable_launcher.cpp)
    target_compile_features(YaMusicLauncher PRIVATE cxx_std_20)
    set_target_properties(YaMusicLauncher PROPERTIES AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)
    target_link_options(YaMusicLauncher PRIVATE -municode -static -static-libgcc -static-libstdc++)
    if(EXISTS "${YAMUSIC_RC}")
        target_sources(YaMusicLauncher PRIVATE "${YAMUSIC_RC}")
    endif()
endif()

# =============================================================
# Platform resources
# =============================================================

if(WIN32 AND EXISTS "${YAMUSIC_RC}")

    target_sources(
            appYaMusic
            PRIVATE
            "${YAMUSIC_RC}"
    )

endif()

if(WIN32)
    target_link_libraries(appYaMusic PRIVATE user32 ole32)
endif()

if(WIN32 AND NOT MINGW AND CPPWINRT_INCLUDE_DIR)

    target_compile_definitions(
            appYaMusic
            PRIVATE
            YAMUSIC_HAS_CPPWINRT=1
    )

    target_include_directories(
            appYaMusic
            PRIVATE
            "${CPPWINRT_INCLUDE_DIR}"
    )

    target_link_libraries(
            appYaMusic
            PRIVATE
            windowsapp
    )

endif()

if(APPLE AND EXISTS "${YAMUSIC_ICON_ICNS}")

    target_sources(
            appYaMusic
            PRIVATE
            "${YAMUSIC_ICON_ICNS}"
    )

endif()

# =============================================================
# QML files
#
# Main.qml is located in the project root and is part of
# YAMUSIC_QML_FILES; its QT_RESOURCE_ALIAS ("Main.qml") is
# assigned by the alias loop below.
# =============================================================

set(
        YAMUSIC_QML_FILES

        # Main
        "${YAMUSIC_ROOT}/Main.qml"

        # Components
        "${YAMUSIC_QML_ROOT}/Components/SearchBar.qml"
        "${YAMUSIC_QML_ROOT}/Components/Sidebar.qml"
        "${YAMUSIC_QML_ROOT}/Components/StatusBar.qml"
        "${YAMUSIC_QML_ROOT}/Components/NowPlayingBar.qml"
        "${YAMUSIC_QML_ROOT}/Components/EntityLink.qml"
        "${YAMUSIC_QML_ROOT}/Components/ArtistLinks.qml"
        "${YAMUSIC_QML_ROOT}/Components/ExpandedNowPlaying.qml"
        "${YAMUSIC_QML_ROOT}/Components/LyricsView.qml"
        "${YAMUSIC_QML_ROOT}/Components/TrackRow.qml"
        "${YAMUSIC_QML_ROOT}/Components/FollowTrackList.qml"
        "${YAMUSIC_QML_ROOT}/Components/TrackContextMenu.qml"
        "${YAMUSIC_QML_ROOT}/Components/AiCurrentTrackActions.qml"
        "${YAMUSIC_QML_ROOT}/Components/Badge.qml"
        "${YAMUSIC_QML_ROOT}/Components/Icon.qml"
        "${YAMUSIC_QML_ROOT}/Components/ModernButton.qml"
        "${YAMUSIC_QML_ROOT}/Components/ModernCheckBox.qml"
        "${YAMUSIC_QML_ROOT}/Components/ModernComboBox.qml"
        "${YAMUSIC_QML_ROOT}/Components/ModernTextField.qml"
        "${YAMUSIC_QML_ROOT}/Components/ModernSlider.qml"
        "${YAMUSIC_QML_ROOT}/Components/ModernDialog.qml"
        "${YAMUSIC_QML_ROOT}/Components/RenamePlaylistDialog.qml"
        "${YAMUSIC_QML_ROOT}/Components/ModernMenu.qml"
        "${YAMUSIC_QML_ROOT}/Components/ModernMenuItem.qml"
        "${YAMUSIC_QML_ROOT}/Components/PlayerTip.qml"
        "${YAMUSIC_QML_ROOT}/Components/PlaylistCard.qml"
        "${YAMUSIC_QML_ROOT}/Components/PlaylistPicker.qml"
        "${YAMUSIC_QML_ROOT}/Components/UpdateDialog.qml"
        "${YAMUSIC_QML_ROOT}/Components/CrashReportsDialog.qml"
        "${YAMUSIC_QML_ROOT}/Components/MiniPlayer.qml"
        "${YAMUSIC_QML_ROOT}/Components/AnalogLevelMeter.qml"
        "${YAMUSIC_QML_ROOT}/Components/PlayerWindow.qml"

        # Pages
        "${YAMUSIC_QML_ROOT}/Pages/ReleasesPage.qml"
        "${YAMUSIC_QML_ROOT}/Pages/StationPage.qml"
        "${YAMUSIC_QML_ROOT}/Pages/HomePage.qml"
        "${YAMUSIC_QML_ROOT}/Pages/LocalMusicPage.qml"
        "${YAMUSIC_QML_ROOT}/Pages/SettingsPage.qml"
        "${YAMUSIC_QML_ROOT}/Pages/HelpContent.qml"
        "${YAMUSIC_QML_ROOT}/Pages/SearchPage.qml"
        "${YAMUSIC_QML_ROOT}/Pages/MyWavePage.qml"
        "${YAMUSIC_QML_ROOT}/Pages/LibraryPage.qml"
        "${YAMUSIC_QML_ROOT}/Pages/AlbumPage.qml"
        "${YAMUSIC_QML_ROOT}/Pages/ArtistPage.qml"
        "${YAMUSIC_QML_ROOT}/Pages/PlaylistPage.qml"
        "${YAMUSIC_QML_ROOT}/Pages/PlaylistsPage.qml"
        "${YAMUSIC_QML_ROOT}/Pages/GenresPage.qml"
        "${YAMUSIC_QML_ROOT}/Pages/GenrePage.qml"
        "${YAMUSIC_QML_ROOT}/Pages/SportPage.qml"
        "${YAMUSIC_QML_ROOT}/Pages/StationsPage.qml"
        "${YAMUSIC_QML_ROOT}/Pages/PodcastsPage.qml"
        "${YAMUSIC_QML_ROOT}/Pages/LoginPage.qml"
        "${YAMUSIC_QML_ROOT}/Pages/StatisticsPage.qml"

        # Home
        "${YAMUSIC_QML_ROOT}/Home/PersonalPlaylistsSection.qml"
        "${YAMUSIC_QML_ROOT}/Home/PlaylistView.qml"

        # My Wave
        "${YAMUSIC_QML_ROOT}/MyWave/MyWaveSection.qml"

        # Context
        "${YAMUSIC_QML_ROOT}/Context/ContextPanelArtist.qml"
        "${YAMUSIC_QML_ROOT}/Context/ContextPanelAlbum.qml"
        "${YAMUSIC_QML_ROOT}/Context/ContextPanelLibrary.qml"
        "${YAMUSIC_QML_ROOT}/Context/ContextPanelPlaylist.qml"

        # Layout
        "${YAMUSIC_QML_ROOT}/Layout/ContextPanel.qml"
        "${YAMUSIC_QML_ROOT}/Layout/MainLayout.qml"
        "${YAMUSIC_QML_ROOT}/Layout/TopBar.qml"
        "${YAMUSIC_QML_ROOT}/Layout/NavigationController.qml"

        # Theme
        "${YAMUSIC_QML_ROOT}/Theme/AppTheme.qml"
)

# =============================================================
# QML resource aliases
#
# Алиас каждого QML-файла равен его пути относительно каталога
# qml/ (например "Components/SearchBar.qml"). Main.qml лежит в
# корне проекта, поэтому его алиас — просто "Main.qml".
# Раньше это задавалось 43 ручными блоками
# set_source_files_properties — теперь один цикл, и новый
# QML-файл достаточно добавить в YAMUSIC_QML_FILES.
# =============================================================

foreach(qml_file IN LISTS YAMUSIC_QML_FILES)
    if(qml_file STREQUAL "${YAMUSIC_ROOT}/Main.qml")
        set(qml_alias "Main.qml")
    else()
        file(RELATIVE_PATH qml_alias "${YAMUSIC_QML_ROOT}" "${qml_file}")
    endif()
    set_source_files_properties(
            "${qml_file}"
            PROPERTIES
            QT_RESOURCE_ALIAS
            "${qml_alias}"
    )
endforeach()

# Singleton-метка — единственное свойство, которое цикл не задаёт.
set_source_files_properties(
        "${YAMUSIC_QML_ROOT}/Theme/AppTheme.qml"
        PROPERTIES
        QT_QML_SINGLETON_TYPE TRUE
)

# =============================================================
# CSV resource
# =============================================================

set(
        YAMUSIC_GENRE_PLAYLISTS_CSV
        "${YAMUSIC_DATA_ROOT}/genre_playlists.csv"
)

set_source_files_properties(
        "${YAMUSIC_GENRE_PLAYLISTS_CSV}"
        PROPERTIES
        QT_RESOURCE_ALIAS
        "genre_playlists.csv"
)

# =============================================================
# QML module
# =============================================================

qt_add_qml_module(
        appYaMusic

        URI
        YaMusic

        VERSION
        1.0

        RESOURCE_PREFIX
        "/qt/qml"

        RESOURCES
        "${YAMUSIC_GENRE_PLAYLISTS_CSV}"

        QML_FILES
        ${YAMUSIC_QML_FILES}
)

# Explicit window/taskbar icon; the same artwork is embedded in the Windows PE.
qt_add_resources(appYaMusic "application_icon"
    PREFIX "/yamusic/branding"
    BASE "${CMAKE_CURRENT_SOURCE_DIR}/resources"
    FILES "${CMAKE_CURRENT_SOURCE_DIR}/resources/YaMusic.png")

# Embedded notification, usable without external MP3/WAV files.
qt_add_resources(appYaMusic "mp3_warning"
    PREFIX "/yamusic/notifications"
    BASE "${CMAKE_CURRENT_SOURCE_DIR}/resources"
    FILES "${CMAKE_CURRENT_SOURCE_DIR}/resources/mp3-warning.wav")

# =============================================================
# Output name
# =============================================================

if(UNIX AND NOT APPLE)

    set(
            YAMUSIC_OUTPUT_NAME
            "yamusic"
    )

else()

    set(
            YAMUSIC_OUTPUT_NAME
            "YaMusic"
    )

endif()

# =============================================================
# Target properties
# =============================================================

set_target_properties(
        appYaMusic
        PROPERTIES

        OUTPUT_NAME
        "${YAMUSIC_OUTPUT_NAME}"

        MACOSX_BUNDLE
        TRUE

        MACOSX_BUNDLE_BUNDLE_NAME
        "YaMusic"

        MACOSX_BUNDLE_BUNDLE_VERSION
        "${PROJECT_VERSION}"

        MACOSX_BUNDLE_SHORT_VERSION_STRING
        "${PROJECT_VERSION_MAJOR}.${PROJECT_VERSION_MINOR}"

        MACOSX_BUNDLE_GUI_IDENTIFIER
        "ru.yandex.yamusic"

        WIN32_EXECUTABLE
        TRUE
)

# =============================================================
# macOS bundle icon
# =============================================================

if(APPLE AND EXISTS "${YAMUSIC_ICON_ICNS}")

    set_target_properties(
            appYaMusic
            PROPERTIES

            MACOSX_BUNDLE_ICON_FILE
            "YaMusic.icns"
    )

endif()

# =============================================================
# Libraries
# =============================================================

target_link_libraries(
        appYaMusic
        PRIVATE

        Qt6::Quick
        Qt6::Gui
        Qt6::Network
        Qt6::Multimedia

        TagLib::TagLib
)

# =============================================================
# Platform-specific libraries
# =============================================================

if(APPLE)

    target_link_libraries(
            appYaMusic
            PRIVATE
            "-framework MediaPlayer"
            "-framework Cocoa"
    )

endif()

if(UNIX AND NOT APPLE)

    target_link_libraries(
            appYaMusic
            PRIVATE
            Qt6::DBus
    )

endif()

# =============================================================
# Install target
# =============================================================

set(
        YAMUSIC_RUNTIME_DESTINATION
        bin
)

if(WIN32)

    # windeployqt копирует только Qt: сторонние DLL (tag.dll из TagLib и его
    # zlib — z.dll) в portable-сборку не попадают, и приложение на чистой
    # машине не стартует. Ставим их вместе с exe, разрешая зависимости по
    # каталогу сборки (там CMake уже разложил DLL) и по bin из vcpkg.
    set(
            YAMUSIC_RUNTIME_DEPENDENCY_DIRS
            "$<TARGET_FILE_DIR:appYaMusic>"
    )

    if(TagLib_RUNTIME_DIR)
        list(APPEND YAMUSIC_RUNTIME_DEPENDENCY_DIRS "${TagLib_RUNTIME_DIR}")
    endif()

    install(
            TARGETS
            appYaMusic

            RUNTIME_DEPENDENCIES
            DIRECTORIES
            ${YAMUSIC_RUNTIME_DEPENDENCY_DIRS}
            PRE_EXCLUDE_REGEXES
            "api-ms-"
            "ext-ms-"
            ".*[Qq][Tt]6.*\\.dll"
            POST_EXCLUDE_REGEXES
            ".*[Ss]ystem32[/\\\\].*"
            ".*[Ww][Ii][Nn][Dd][Oo][Ww][Ss][/\\\\][Ss][Yy][Ss][Ww][Oo][Ww]64[/\\\\].*"

            RUNTIME
            DESTINATION
            "${YAMUSIC_RUNTIME_DESTINATION}"
    )

else()

    install(
            TARGETS
            appYaMusic

            BUNDLE
            DESTINATION
            .

            RUNTIME
            DESTINATION
            "${YAMUSIC_RUNTIME_DESTINATION}"
    )

endif()

# =============================================================
# Linux desktop entry and icon
# =============================================================

if(UNIX AND NOT APPLE)

    set(
            YAMUSIC_DESKTOP_FILE
            "${CMAKE_CURRENT_BINARY_DIR}/YaMusic.desktop"
    )

    file(
            WRITE
            "${YAMUSIC_DESKTOP_FILE}"

            "[Desktop Entry]\n"
            "Type=Application\n"
            "Name=YaMusic\n"
            "Comment=Yandex Music desktop client\n"
            "Exec=yamusic\n"
            "Icon=yamusic\n"
            "Terminal=false\n"
            "Categories=AudioVideo;Audio;Music;\n"
    )

    install(
            FILES
            "${YAMUSIC_DESKTOP_FILE}"

            DESTINATION
            share/applications
    )

    # =========================================================
    # Linux icon
    # =========================================================

    if(EXISTS "${YAMUSIC_ICON_SVG}")

        install(
                FILES
                "${YAMUSIC_ICON_SVG}"

                DESTINATION
                share/icons/hicolor/scalable/apps

                RENAME
                yamusic.svg
        )

    endif()

endif()

# =============================================================
# Qt deployment
#
# Qt libraries, plugins and QML modules are copied into
# the installation tree so the user does not need Qt installed.
# =============================================================

# OFF — для пакетов, где Qt даёт окружение сборки (NixOS: префикс установки
# в read-only /nix/store, плагины и QML-импорты приходят из wrapQtAppsHook).
option(
        BUILD_WITH_QT_DEPLOYMENT
        "Копировать Qt в каталог установки (библиотеки, плагины, QML)"
        ON
)

if(UNIX AND NOT APPLE AND BUILD_WITH_QT_DEPLOYMENT)
  # Linux: свой deploy-скрипт вместо qt_generate_deploy_qml_app_script.
  # Пропускаем установку переводов. В CI (Qt 6.9.0) опций
  # EXCLUDE_PLUGIN_TYPES/EXCLUDE_PLUGINS нет, а qt6ct-плагин туда не входит,
  # поэтому генерируем опцию исключения только если qt6ct реально установлен
  # в этом окружении (иначе локальный плагин бандлится и падает на RPATH).
  set(YAMUSIC_EXCLUDE_QT6CT "")

  find_file(YAMUSIC_QT6CT_PLUGIN
          libqt6ct.so
          HINTS
          "${CMAKE_PREFIX_PATH}/lib/qt6/plugins/platformthemes"
          "/usr/lib/qt6/plugins/platformthemes"
          "/usr/lib/x86_64-linux-gnu/qt6/plugins/platformthemes"
          "/usr/local/qt6/plugins/platformthemes"
  )

  if(YAMUSIC_QT6CT_PLUGIN)
      set(YAMUSIC_EXCLUDE_QT6CT "EXCLUDE_PLUGIN_TYPES \"platformthemes\"")
  endif()

  set(YAMUSIC_DEPLOY_SCRIPT "${CMAKE_CURRENT_BINARY_DIR}/deploy_qml_app_manual.cmake")

  file(
          WRITE
          "${YAMUSIC_DEPLOY_SCRIPT}"

      "include(\"${CMAKE_CURRENT_BINARY_DIR}/.qt/QtDeploySupport.cmake\")\n"
      "include(\"\${CMAKE_CURRENT_LIST_DIR}/appYaMusic-plugins.cmake\" OPTIONAL)\n"
      "set(__QT_DEPLOY_I18N_CATALOGS \"qtbase;qtdeclarative;qtmultimedia\")\n"
      "qt6_deploy_qml_imports(TARGET appYaMusic PLUGINS_FOUND plugins_found)\n"
      "qt6_deploy_runtime_dependencies(\n"
      "    EXECUTABLE \"${CMAKE_CURRENT_BINARY_DIR}/yamusic\"\n"
      "    ADDITIONAL_MODULES \${plugins_found}\n"
      "    GENERATE_QT_CONF\n"
      "    NO_TRANSLATIONS\n"
      "    ${YAMUSIC_EXCLUDE_QT6CT}\n"
      ")\n"
  )

  install(
          SCRIPT
          "${YAMUSIC_DEPLOY_SCRIPT}"
  )
elseif(BUILD_WITH_QT_DEPLOYMENT)
  # Windows / macOS: штатный скрипт (сам выбирает windeployqt/macdeployqt
  # с правильными путями и расширением исполняемого файла).
  qt_generate_deploy_qml_app_script(
          TARGET
          appYaMusic

          OUTPUT_SCRIPT
          deploy_script

          NO_UNSUPPORTED_PLATFORM_ERROR
  )
  install(
          SCRIPT
          "${deploy_script}"
  )
endif()

# =============================================================
# Tests
#
# Запуск: ctest --test-dir build
# =============================================================

enable_testing()

find_package(
        Qt6 6.9
        REQUIRED COMPONENTS
        Test
)

qt_add_executable(
        tst_track_cache
        tests/tst_track_cache.cpp
        src/Player/TrackCache.cpp
)

set_target_properties(
        tst_track_cache
        PROPERTIES
        MACOSX_BUNDLE FALSE
        WIN32_EXECUTABLE FALSE
)

target_link_libraries(
        tst_track_cache
        PRIVATE
        Qt6::Core
        Qt6::Test
)

add_test(
        NAME track_cache
        COMMAND tst_track_cache
)

qt_add_executable(
        tst_crossfade
        tests/tst_crossfade.cpp
)

set_target_properties(
        tst_crossfade
        PROPERTIES
        MACOSX_BUNDLE FALSE
        WIN32_EXECUTABLE FALSE
)

target_link_libraries(
        tst_crossfade
        PRIVATE
        Qt6::Core
        Qt6::Test
)

add_test(
        NAME crossfade
        COMMAND tst_crossfade
)

qt_add_executable(
        tst_crash_report
        tests/tst_crash_report.cpp
        src/Crash/CrashHandler.cpp
        src/Core/CrashReporter.cpp
)

set_target_properties(
        tst_crash_report
        PROPERTIES
        MACOSX_BUNDLE FALSE
        WIN32_EXECUTABLE FALSE
)

target_link_libraries(
        tst_crash_report
        PRIVATE
        Qt6::Core
        Qt6::Gui
        Qt6::Test
)

add_test(
        NAME crash_report
        COMMAND tst_crash_report
)

qt_add_executable(
        tst_genius_lyrics
        tests/tst_genius_lyrics.cpp
        src/Yandex/Catalog/GeniusLyrics.cpp
)

set_target_properties(
        tst_genius_lyrics
        PROPERTIES
        MACOSX_BUNDLE FALSE
        WIN32_EXECUTABLE FALSE
)

target_link_libraries(
        tst_genius_lyrics
        PRIVATE
        Qt6::Core
        Qt6::Test
)

add_test(
        NAME genius_lyrics
        COMMAND tst_genius_lyrics
)

# AI filtering regression tests: standalone queue policy + JSON parsing.
add_executable(tst_ai_playback_policy tests/tst_ai_playback_policy.cpp)
add_test(NAME ai_playback_policy COMMAND tst_ai_playback_policy)
qt_add_executable(tst_ai_artist_list tests/tst_ai_artist_list.cpp src/Yandex/Catalog/AiService.cpp src/Yandex/Catalog/AiService.h)
set_target_properties(tst_ai_artist_list PROPERTIES MACOSX_BUNDLE FALSE WIN32_EXECUTABLE FALSE)
target_link_libraries(tst_ai_artist_list PRIVATE Qt6::Core Qt6::Test Qt6::Network)
add_test(NAME ai_artist_list COMMAND tst_ai_artist_list)

# Validate FLAC sample entries in ISO BMFF before playback, without Qt dependencies.
add_executable(tst_lossless_format tests/tst_lossless_format.cpp)
add_test(NAME lossless_format COMMAND tst_lossless_format)

add_executable(tst_loudness_normalization tests/tst_loudness_normalization.cpp)
add_test(NAME loudness_normalization COMMAND tst_loudness_normalization)

qt_add_executable(tst_normalization_runtime tests/tst_normalization_runtime.cpp
    src/Player/PlayerService.cpp src/Yandex/Parsers.cpp)
set_target_properties(tst_normalization_runtime PROPERTIES MACOSX_BUNDLE FALSE WIN32_EXECUTABLE FALSE)
target_link_libraries(tst_normalization_runtime PRIVATE Qt6::Core Qt6::Multimedia Qt6::Test)
add_test(NAME normalization_runtime COMMAND tst_normalization_runtime)

# Fix 12: standalone fallback test is mandatory, including Release builds.
add_executable(tst_mp3_fallback_policy tests/tst_mp3_fallback_policy.cpp)
add_test(NAME mp3_fallback_policy COMMAND tst_mp3_fallback_policy)
if(MSVC)
  target_compile_options(tst_mp3_fallback_policy PRIVATE /UNDEBUG)
else()
  target_compile_options(tst_mp3_fallback_policy PRIVATE -UNDEBUG)
endif()

add_executable(tst_cache_progress tests/tst_cache_progress.cpp)
add_test(NAME cache_progress COMMAND tst_cache_progress)
add_executable(tst_normalization_pcm tests/tst_normalization_pcm.cpp)
add_test(NAME normalization_pcm COMMAND tst_normalization_pcm)

add_executable(tst_crossfade_safety tests/tst_crossfade_safety.cpp)
add_test(NAME crossfade_safety COMMAND tst_crossfade_safety)
# Keep all standalone assertions active in Release, not only MP3 tests.
foreach(test_target tst_ai_playback_policy tst_lossless_format tst_loudness_normalization tst_cache_progress tst_normalization_pcm tst_crossfade_safety)
  if(MSVC)
    target_compile_options(${test_target} PRIVATE /UNDEBUG)
  else()
    target_compile_options(${test_target} PRIVATE -UNDEBUG)
  endif()
endforeach()

# Fix 15: real Qt network integration against an in-process loopback HTTP server.
qt_add_executable(tst_stream_proxy tests/tst_stream_proxy.cpp src/Player/StreamProxy.cpp src/Player/PlayerService.cpp)
set_target_properties(tst_stream_proxy PROPERTIES MACOSX_BUNDLE FALSE WIN32_EXECUTABLE FALSE)
find_package(Threads REQUIRED)
target_link_libraries(tst_stream_proxy PRIVATE Qt6::Core Qt6::Gui Qt6::Network Qt6::Multimedia Qt6::Test Threads::Threads)
add_test(NAME stream_proxy_http COMMAND tst_stream_proxy)
set_tests_properties(stream_proxy_http PROPERTIES TIMEOUT 90)

add_executable(tst_cache_format_fuzz tests/tst_cache_format_fuzz.cpp)
add_test(NAME cache_format_fuzz COMMAND tst_cache_format_fuzz)

# Fix 17: real timing policy used by PlayerService, also testable without Qt.
add_executable(tst_crossfade_timing tests/tst_crossfade_timing.cpp)
add_test(NAME crossfade_timing COMMAND tst_crossfade_timing)
if(MSVC)
  target_compile_options(tst_crossfade_timing PRIVATE /UNDEBUG)
else()
  target_compile_options(tst_crossfade_timing PRIVATE -UNDEBUG)
endif()
find_package(Python3 QUIET COMPONENTS Interpreter)
if(YAMUSIC_PORTABLE_LAUNCHER AND NOT Python3_Interpreter_FOUND)
  message(FATAL_ERROR "Python 3 is required for portable build regression tests")
endif()
if(Python3_Interpreter_FOUND)
  add_test(NAME modern_buttons COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/test_modern_buttons.py")
  add_test(NAME ui_audit COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/test_ui_audit.py")
  add_test(NAME podcast_catalog COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/test_podcast_catalog.py")
  add_test(NAME build_tree_guard COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/test_build_tree_guard.py")
  add_test(NAME local_formats_source COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/test_local_formats.py")
  add_test(NAME player_surfaces COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/test_player_surfaces.py")
  add_test(NAME icon_registry COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/test_icon_concept_a.py")
  add_test(NAME output_measurement_script COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/test_measure_output.py")
  if(YAMUSIC_PORTABLE_LAUNCHER)
    add_test(NAME portable_layout COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/test_portable_layout.py")
    add_test(NAME download_media COMMAND "${Python3_EXECUTABLE}" -E "${CMAKE_CURRENT_SOURCE_DIR}/tests/test_download_media.py")
    add_test(NAME cache_audio_audit COMMAND "${Python3_EXECUTABLE}" -E "${CMAKE_CURRENT_SOURCE_DIR}/tests/test_cache_audio_audit.py")
    set_tests_properties(download_media cache_audio_audit PROPERTIES TIMEOUT 120)
  endif()
endif()

# Fix 18: production catalog reply handlers against loopback HTTP + metadata cache.
qt_add_executable(tst_catalog_http tests/tst_catalog_http.cpp
    src/Yandex/YandexClient.cpp src/Yandex/AccountParser.cpp
    src/Yandex/Parsers.cpp src/Yandex/Catalog/SearchParser.cpp)
set_target_properties(tst_catalog_http PROPERTIES MACOSX_BUNDLE FALSE WIN32_EXECUTABLE FALSE)
target_link_libraries(tst_catalog_http PRIVATE Qt6::Core Qt6::Network Qt6::Test)
add_test(NAME catalog_http COMMAND tst_catalog_http)
set_tests_properties(catalog_http PROPERTIES TIMEOUT 60)

# Accent decoding on bounded worker; loopback HTTP and cancellation.
qt_add_executable(tst_player_accent tests/tst_player_accent.cpp src/Core/PlayerAccentService.cpp)
set_target_properties(tst_player_accent PROPERTIES MACOSX_BUNDLE FALSE WIN32_EXECUTABLE FALSE)
target_link_libraries(tst_player_accent PRIVATE Qt6::Core Qt6::Gui Qt6::Network Qt6::Test)
add_test(NAME player_accent COMMAND tst_player_accent)

qt_add_executable(tst_cover_disk_cache tests/tst_cover_disk_cache.cpp src/Core/CoverDiskCache.cpp)
set_target_properties(tst_cover_disk_cache PROPERTIES MACOSX_BUNDLE FALSE WIN32_EXECUTABLE FALSE)
target_link_libraries(tst_cover_disk_cache PRIVATE Qt6::Core Qt6::Test)
add_test(NAME cover_disk_cache COMMAND tst_cover_disk_cache)
set_tests_properties(player_accent PROPERTIES TIMEOUT 60)

# Fix 19: source audio metadata, independent of Qt.
add_executable(tst_audio_stream_info tests/tst_audio_stream_info.cpp)
add_test(NAME audio_stream_info COMMAND tst_audio_stream_info)
if(MSVC)
  target_compile_options(tst_audio_stream_info PRIVATE /UNDEBUG)
else()
  target_compile_options(tst_audio_stream_info PRIVATE -UNDEBUG)
endif()

# 0.17.2: production services, synthetic asynchronous replies; no real API calls.
qt_add_executable(tst_service_lifecycle tests/tst_service_lifecycle.cpp
    src/Yandex/Catalog/TrackService.cpp src/Yandex/Catalog/GeniusLyrics.cpp
    src/Yandex/Personal/PlaylistService.cpp src/Yandex/Catalog/ArtistService.cpp src/Yandex/Catalog/StationService.cpp
    src/Yandex/Personal/MyWaveModel.cpp src/Yandex/Personal/LikesService.cpp src/Yandex/Catalog/TrackListModelBase.cpp
    src/Yandex/YandexServiceBase.cpp src/Yandex/Auth/YandexAuth.cpp src/Yandex/Auth/YandexTokenStorage.cpp
    src/Yandex/YandexClient.cpp src/Yandex/AccountParser.cpp src/Yandex/Parsers.cpp
    src/Yandex/Catalog/SearchParser.cpp)
set_target_properties(tst_service_lifecycle PROPERTIES MACOSX_BUNDLE FALSE WIN32_EXECUTABLE FALSE)
target_link_libraries(tst_service_lifecycle PRIVATE Qt6::Core Qt6::Network Qt6::Test)
target_compile_definitions(tst_service_lifecycle PRIVATE YAMUSIC_TEST_TOKEN_STORAGE=1)
add_test(NAME service_lifecycle COMMAND tst_service_lifecycle)
set_tests_properties(service_lifecycle PROPERTIES TIMEOUT 60)

# 0.17.4 production queue and system audio routing regression tests.
qt_add_executable(tst_queue_audit tests/tst_queue_audit.cpp src/Queue/QueueService.cpp)
set_target_properties(tst_queue_audit PROPERTIES MACOSX_BUNDLE FALSE WIN32_EXECUTABLE FALSE)
target_link_libraries(tst_queue_audit PRIVATE Qt6::Core Qt6::Test)
add_test(NAME queue_audit COMMAND tst_queue_audit)
qt_add_executable(tst_update_checker tests/tst_update_checker.cpp src/Update/UpdateChecker.cpp src/Update/UpdateChecker.h)
set_target_properties(tst_update_checker PROPERTIES MACOSX_BUNDLE FALSE WIN32_EXECUTABLE FALSE)
target_link_libraries(tst_update_checker PRIVATE Qt6::Core Qt6::Network Qt6::Test)
add_test(NAME update_checker COMMAND tst_update_checker)
qt_add_executable(tst_audio_output tests/tst_audio_output.cpp src/Player/PlayerService.cpp src/Core/PlaybackSettingsController.cpp src/Core/AudioQualityController.cpp src/Core/AudioQualityController.h src/Core/ThemeController.cpp src/Core/ThemeController.h)
set_target_properties(tst_audio_output PROPERTIES MACOSX_BUNDLE FALSE WIN32_EXECUTABLE FALSE)
target_link_libraries(tst_audio_output PRIVATE Qt6::Core Qt6::Multimedia Qt6::Test)
add_test(NAME audio_output COMMAND tst_audio_output)
set_tests_properties(queue_audit audio_output PROPERTIES TIMEOUT 60)

# Native audio is isolated in a helper process; app/test binaries retain the Qt route.
option(YAMUSIC_NATIVE_AUDIO "Build Windows exclusive WASAPI / ASIO helper" OFF)
if(WIN32 AND YAMUSIC_NATIVE_AUDIO)
  find_package(PkgConfig REQUIRED)
  pkg_check_modules(NATIVE_AUDIO REQUIRED IMPORTED_TARGET portaudio-2.0 libavformat libavcodec libavutil libswresample)
  qt_add_executable(YaMusicNativeAudio src/NativeAudio/NativeOutputMain.cpp)
  set_target_properties(YaMusicNativeAudio PROPERTIES WIN32_EXECUTABLE FALSE MACOSX_BUNDLE FALSE)
  target_link_libraries(YaMusicNativeAudio PRIVATE Qt6::Core PkgConfig::NATIVE_AUDIO ole32)
  qt_add_resources(YaMusicNativeAudio native_warning PREFIX "/native" BASE "${CMAKE_CURRENT_SOURCE_DIR}/resources" FILES "${CMAKE_CURRENT_SOURCE_DIR}/resources/mp3-warning.wav")
  add_test(NAME native_audio_dependencies COMMAND YaMusicNativeAudio --selftest)
  if(Python3_Interpreter_FOUND)
    add_test(NAME native_flac_decode COMMAND "${Python3_EXECUTABLE}" -E "${CMAKE_CURRENT_SOURCE_DIR}/tests/native_decode_integration.py" "$<TARGET_FILE:YaMusicNativeAudio>")
    set_tests_properties(native_flac_decode PROPERTIES TIMEOUT 90)
    add_test(NAME native_local_formats COMMAND "${Python3_EXECUTABLE}" -E "${CMAKE_CURRENT_SOURCE_DIR}/tests/local_formats_integration.py" "$<TARGET_FILE:YaMusicNativeAudio>")
    set_tests_properties(native_local_formats PROPERTIES TIMEOUT 120)
  endif()
endif()
add_executable(tst_native_pcm tests/tst_native_pcm.cpp)
target_link_libraries(tst_native_pcm PRIVATE Threads::Threads)
add_test(NAME native_pcm COMMAND tst_native_pcm)
if(MSVC)
  target_compile_options(tst_native_pcm PRIVATE /UNDEBUG)
else()
  target_compile_options(tst_native_pcm PRIVATE -UNDEBUG)
endif()

# 0.18.1 saved OAuth session and account reply classification.
qt_add_executable(tst_auth_session tests/tst_auth_session.cpp
    src/Core/AuthController.cpp src/Yandex/Account/AccountService.cpp
    src/Yandex/Auth/YandexAuth.cpp src/Yandex/Auth/YandexTokenStorage.cpp
    src/Yandex/YandexClient.cpp src/Yandex/AccountParser.cpp
    src/Yandex/Parsers.cpp src/Yandex/Catalog/SearchParser.cpp)
set_target_properties(tst_auth_session PROPERTIES MACOSX_BUNDLE FALSE WIN32_EXECUTABLE FALSE)
target_link_libraries(tst_auth_session PRIVATE Qt6::Core Qt6::Network Qt6::Test)
target_compile_definitions(tst_auth_session PRIVATE YAMUSIC_TEST_TOKEN_STORAGE=1)
add_test(NAME auth_session COMMAND tst_auth_session)
set_tests_properties(auth_session PROPERTIES TIMEOUT 60)

# 0.18.2: production checked binary and WebSocket primitives.
add_executable(tst_checked_protocol tests/tst_checked_protocol.cpp)
add_test(NAME checked_protocol COMMAND tst_checked_protocol)
set_tests_properties(checked_protocol PROPERTIES TIMEOUT 30)
if(MSVC)
  target_compile_options(tst_checked_protocol PRIVATE /UNDEBUG)
else()
  target_compile_options(tst_checked_protocol PRIVATE -UNDEBUG)
endif()
target_link_libraries(tst_crash_report PRIVATE Threads::Threads)

# 0.18.3: ownership/state/seek arithmetic used by native playback.
add_executable(tst_native_lifecycle tests/tst_native_lifecycle.cpp)
add_test(NAME native_lifecycle COMMAND tst_native_lifecycle)
set_tests_properties(native_lifecycle PROPERTIES TIMEOUT 30)
find_program(YAMUSIC_VALIDATION_FFMPEG ffmpeg)
if(Python3_Interpreter_FOUND AND YAMUSIC_VALIDATION_FFMPEG)
  add_test(NAME decode_validation_integration COMMAND "${Python3_EXECUTABLE}" -E "${CMAKE_CURRENT_SOURCE_DIR}/tests/decode_validation_integration.py" "$<TARGET_FILE:tst_native_lifecycle>")
  set_tests_properties(decode_validation_integration PROPERTIES TIMEOUT 120)
endif()
if(MSVC)
  target_compile_options(tst_native_lifecycle PRIVATE /UNDEBUG)
else()
  target_compile_options(tst_native_lifecycle PRIVATE -UNDEBUG)
endif()

# 0.18.4: worker budget regression test.
add_executable(tst_byte_budget tests/tst_byte_budget.cpp)
target_link_libraries(tst_byte_budget PRIVATE Threads::Threads)
if(MSVC)
  target_compile_options(tst_byte_budget PRIVATE /UNDEBUG)
else()
  target_compile_options(tst_byte_budget PRIVATE -UNDEBUG)
endif()
add_test(NAME byte_budget COMMAND tst_byte_budget)
set_tests_properties(byte_budget PROPERTIES TIMEOUT 30)

# 0.18.8: deterministic short-write and interruption injection into the actual
# allocation-free fatal write loop, independent of Qt or a real crash.
add_executable(tst_emergency_write tests/tst_emergency_write.cpp)
if(MSVC)
  target_compile_options(tst_emergency_write PRIVATE /UNDEBUG)
else()
  target_compile_options(tst_emergency_write PRIVATE -UNDEBUG)
endif()
add_test(NAME emergency_write COMMAND tst_emergency_write)
set_tests_properties(emergency_write PROPERTIES TIMEOUT 15)

# Runtime QML regression: the production component sources, isolated from
# OAuth, QSettings, network, player services and the real user profile.
find_package(Qt6 6.9 REQUIRED COMPONENTS QuickTest)
set(_qml_test_import "${CMAKE_CURRENT_BINARY_DIR}/qml-test-imports")
file(MAKE_DIRECTORY "${_qml_test_import}/YaMusic")
# Mirror the production QML source tree, including nested page paths. The old
# flat import copied only shared controls and could not exercise real navigation.
set(_qml_test_qmldir "module YaMusic\n")
foreach(_file IN LISTS YAMUSIC_QML_FILES)
  if(_file STREQUAL "${YAMUSIC_ROOT}/Main.qml")
    set(_rel "Main.qml")
  else()
    file(RELATIVE_PATH _rel "${YAMUSIC_QML_ROOT}" "${_file}")
  endif()
  get_filename_component(_name "${_file}" NAME_WE)
  get_filename_component(_dir "${_rel}" DIRECTORY)
  file(MAKE_DIRECTORY "${_qml_test_import}/YaMusic/${_dir}")
  configure_file("${_file}" "${_qml_test_import}/YaMusic/${_rel}" COPYONLY)
  if(_name STREQUAL "AppTheme")
    string(APPEND _qml_test_qmldir "singleton ${_name} 1.0 ${_rel}\n")
  else()
    string(APPEND _qml_test_qmldir "${_name} 1.0 ${_rel}\n")
  endif()
endforeach()
file(WRITE "${_qml_test_import}/YaMusic/qmldir" "${_qml_test_qmldir}")
qt_add_executable(tst_modern_button_runtime tests/qml_runtime/main.cpp)
set_target_properties(tst_modern_button_runtime PROPERTIES MACOSX_BUNDLE FALSE WIN32_EXECUTABLE FALSE)
target_link_libraries(tst_modern_button_runtime PRIVATE Qt6::QuickTest Qt6::Quick Qt6::Qml Qt6::Test)
add_test(NAME modern_buttons_runtime COMMAND tst_modern_button_runtime
  -input "${CMAKE_CURRENT_SOURCE_DIR}/tests/qml_runtime" -import "${_qml_test_import}")
set_tests_properties(modern_buttons_runtime PROPERTIES TIMEOUT 180
  ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software")

# Cache lookup state transitions: same production policy as PlaybackController.
add_executable(tst_cache_lookup_policy tests/tst_cache_lookup_policy.cpp)
if(MSVC)
  target_compile_options(tst_cache_lookup_policy PRIVATE /UNDEBUG)
else()
  target_compile_options(tst_cache_lookup_policy PRIVATE -UNDEBUG)
endif()
add_test(NAME cache_lookup_policy COMMAND tst_cache_lookup_policy)
set_tests_properties(cache_lookup_policy PROPERTIES TIMEOUT 15)

add_executable(tst_exclusive_options tests/tst_exclusive_options.cpp)
if(MSVC)
  target_compile_options(tst_exclusive_options PRIVATE /UNDEBUG)
else()
  target_compile_options(tst_exclusive_options PRIVATE -UNDEBUG)
endif()
add_test(NAME exclusive_options COMMAND tst_exclusive_options)

# Production file identity/change stamp, real filesystem regression.
add_executable(tst_cache_file_stamp tests/tst_cache_file_stamp.cpp)
target_link_libraries(tst_cache_file_stamp PRIVATE Threads::Threads)
if(MSVC)
  target_compile_options(tst_cache_file_stamp PRIVATE /UNDEBUG)
else()
  target_compile_options(tst_cache_file_stamp PRIVATE -UNDEBUG)
endif()
add_test(NAME cache_file_stamp COMMAND tst_cache_file_stamp)
set_tests_properties(cache_file_stamp PROPERTIES TIMEOUT 15)

# Local-folder snapshot selection. No network, audio device or user settings.
add_executable(tst_local_music tests/tst_local_music.cpp)
target_link_libraries(tst_local_music PRIVATE Qt6::Core)
if(MSVC)
  target_compile_options(tst_local_music PRIVATE /UNDEBUG)
else()
  target_compile_options(tst_local_music PRIVATE -UNDEBUG)
endif()
add_test(NAME local_music COMMAND tst_local_music)
set_tests_properties(local_music PROPERTIES TIMEOUT 15)

# B06: actual child-process pipe limits, with no external helper or account.
qt_add_executable(tst_process_limits tests/tst_process_limits.cpp)
set_target_properties(tst_process_limits PROPERTIES MACOSX_BUNDLE FALSE WIN32_EXECUTABLE FALSE)
target_link_libraries(tst_process_limits PRIVATE Qt6::Core Qt6::Test)
add_test(NAME process_limits COMMAND tst_process_limits)
set_tests_properties(process_limits PROPERTIES TIMEOUT 30)

if(WIN32)
  foreach(_target IN ITEMS tst_normalization_runtime tst_stream_proxy tst_audio_output)
    target_link_libraries(${_target} PRIVATE ole32)
  endforeach()
endif()

# Read-only PCM meter math; no device, decoder or Qt required.
add_executable(tst_level_meter tests/tst_level_meter.cpp)
if(MSVC)
  target_compile_options(tst_level_meter PRIVATE /UNDEBUG)
else()
  target_compile_options(tst_level_meter PRIVATE -UNDEBUG)
endif()
add_test(NAME level_meter COMMAND tst_level_meter)
set_tests_properties(level_meter PROPERTIES TIMEOUT 15)

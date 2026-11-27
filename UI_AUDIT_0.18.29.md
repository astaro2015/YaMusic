# Аудит интерфейса YaMusic 0.18.29

База 0.18.28; проверены исходные SHA-256. Это ревизия исходников и инвентаризация, не визуальная приёмка всех страниц. Qt SDK отсутствует. Проверены регистрация QML, ссылки навигации, использование общих компонентов, существующие статические регрессии, целевое чтение проблемных компонентов и сценариев.

## Находки и решения

| ID | Находка | Изменение / ограничение |
|---|---|---|
| U01 | Неоформленные поля ввода на входе, в настройках AI и переименовании; у поиска свой стиль. | ModernTextField, цвета обеих тем, контраст выделения; поиск сохраняет собственную геометрию. |
| U02 | Два раздельных диалога переименования; PersonalPlaylistsSection использует исходное newName вместо отредактированного текста. | RenamePlaylistDialog, единый источник введённого значения, trim, блок пустого значения, сброс при каждом открытии, подтверждение Enter. |
| U03 | Обращения playlistCard.cardMenu/renameDialog/deleteDialog к id как к свойствам объекта, хотя алиасы не объявлены. | Прямое обращение к id в области видимости делегата. Контекстное меню через popup(). |
| U04 | Пункты «Слушать» и «Открыть» вызывали одинаковый selectPersonalPlaylist, который открывает страницу, а не начинает воспроизведение. | Оставлен «Открыть». Для альбома используется loadAlbum, изменение/удаление плейлиста скрыто. |
| U05 | Стандартные Menu/MenuItem на карточках и разные стили контекстных меню. | ModernMenu и ModernMenuItem, общие для карточки и трека. |
| U06 | Диалоги плейлиста не согласованы с темой. | ModernDialog: непрозрачный фон, читаемый заголовок, палитра, modal, центр в overlay; ModernButton в footer. |
| U07 | Crossfade: стандартный Slider шириной 72 px; громкость отдельного стиля. | ModernSlider: 14 px бегунок, фокус/disabled, Crossfade до 220 px; диапазоны и onMoved сохранены. |
| U08 | Онлайн-действия в меню локального трека выглядят доступными. | Отключены 7 сетевых пунктов по local: ID, копирование названия оставлено. Другие кнопки и сквозной B11 всё ещё требуют проверки. |
| U09 | EntityLink выводит внешние имена в AutoText. | Text.PlainText для ссылок; остальной каталог с динамическим текстом требует отдельной проверки. |
| U10 | Возможность расхождения реестра исходных QML и CMake. | Новый тест полного списка и соответствия навигации; подключён к preflight и CTest. |

## Незакрытые вопросы
- Нужна реальная проверка размещения, тем, масштабирования (100/125/150/200%), длинных названий, клавиатуры, popup и всех экранов на Windows. Статические проверки не подтверждают визуальную пригодность.
- Большинство самодельных кнопок плеера и Sidebar используют MouseArea; доступность/клавиатурный обход не унифицированы. Не изменять виниловый диск и его анимацию.
- Системные FolderDialog и другие нативные диалоги не переоформлялись, их внешний вид зависит от ОС.
- Контролы громкости в прямом режиме и онлайн-действия на локальных треках вне контекстного меню требуют отдельной сквозной проверки. Авторизация и её политика не изменены.
- UI runtime тесты новых общих компонентов добавлены, но не выполнены. Не считать B15 закрытым. Полная компиляция QML также не выполнена.
- Предыдущие замечания архитектурного аудита не закрываются UI-изменениями. B02/B12, B07/B08/B10/B11, B13/B14 и Qt-интеграции остаются.

## Инвентаризация всех QML исходников

Число строк и лексические вхождения общих компонентов/MouseArea/TapHandler; это не метрика покрытия тестами. Все пути проверены на регистрацию в CMake и отсутствие пропавших страниц навигации.

| Файл | Строк | Modern-компоненты | MouseArea/TapHandler |
|---|---:|---:|---:|
| `Main.qml` | 187 | 2 | 0 |
| `qml/Components/ArtistLinks.qml` | 42 | 0 | 0 |
| `qml/Components/Badge.qml` | 32 | 0 | 0 |
| `qml/Components/CrashReportsDialog.qml` | 286 | 6 | 1 |
| `qml/Components/EntityLink.qml` | 57 | 0 | 1 |
| `qml/Components/ExpandedNowPlaying.qml` | 1300 | 0 | 11 |
| `qml/Components/Icon.qml` | 99 | 0 | 0 |
| `qml/Components/LyricsView.qml` | 196 | 0 | 1 |
| `qml/Components/MiniPlayer.qml` | 639 | 0 | 10 |
| `qml/Components/ModernButton.qml` | 76 | 0 | 0 |
| `qml/Components/ModernCheckBox.qml` | 57 | 0 | 0 |
| `qml/Components/ModernComboBox.qml` | 81 | 0 | 0 |
| `qml/Components/ModernDialog.qml` | 38 | 0 | 0 |
| `qml/Components/ModernMenu.qml` | 16 | 0 | 0 |
| `qml/Components/ModernMenuItem.qml` | 23 | 0 | 0 |
| `qml/Components/ModernSlider.qml` | 39 | 0 | 0 |
| `qml/Components/ModernTextField.qml` | 24 | 0 | 0 |
| `qml/Components/NowPlayingBar.qml` | 1120 | 2 | 15 |
| `qml/Components/PlayerTip.qml` | 80 | 0 | 0 |
| `qml/Components/PlayerWindow.qml` | 45 | 0 | 0 |
| `qml/Components/PlaylistCard.qml` | 192 | 0 | 1 |
| `qml/Components/PlaylistPicker.qml` | 158 | 0 | 1 |
| `qml/Components/RenamePlaylistDialog.qml` | 31 | 3 | 0 |
| `qml/Components/SearchBar.qml` | 248 | 1 | 1 |
| `qml/Components/Sidebar.qml` | 149 | 0 | 1 |
| `qml/Components/StatusBar.qml` | 41 | 0 | 0 |
| `qml/Components/TrackContextMenu.qml` | 150 | 9 | 0 |
| `qml/Components/TrackRow.qml` | 528 | 0 | 7 |
| `qml/Components/UpdateDialog.qml` | 210 | 5 | 0 |
| `qml/Context/ContextPanelAlbum.qml` | 215 | 0 | 1 |
| `qml/Context/ContextPanelArtist.qml` | 201 | 0 | 1 |
| `qml/Context/ContextPanelLibrary.qml` | 42 | 0 | 0 |
| `qml/Context/ContextPanelPlaylist.qml` | 132 | 0 | 1 |
| `qml/Home/PersonalPlaylistsSection.qml` | 393 | 7 | 1 |
| `qml/Home/PlaylistView.qml` | 123 | 0 | 0 |
| `qml/Layout/ContextPanel.qml` | 45 | 0 | 0 |
| `qml/Layout/MainLayout.qml` | 223 | 0 | 0 |
| `qml/Layout/NavigationController.qml` | 285 | 0 | 0 |
| `qml/Layout/TopBar.qml` | 129 | 0 | 1 |
| `qml/MyWave/MyWaveSection.qml` | 166 | 1 | 0 |
| `qml/Pages/AlbumPage.qml` | 451 | 0 | 2 |
| `qml/Pages/ArtistPage.qml` | 710 | 1 | 3 |
| `qml/Pages/GenrePage.qml` | 328 | 0 | 1 |
| `qml/Pages/GenresPage.qml` | 185 | 0 | 1 |
| `qml/Pages/HelpContent.qml` | 35 | 0 | 0 |
| `qml/Pages/HomePage.qml` | 451 | 5 | 2 |
| `qml/Pages/LibraryPage.qml` | 691 | 0 | 4 |
| `qml/Pages/LocalMusicPage.qml` | 97 | 3 | 0 |
| `qml/Pages/LoginPage.qml` | 102 | 3 | 0 |
| `qml/Pages/MyWavePage.qml` | 30 | 0 | 0 |
| `qml/Pages/PlaylistPage.qml` | 236 | 3 | 2 |
| `qml/Pages/PlaylistsPage.qml` | 113 | 0 | 0 |
| `qml/Pages/PodcastsPage.qml` | 154 | 0 | 0 |
| `qml/Pages/ReleasesPage.qml` | 215 | 4 | 1 |
| `qml/Pages/SearchPage.qml` | 731 | 1 | 5 |
| `qml/Pages/SettingsPage.qml` | 834 | 39 | 1 |
| `qml/Pages/SportPage.qml` | 156 | 0 | 0 |
| `qml/Pages/StationPage.qml` | 152 | 0 | 0 |
| `qml/Pages/StationsPage.qml` | 184 | 0 | 1 |
| `qml/Pages/StatisticsPage.qml` | 914 | 0 | 3 |
| `qml/Theme/AppTheme.qml` | 276 | 0 | 0 |

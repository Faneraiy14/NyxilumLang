KidsTube (МультиСвіт) — архітектура
=================================
Репо: github.com/Faneraiy14/KidsTube (private). Пакет ua.kidstube, rootProject MultySvit.
Збірка: ./gradlew assembleDebug (Gradle 8.11.1 wrapper, AGP 8.7.3, Kotlin 2.0.21, compileSdk 36, minSdk 26).
secrets.properties (gitignored) -> BuildConfig.YOUTUBE_API_KEY; ключ можна перевизначити в налаштуваннях.

Код: MainActivity.kt (екрани, Settings), YouTube.kt (API, фільтри, кеш), Catalog.kt (популярні мультики), PlayerActivity.kt + assets/player.html (плеєр). Нижче — опис першої версії, актуальні зміни дивись у changelog.txt:
- MainActivity: Compose, екрани-рядки "parent"/"unlock"/"recover"/"home" (rememberSaveable), BackHandler.
- Settings: SharedPreferences "kidstube_settings"; PIN = SHA-256, 5 невдалих спроб -> блок 60 с (prefs).
- PinRecoveryScreen: 2 приклади множення 12..39 × 12..19, потім новий PIN.
- HomeScreen: searchVideos (search.list, safeSearch=strict, videoEmbeddable, фільтр за словами назви, ≤5 сторінок = ≤500 одиниць квоти)
  або ownChannelVideos (channels -> uploads playlist, ≤40 сторінок, пропуск Private/Deleted video). VideoCache — кеш останньої добірки на процес.
- apiGet/apiUrl: спільний HTTP-хелпер; заголовки декодуються з HTML (Html.fromHtml).
- PlayerActivity (оголошена в маніфесті, configChanges для повороту): WebView з iframe youtube-nocookie через loadDataWithBaseURL("https://ua.kidstube/")
  — embed вимагає referrer (помилка 152/153); навігація main frame блокується (діти не виходять на youtube.com); fullscreen через onShowCustomView.


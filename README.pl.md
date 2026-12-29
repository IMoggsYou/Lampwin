<div align="center">

<img src="docs/media/lampwin.png" width="100%" alt="Lampwin dla Windows 11 x64. Ustawienia animacji i rogów okien">

### Animacje okien, zaokrąglone rogi i widżety w stylu macOS dla Windows 11

[![Pobierz Lampwin](https://img.shields.io/github/v/release/IMoggsYou/Lampwin?label=Pobierz&style=for-the-badge&color=5554d8&logo=github&logoColor=white)](https://github.com/IMoggsYou/Lampwin/releases/latest)
[![Build](https://img.shields.io/github/actions/workflow/status/IMoggsYou/Lampwin/build.yml?branch=main&style=for-the-badge&label=Build&color=16816a)](https://github.com/IMoggsYou/Lampwin/actions/workflows/build.yml)
[![GPL-3.0-or-later](https://img.shields.io/badge/license-GPL--3.0%2B-485574?style=for-the-badge)](LICENSE)

[English](README.md) · **Polski** &nbsp; / &nbsp; [Instalacja](#instalacja) · [Galeria](#zrzuty-ekranu) · [FAQ](#pytania-i-odpowiedzi) · [Historia zmian](CHANGELOG.md)

</div>

Zminimalizuj okno, a zwinie się do swojej ikony na pasku zadań. Przywróć je w połowie ruchu, a animacja zmieni kierunek. Gdy przechodzisz między widocznymi oknami przez **Alt+Tab**, Lampwin pozostawia ich położenie i krawędzie bez zmian.

<p align="center">
  <img src="docs/media/demo.gif" width="920" alt="Podgląd nowoczesnego dżina zwija przykładowe okno do ikony i rozwija je z powrotem">
</p>

<p align="center"><sub>Nowoczesny dżin · Pokaz z podglądu ustawień, 30 klatek na sekundę</sub></p>

## Instalacja

1. Otwórz **[najnowsze wydanie](https://github.com/IMoggsYou/Lampwin/releases/latest)** i pobierz `MacWinSetup-x.y.z.exe` z sekcji **Assets**. Numer w nazwie pliku odpowiada wersji wydania.
2. Porównaj sumę pliku z `SHA256SUMS.txt` z tego samego wydania. Uruchom instalator i wybierz, czy Lampwin ma startować razem z Windows. W razie potrzeby instalator pobierze środowisko .NET Desktop Runtime od Microsoftu.
3. Kliknij ikonę Lampwin w obszarze powiadomień. W sekcji **Animacje okien** wybierz styl i zminimalizuj okno. Skrót **Ctrl+Alt+Shift+F12** zamyka Lampwin.

> **Masz starszego MacWin?** Wersję 1.3.1 lub starszą zaktualizuj raz ręcznie. Instalator, folder ustawień i plik wykonywalny zachowały nazwę MacWin, żeby starsze instalacje mogły pobierać aktualizacje.

### Wymagania

| Składnik | Obsługa |
| --- | --- |
| System | Windows 11 x64. Zalecana wersja 22H2 lub nowsza. Brak natywnej wersji ARM64. |
| Grafika | Direct3D 11 z akceleracją sprzętową lub programowym renderowaniem WARP |
| Ustawienia | .NET 10 Desktop Runtime dla x64 |
| Aplikacje | Natywna obsługa x64 i proces pomocniczy dla x86. Niektóre aplikacje 32-bitowe mogą pominąć pierwszą animację otwarcia. |
| Okna administratora | Wymagają instalacji w Program Files |

### Odinstalowanie

Wybierz **Ustawienia Windows → Aplikacje → Zainstalowane aplikacje → Lampwin → Odinstaluj**. Jeśli chcesz też cofnąć zmiany ikon lub preferencji Windows, najpierw użyj opcji przywracania na odpowiedniej stronie. Odinstalowanie programu i przywrócenie ustawień to oddzielne czynności.

## Co potrafi

| Obszar | Możliwości |
| --- | --- |
| Animacje | Nowoczesny i klasyczny dżin, skalowanie, Zoom, Shatter i Fragments. Wybierz tempo oraz pasek zadań dla wielu monitorów. |
| Rogi okien | Zaokrąglenie Windows albo kształt w stylu macOS z regulacją promienia na zgodnych ramkach. Obramowanie ustawisz osobno. |
| Wyspa | Steruj obsługiwanymi odtwarzaczami, sprawdzaj aktywność mikrofonu i oglądaj komunikaty o baterii, słuchawkach oraz powielaniu ekranu. |
| Widżety | Ułóż na pulpicie zegar, kalendarz, pogodę, wskaźniki sprzętu, baterię, transfer sieciowy, notatki, zdjęcia, odliczanie i odtwarzacz. |
| Pulpit | Otwórz przegląd okien przez **Ctrl+Alt+↑**, przypisz czynności do rogów ekranu, zaplanuj jasny i ciemny motyw oraz zmianę tapety. |
| Ikony aplikacji | Przypisz grafiki do programów, zapisz zestaw `.macwinicons` i przywróć oryginalne ikony. |
| Ustawienia | Wyszukuj opcje, eksportuj profil, wykluczaj aplikacje i przeglądaj zmiany na stronach Prywatność oraz Ulepszenia. |

## Zrzuty ekranu

### Animacje i rogi okien

<p align="center">
  <img src="docs/media/settings-light.png" width="49%" alt="Podgląd animacji, wybór stylu i czasu w jasnym motywie">
  <img src="docs/media/settings-dark.png" width="49%" alt="Promień rogów i ustawienia ramki w ciemnym motywie">
</p>

### Wyspa i pulpit

<p align="center">
  <img src="docs/media/island-settings.png" width="49%" alt="Wygląd i powiadomienia Wyspy">
  <img src="docs/media/desktop.png" width="49%" alt="Ustawienia aktywnych rogów i przeglądu okien">
</p>

<p align="center">
  <img src="docs/media/island.png" width="920" alt="Przykładowe komunikaty, widok odtwarzacza i aktywności mikrofonu">
</p>

### Widżety pulpitu

<p align="center">
  <img src="docs/media/widgets.png" width="920" alt="Zegar, kalendarz, pogoda, wskaźniki sprzętu i notatki w galerii widżetów">
</p>

### Ikony aplikacji i prywatność

<p align="center">
  <img src="docs/media/app-icons.png" width="49%" alt="Dopasowanie, import i przywracanie ikon aplikacji">
  <img src="docs/media/privacy.png" width="49%" alt="Opcje prywatności i przywracanie poprzednich wartości">
</p>

<sub>Obrazy pochodzą z [narzędzi do generowania podglądów](docs/BUILDING.md#readme-gallery). Podczas ich tworzenia ustawienia działają osobno, stąd czerwony wskaźnik stanu. Wyspa i widżety przedstawiają dane przykładowe.</sub>

## Języki

Lampwin odczytuje język wyświetlania Windows. Możesz go zmienić w **Ogólne → Język**. Jeśli brakuje tłumaczenia, program wybiera angielski.

English · Polski · 简体中文 · हिन्दी · Español · Français · العربية · বাংলা · Русский · Português (Brasil) · 日本語

<details>
<summary>Zobacz ustawienia po japońsku, arabsku, hindi i polsku</summary>

<p align="center">
  <img src="docs/media/languages.png" width="920" alt="Ta sama strona w czterech językach, w tym w arabskim układzie od prawej do lewej">
</p>

</details>

## Lekki dla komputera

Pomiędzy animacjami wątek renderujący czeka na kolejne zdarzenie, o ile nie trwa odzyskiwanie urządzenia graficznego. Program w zasobniku nadal sprawdza gry i aktualizacje. Koszt zależy też od wybranych funkcji. Zegar z sekundnikiem odświeża się co sekundę. Zapisane obrazy okien i powierzchnie do rysowania zajmują pamięć GPU. Zobacz [jak mierzyć czas animacji](docs/BUILDING.md#animation-diagnostics).

## Prywatność

Lampwin nie wymaga konta i nie prowadzi analityki. Podczas zwykłej pracy z sieci korzystają dwie funkcje.

- **Aktualizacje** sprawdzają wydania na GitHubie mniej więcej raz dziennie. W **Ogólne → Aktualizacje** wybierzesz automatyczną instalację, pytanie o zgodę lub wyłączenie sprawdzania.
- **Pogoda** pobiera prognozę z [Open-Meteo](https://open-meteo.com) co 30 minut, gdy na pulpicie jest widżet pogody. Wyszukiwanie ręczne wysyła wpisaną nazwę miejscowości. Przy włączonej lokalizacji Windows widżet zaokrągla współrzędne do około kilometra, a po zmianie miejsca pobiera nazwę miejscowości z [Nominatim](https://nominatim.openstreetmap.org).

Ikony, skróty, harmonogramy i pozostałe widżety działają lokalnie. Dane odtwarzacza pochodzą z sesji multimedialnych Windows. Wyspa odczytuje lokalnie poziomy dźwięku podczas wyświetlania wskaźników. Nie zapisuje ani nie wysyła nagrań. Instalator może dodatkowo pobrać środowisko Microsoft .NET.

## Pytania i odpowiedzi

<details>
<summary><b>Dlaczego instalator ma nazwę MacWin i jak sprawdzić plik?</b></summary>

Starsze wersje rozpoznają instalator po nazwie. Użyj w PowerShell polecenia `Get-FileHash .\MacWinSetup-x.y.z.exe -Algorithm SHA256` z nazwą pobranego pliku. Porównaj wynik z sumą z wydania. Jeśli się różnią, przerwij instalację. Sama suma nie potwierdza tożsamości wydawcy. Zobacz [potwierdzenia pochodzenia kompilacji](https://github.com/IMoggsYou/Lampwin/attestations) i [informacje o podpisie](docs/SIGNING.md).

</details>

<details>
<summary><b>Dlaczego część okien zachowuje oryginalne rogi?</b></summary>

Systemowy pasek tytułu, własny kształt, przezroczystość poszczególnych pikseli albo wykryty materiał tła, taki jak Mica, mogą wymagać natywnej ramki Windows. Okna zmaksymalizowane i pełnoekranowe pozostają prostokątne. Szczegóły zależą od aplikacji i jej wersji. Zobacz [tabelę zgodności](docs/COMPATIBILITY.md).

</details>

<details>
<summary><b>Co z grami i wykluczeniami?</b></summary>

Lampwin pomija chronione procesy, znane systemy anti-cheat i popularne katalogi gier. Reguły nie obejmują każdej gry. Przed jej uruchomieniem możesz dodać program lub folder do listy wykluczeń ładowania Lampwin.

</details>

<details>
<summary><b>Jak cofnąć zmiany ikon i ustawień Windows?</b></summary>

Na stronie ikon wybierz powrót do ikon Windows. Przypięte skróty mogą wymagać ponownego uruchomienia Eksploratora. Prywatność i Ulepszenia zapisują kopie zmienianych wartości. Użyj opcji przywracania i sprawdź ewentualne komunikaty o błędach. Katalog pomija Windows Update, Defender, zaporę i UAC.

</details>

<details>
<summary><b>Co zrobić, jeśli okno wygląda nieprawidłowo?</b></summary>

Zamknij Lampwin skrótem **Ctrl+Alt+Shift+F12**. Zanotuj wersję aplikacji, kompilację Windows, skalowanie i kroki prowadzące do problemu. [Zgłoś błąd](https://github.com/IMoggsYou/Lampwin/issues/new/choose) po usunięciu prywatnych danych. Problemy z bezpieczeństwem [zgłaszaj prywatnie](SECURITY.md).

</details>

## Budowanie ze źródeł

```powershell
cmake --preset x64
cmake --build --preset x64
ctest --test-dir build/x64 --output-on-failure
cmake --build --preset x64 --target MacWinSetup
```

[Wymagane narzędzia i kompilacja](docs/BUILDING.md) · [Architektura](docs/ARCHITECTURE.md) · [Tłumaczenia](docs/TRANSLATING.md)

## Współtworzenie

Zacznij od [poradnika współtworzenia](CONTRIBUTING.md) i [zasad repozytorium](AGENTS.md). Błędy, pomysły i poprawki tłumaczeń zgłosisz przez [formularze](https://github.com/IMoggsYou/Lampwin/issues/new/choose).

## Podziękowania

- Logika animacji dżina pochodzi z moda do Windhawka
  [MacOS Minimize Animation](https://github.com/Abdullah-Masood-05) autorstwa Abdullah Masood,
  z silnikiem dżina od [Potassiumunchera](https://github.com/Potassiumuncher) (MIT).
- [MinHook](https://github.com/TsudaKageyu/minhook) — Tsuda Kageyu (BSD 2-Clause).

Pełne informacje zawiera [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).

## Licencja

Autorem jest **[IMoggsYou](https://github.com/IMoggsYou)**. Copyright © 2026 IMoggsYou.

Lampwin to wolne oprogramowanie na licencji [GNU GPL w wersji 3.0 lub nowszej](LICENSE),
z dodatkowymi warunkami z pliku [NOTICE](NOTICE): zachowaj informację o autorze, oznacz
zmienione wersje i nadaj im inną nazwę oraz ikonę ([TRADEMARKS.md](TRADEMARKS.md)).

macOS jest znakiem towarowym Apple Inc., a Windows — Microsoft Corporation. Lampwin nie jest
powiązany z żadną z tych firm.

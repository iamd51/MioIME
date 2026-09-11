# MioIME Engine test baseline

日期：2026-09-10
基準 commit：`152bdde8c4a024addcca3dc687cd2837e954a195`

## 結果

Root CTest 已由 **6 個項目增加為 151 個項目**。現存的 Engine、ReadingGrid、Mandarin、Big5、Chinese/Suzhou Numbers 與 Bopomofo Braille tests 都能由下列命令一次執行：

```powershell
ctest --test-dir <build_dir> -C Release --output-on-failure
```

| Build | CTest | Unexpected failures | Known failures | Skipped |
|---|---:|---:|---:|---:|
| x64 Release | 151/151 successful | 0 | 6 expected | 1 |
| x64 Debug（現行 CI config） | 151/151 successful | 0 | 6 expected | 0 |
| Win32/x86 Release | 151/151 successful | 0 | 6 expected | 1 |

Release 被 skip 的項目是 `VariantAnnotatorTest.AnnotateCharactersWithMismatchedArguments`；test source 在 `NDEBUG` 下主動 `GTEST_SKIP()`，Debug 已執行並通過。

## 原因

原本 tests 沒進 root CTest 有四個原因：

1. Root 在 `add_subdirectory(src)` 前強制 `BUILD_TESTING=OFF`，等 `src/` 全部處理完才開啟測試。
2. Windows Server build 直接建立 `McBopomofoEngine`，沒有加入 `src/Server/Engine/CMakeLists.txt`；該檔自己的 `ENABLE_TEST` branch 因而完全不會執行。
3. `Big5Utils` 與 `ChineseNumbers` 的子目錄 CMake 也沒有被 Windows Server build 加入。
4. BopomofoBraille 只在自身是 top-level project 時加入 `tests/`。

沒有直接 `add_subdirectory(Engine)`，因為它會另外建立一套 `McBopomofoLMLib`、`gramambular2_lib`、`MandarinLib`，而且使用非 Windows 的 `MemoryMappedFile.cpp`。本次測試改為連結 Windows 實際使用的 `McBopomofoEngine`，可避免重複編譯一套與產品不同的 Engine。

## 接入的測試

| Suite / executable | CTest 項目 |
|---|---:|
| AssociatedPhrasesV2Test | 12 |
| ByteBlockBackedDictionaryTest | 18 |
| McBopomofoLMTest | 14 |
| MemoryMappedFileTest | 2 |
| ParselessLMTest | 5 |
| ParselessPhraseDBTest | 8 |
| PhraseReplacementMapTest | 1 |
| UTF8HelperTest | 6 |
| UserOverrideModelTest | 3 |
| UserPhrasesLMTest | 2 |
| VariantAnnotatorTest | 11 |
| ReadingGridTest | 27 |
| MandarinTest | 8 |
| Big5UtilsTest | 11 |
| ChineseNumberTest | 7 |
| SuzhouNumberTest | 7 |
| BopomofoBraille | 1 normal + 2 known-failure CTest entries；內含 44 doctest cases |
| 原有 root tests | 6 |

## 修改檔案

- `CMakeLists.txt`
  - 在進入 `src/` 前啟用 project tests；OpenCC third-party tests 仍保持關閉。
- `src/Server/CMakeLists.txt`
  - 建立 Engine/ReadingGrid/Mandarin/Big5/ChineseNumbers test executables。
  - GoogleTest 使用 `DISCOVERY_MODE PRE_TEST`，確保 Visual Studio multi-config build 中 `ctest -C Release` 與 `-C Debug` 各自選到正確 executable。
  - 大型 LM data path 透過 test-only compile definition 傳入，不複製資料，也不在 source tree 產生 discovery artifacts。
- `src/Server/BopomofoBraille/CMakeLists.txt`
  - root `BUILD_TESTING` 開啟時加入既有 doctest。
- `src/Server/BopomofoBraille/tests/CMakeLists.txt`
  - 補入既有 Converter 所依賴的 Engine `UTF8Helper.cpp`。
  - 把已知空白 round-trip failures 分離成精確的 expected-failure CTest entries。
- `src/Server/Engine/MemoryMappedFileTest.cpp`
  - Windows path 改以 UTF-8 傳入 `MemoryMappedFile::open`，修改檔案時使用 `_wfopen`。
- `src/Server/Engine/ParselessLMTest.cpp`
  - 使用 CMake 傳入的 LM data path。
- `src/Server/Engine/ParselessPhraseDBTest.cpp`
  - 使用 CMake 傳入的 LM data path；Windows 以 binary mode 讀取，避免 CRLF translation 讓 `fread` item count 為 0。
  - 更新 stale constructor test：null buffer 在 Debug 仍做 death check；length 0 是 production 已明確允許的安全空 DB。

`src/Server/Engine/CMakeLists.txt` 與 `.github/workflows/build.yml` 經檢查後未修改。現行 CI 已執行完整 build 再執行 CTest；CMake wiring 完成後會自動涵蓋新增 tests。

## 已知既有行為缺陷

沒有修改下列 production 行為，也沒有更改原 assertion。它們被標成 CTest `known-failure` + `WILL_FAIL`；目前的失敗會讓 baseline 保持綠色，但若未來修好而意外通過，CTest 會失敗並要求移除 known-failure 標記。

Big5 共 4 項：

- `ConvertBig5fromUint16_InvalidCodePoint`：`0x0000` 沒有被拒絕。
- `ConvertBig5fromHexString_TooShort`：三位 hex `A4A` 沒有被拒絕。
- `ConvertBig5fromHexString_InvalidHexString`：`0000` 沒有被拒絕。
- `ConvertBig5fromHexString_Big5HKSCS`：Windows code page 950 將 `9DEE` 映成 PUA，而非測試期待的 `㗎`。

BopomofoBraille 共 2 項：

- 僅包含多個 spaces 的輸入無法 round-trip 保留。
- 單一 space 輸入被正規化成空字串。

這些是既有 Big5/Braille 行為與既有測試 contract 的差異，不是本次 wiring 引入。核心 LM、UserOverrideModel 與 ReadingGrid 沒有發現既有 failure。

可用以下命令單獨查看：

```powershell
ctest --test-dir <build_dir> -C Release -L known-failure -V
```

## 對後續個人化最重要的保護

1. `UserOverrideModelTest`：保護基本 observe/suggest、recent-vs-frequent scoring 與 LRU eviction。
2. `ReadingGridTest`：保護 insertion/deletion、span、Viterbi segmentation、candidate override/reset 與 node lifetime。
3. `McBopomofoLMTest`：保護 built-in/user/excluded phrase 合併、單音節分數微調、去重、replacement 與 converter。
4. `UserPhrasesLMTest`：保護永久個人詞庫行格式、含空白 value 與 user score。
5. `ParselessLMTest` / `ParselessPhraseDBTest`：保護實際 `data.txt` 載入、查詢、pragma 與大型資料 stress path。

本次沒有修改 scoring、ReadingGrid、Language Model、UserOverrideModel、KeyHandler 或任何 production input behavior。

# MioIME / win-mcbopomofo baseline 分析

分析日期：2026-09-10（Asia/Taipei）
上游：`openvanilla/win-mcbopomofo`
基準 commit：`152bdde8c4a024addcca3dc687cd2837e954a195`（2026-08-28，`Update data from upstream.`）
OpenCC submodule：`a712fff4369a22c583c7dbb3425e862b7bea180e`

> 後續更新：Engine tests 已接入 root CTest；最新測試基線請見 [`MioIME-engine-test-baseline.md`](MioIME-engine-test-baseline.md)。本文件第 11.3 節保留接線前的 6-test baseline。

## 1. 執行摘要

- Repository 與 submodule 已完整 clone；已檢視 root build、CI、Client、Server、ConfigApp、Common、Engine、data、installer、scripts、tests 與 OpenCC。
- 架構分析階段未修改產品行為、資料表或 installer；後續 baseline 只加入 CMake test wiring 與必要的 Windows test compatibility 修正，未修改輸入法 production behavior。
- Release x64 與 Win32/x86 均成功建置 `McBopomofoTIP_v2.dll`、`McBopomofoServer.exe`、`McBopomofoConfig.exe`。
- 頂層 CTest 實際註冊的 6 個測試全部通過。
- ARM64 在 CMake `project()` 階段失敗，原因是本機 Visual Studio 沒有 ARM64 MSVC build tools；尚未進入專案編譯。這也使要求三架構輸入檔的 MSI 無法在本機完成。
- 現行架構是真正的 TSF inline composition：組字文字由 Client DLL 透過 `ITfContextComposition` / `ITfRange` 寫進 host 的 TSF document context，沒有另開組字 textbox。
- 現行 `[`、`]` 在全形標點模式已分別映射為 `「`、`」`；半形標點模式則保持 `[`、`]`。映射位於語言模型資料表，不是硬編碼 UI。
- 現行已有短期的 `UserOverrideModel`：選字後會用最多兩個前置節點的有限上下文調整之後的候選，但只存在記憶體、容量 500、半衰期 1.5 小時，Server 結束即消失。
- 永久資料已有 `%APPDATA%\WinMcBopomofo\user.txt`、`exclude.txt`、`phrases-replacement.txt` 與 `mcbopomofo.ini`；一般選字不會自動把新詞寫進 `user.txt`。

## 2. 系統架構

```text
Windows / TSF host（Notepad、瀏覽器等）
  │  WM/TSF key event + ITfContext
  ▼
Client: McBopomofoTIP_v2.dll
  │  Named-pipe IPC：KeyEventPayload / StateUpdatePayload
  ▼
Server: McBopomofoServer.exe（單一背景程序）
  ├─ InputController：輸入狀態、候選互動、UI payload 投影
  ├─ KeyHandler：注音、標點、ReadingGrid、選字、短期偏好
  ├─ McBopomofoLM / UserPhrasesLM / ReadingGrid：詞彙與 Viterbi walk
  ├─ LanguageModelLoader：內建與使用者模型載入、檔案更新
  └─ CandidateWindow / TooltipWindow：自繪 popup
  │
  └──────── StateUpdatePayload ────────► Client
                                         ├─ TSF inline composition / commit
                                         └─ TSF UIElement candidate/reading

ConfigApp: McBopomofoConfig.exe
  └─ 寫入 INI，再以 named pipe / broadcast 要求 Server reload
```

主要責任邊界：

- [`src/Client`](../src/Client)：載入每個 host process 的 TSF TIP COM DLL，只做 TSF/COM、key interception、caret geometry、IPC 與把 Server state 寫回 host。
- [`src/Server`](../src/Server)：單例背景程序；擁有輸入法狀態、語言模型、候選決策、設定與 popup UI。
- [`src/Common`](../src/Common)：Client/Server 共用 IPC payload、serialization、named pipe 與 UTF helper。
- [`src/ConfigApp`](../src/ConfigApp)：Win32 dialog/resource 型設定程式。
- [`data`](../data)：內建 LM、標點、關聯詞、字形變體與 dictionary-service 設定。
- [`installer`](../installer)、[`scripts`](../scripts)：WiX MSI 與開發/手動安裝流程。

### 2.1 TSF TIP 生命週期

入口在 [`src/Client/dllmain.cpp`](../src/Client/dllmain.cpp)：

1. `DllMain` 保存 module handle。
2. `DllGetClassObject` 回傳 class factory；factory 建立 `McBopomofoTIP`。
3. `McBopomofoTIP::ActivateEx` 保存 `ITfThreadMgr` / client id，註冊 `ITfKeyEventSink`、thread/focus/compartment sinks，建立四個 language-bar button，打開 keyboard compartment，取得 `ITfUIElementMgr`，並建立 candidate/reading UIElement objects。
4. host focus、keyboard compartment 與 thread focus 變化會同步狀態；失焦或關閉輸入法會要求 Server reset，避免 composition 留在錯誤 context。
5. `Deactivate` 結束 UIElement、移除 language-bar item、解除 sinks、release composition、thread manager 與 COM references。
6. `DllCanUnloadNow` 依 DLL reference count 決定是否可卸載。

`DllRegisterServer` / `DllUnregisterServer` 則串接 [`src/Client/Register.cpp`](../src/Client/Register.cpp) 的 COM、profile 與 TSF category 註冊。

## 3. Key event 完整路徑

1. TSF 先呼叫 `McBopomofoTIP::OnTestKeyDown`（[`src/Client/McBopomofoTIP.cpp`](../src/Client/McBopomofoTIP.cpp)）。有 composition/candidate 時傾向吃下按鍵；空狀態下會讓一般 host editing key 通過，輸入法快捷鍵除外。
2. `OnKeyDown` 取得 virtual key、Shift/Ctrl、以目前 keyboard layout 經 `ToUnicode` 得到的 ASCII，以及 owner window。
3. Client 透過 TSF `GetTextExt` 取得目前 selection/composition range 的螢幕座標；失敗時退回 selection 或 Win32 caret helper。矩形一併放入 `IPC::KeyEventPayload`。
4. [`src/Common/NamedPipe.*`](../src/Common) 與 [`src/Common/Ipc.*`](../src/Common) 將 payload 同步送到 Server。
5. [`src/Server/main.cpp`](../src/Server/main.cpp) 的 pipe handler 反序列化，經 [`src/Server/WindowsKeyBridge.cpp`](../src/Server/WindowsKeyBridge.cpp) 轉成內部 `Key`，呼叫 `InputController::handleKey`。
6. [`src/Server/InputController.cpp`](../src/Server/InputController.cpp) 先處理候選窗/特殊狀態，再把一般輸入交給 `KeyHandler::handle`；state callback 進入 `enterNewState_`。
7. `buildStateUpdatePayload_` 將 engine state 投影成 composition、commit、candidate、tooltip 與控制旗標，序列化回 Client。
8. Client 依 `consumed` / `commit` 決定 TSF 是否吃鍵，並以 `applyStateToContext_` 啟動同步 read-write edit session。

風險點：Client 的 `OnKeyDown` 內有同步 named-pipe round trip，回來後又要求同步 TSF edit session；Server 卡頓會直接變成 host 打字延遲。

## 4. TSF inline composition 與 commit

核心在 [`src/Client/StateEditSession.cpp`](../src/Client/StateEditSession.cpp) 的 `CStateEditSession::DoEditSession`：

- 第一次 composition：由 `ITfInsertAtSelection` 取得插入 range，使用 `ITfContextComposition::StartComposition` 建立 `ITfComposition`。
- 更新 composition：對既有 composition range 呼叫 `ITfRange::SetText`，再設定 TSF display attribute、marked range 與 caret position。
- commit：把文字寫進 active composition range，collapse selection，再呼叫 `EndComposition`。
- 無既有 composition 的直接 commit：先用 `TF_IAS_QUERYONLY` 安全取得 range，建立短暫 composition，寫入後立即結束。
- clear/reset：清空 range 並結束 composition。

因此 Server 只產生 UTF-8 `composingBuffer`、cursor/mark 與 commit string；實際文字所有權仍在 host 的 TSF document context。未來做個人化時應保持這個 payload contract，不需也不應新增獨立組字視窗。

需特別保護 UTF-8 code-point/byte index 與 Windows UTF-16 code-unit index 的轉換；這是 emoji、罕用字、variation selector 與 marked-range bug 的高風險區。

## 5. Candidate / reading UI

此專案同時保留兩條互補路徑：

1. **標準 TSF UIElement**：`StateEditSession` 更新 [`src/Client/TsfUiElement.*`](../src/Client) 的 `CCandidateListUIElement` / `CReadingInformationUIElement`，用 `BeginUIElement`、`UpdateUIElement`、`EndUIElement` 發布給 TSF/host。host 選字再透過 IPC 回 Server。
2. **Server 自繪 popup**：[`src/Server/CandidateWindow.*`](../src/Server) 與 `TooltipWindow.*` 由 `ServerPopupController` 在 Server UI thread 管理。Client 傳回 caret anchor rect；`MoveWindows` 預設放在 caret 下方 10 px，超出 monitor work area 時翻到上方，並做水平 clamp。

自繪 candidate 使用 Direct2D/DirectWrite，保留 GDI fallback。UI state、geometry、window thread ownership 分散在 Client edit session、IPC 與 Server popup controller，是未來修改 UI 時最容易出現 host-specific race 或座標錯誤的區域。

## 6. 注音、ReadingGrid、語言模型與選字

### 6.1 注音輸入與 walk

[`src/Server/KeyHandler.cpp`](../src/Server/KeyHandler.cpp) 持有 Bopomofo reading buffer、`ReadingGrid`、LM 與 `UserOverrideModel`：

1. `reading_.isValidKey` / `combineKey` 累積注音。
2. 調號完成或 reading 非空時按 Space，組成 syllable。
3. `lm_->hasUnigrams(syllable)` 驗證讀音。
4. `grid_.insertReading(syllable)` 插入 reading；`walk()` 重算最佳斷詞。
5. 若 `UserOverrideModel::suggest` 有有限上下文建議，先 override 該 candidate，再 walk 一次。
6. `buildInputtingState` 以 walk nodes 加上尚未完成的 reading 形成 composition。

[`src/Server/Engine/gramambular2/reading_grid.cpp`](../src/Server/Engine/gramambular2/reading_grid.cpp) 的 `ReadingGrid::walk` 是 dynamic programming / Viterbi 類型的最大分數路徑；node 分數來自 LM unigram。`candidatesAt` 取得游標位置可覆蓋的 nodes，並穩定排序較長 spanning length。

### 6.2 LM 合併順序

[`src/Server/Engine/McBopomofoLM.cpp`](../src/Server/Engine/McBopomofoLM.cpp) 的 `getUnigrams` 合併：

- excluded phrases；
- user phrases；
- global built-in LM；
- macro / phrase replacement / OpenCC 等後處理。

同值會去重。使用者多音節詞優先於 global 候選；單音節使用者詞會以 global top score 加上極小增量，避免過度提高單字而破壞長詞斷詞。

### 6.3 選字

- `InputController` 管理 candidate cursor、選字鍵、Space 翻頁、方向鍵、JK/HL navigation、字典、提升/排除詞彙等 UI interaction。
- `selectCandidate_` 交給 `KeyHandler::candidateSelected`；後者呼叫 `pinNode` 對 grid override、重新 walk，回到 inputting/associated state。
- 一般模式的選字主要是改寫尚未 commit 的 grid，不等於立即保存永久 user phrase；Enter 或後續 commit 才把 composition 送回 Client。

## 7. 標點與 `[` / `]`

`KeyHandler::handle` 使用特殊 LM key，而非 C++ switch 直接寫死字元：

- `` ` `` 開啟 `_punctuation_list`。
- Ctrl 標點前綴：`_ctrl_punctuation_`。
- 半形模式依 keyboard layout / generic `_half_punctuation_` 查找。
- 全形模式依 keyboard layout / generic `_punctuation_` 查找。
- `handlePunctuation` 把特殊 reading 插進 grid，再 walk；重複標點設定可打開該標點的候選清單。

目前 [`data/data.txt`](../data/data.txt) 已包含：

```text
_half_punctuation_[ [ 0.0
_half_punctuation_] ] 0.0
_punctuation_[ 「 0.0
_punctuation_] 」 0.0
```

也有 `_punctuation_list_[` / `_punctuation_list_]` 的替代候選。因此「`[` → `「`、`]` → `」`」不是待實作功能，而是現行全形預設；若觀察到不同結果，優先檢查 `HalfWidthPunctuationEnabled`、keyboard layout-specific key 與實際載入的 `data.txt`。

Plain Bopomofo 使用 [`data/data-plain-bpmf.txt`](../data/data-plain-bpmf.txt)，未來若改內建標點資料，兩份資料需一併評估並加 regression test。

## 8. 使用者偏好、詞彙與持久化

### 8.1 短期自動選字偏好

[`src/Server/Engine/UserOverrideModel.*`](../src/Server/Engine) 已實作選字觀察：

- `KeyHandler::pinNode` 比較 override 前後 walk；低於分數門檻的詞不觀察。
- 觀察 key 由目前 node 加最多兩個前置 nodes 的 `(reading,value)` 組成；遇標點視為句界。
- 長度超過 3 字的 override 不觀察。
- LRU capacity 500，half-life 5,400 秒（1.5 小時），約 20 個 half-lives 後視為完全衰減。
- 只存在 Server process 記憶體；類別沒有 load/save/serialization，Server 結束即遺失。

它已符合「有限上下文、不保存完整句子」的方向，但不是永久個人化。

### 8.2 永久檔案

[`src/Server/PathCompat.h`](../src/Server/PathCompat.h) 使用 `CSIDL_APPDATA`，資料夾為：

```text
%APPDATA%\WinMcBopomofo\
  mcbopomofo.ini
  user.txt
  exclude.txt
  phrases-replacement.txt   # advanced；存在時才啟用
```

[`src/Server/LanguageModelLoader.cpp`](../src/Server/LanguageModelLoader.cpp) 啟動時建立/載入 `user.txt`、`exclude.txt`；Server file reloader 約每秒檢查 timestamp 並 reload。格式為 UTF-8 的 `value reading` 行。

- `user.txt` / `exclude.txt`：持久；可由 marking/boost/exclude 操作修改。
- `phrases-replacement.txt`：持久；手動進階功能。
- 一般 candidate selection：只更新記憶體中的 `UserOverrideModel`，不會自動 append 到 `user.txt`。
- 現行沒有個人詞庫 import/export UI。
- MSI 與 uninstall scripts 不會刪除 AppData user directory；重裝後資料通常仍在。未來也應保持「預設保留、明確 opt-in 才刪除」。

### 8.3 隱私邊界

永久學習建議只保存：`reading`、選定詞彙、計數、最後使用時間、必要的至多 1–2 個前置 token/context hash 或結構化 node；不要保存完整 composing buffer、commit sentence、host document、視窗標題或應用程式內文。

Server logging 預設關閉，但 `LanguageModelLoader` 的 INFO log 會輸出新增/排除 phrase 與 reading。未來若加入學習資料與 telemetry，需先明訂 log redaction；完整 composition 不應進 log。

## 9. 設定系統

[`src/Server/Settings.cpp`](../src/Server/Settings.cpp) 用 Win32 profile API 讀寫 `%APPDATA%\WinMcBopomofo\mcbopomofo.ini`，分為 `General`、`UI`、`Server`：

- input mode / keyboard layout；
- cursor、Esc、Enter、associated phrase 行為；
- 半形標點、繁簡轉換、注音字形標註；
- candidate keys/count/navigation、候選窗方向與字級；
- shift toggle、error beep、server logging。

`Settings::applyTo(InputController&)` 是 Server 設定進入 engine/UI 的集中邊界。candidate keys 目前只接受三套固定字串，沒有 arbitrary key mapping schema。

[`src/ConfigApp/main.cpp`](../src/ConfigApp/main.cpp) 是 Win32 dialog procedure；[`McBopomofoConfig.rc`](../src/ConfigApp/McBopomofoConfig.rc) 與 [`resource.h`](../src/ConfigApp/resource.h) 定義畫面。控制項變更會 save INI，再以 named pipe `RELOAD_SETTINGS` / broadcast 通知 Server；Server 另有週期性 reload 保底。

## 10. 安裝、註冊與移除

### 10.1 COM / TSF 註冊

[`src/Client/Register.cpp`](../src/Client/Register.cpp)：

- 寫入 COM `InProcServer32`。
- `ITfInputProcessorProfileMgr::RegisterProfile` 註冊 zh-TW (`0x0404`) profile。
- 註冊 keyboard、display attribute、secure mode、UIElement、input-mode compartment、COM-less、system-tray、immersive 等 TSF categories。
- unregister 以相反順序移除 profile、categories 與 COM registration。

若 MioIME 要和原 Win-McBopomofo 並存，必須產生新的 CLSID、profile GUID、component GUID/UpgradeCode 與 registry/run 名稱；直接沿用會互相覆蓋。這不是適合當第一個改動的項目。

### 10.2 MSI

[`installer/installer.wxs`](../installer/installer.wxs) 是 WiX 7 per-machine installer：

- 安裝 x86、x64、ARM64 的 TIP/Server/ConfigApp、data 與 OpenCC dictionaries。
- 按 native architecture 寫 HKCU Run entry、Start Menu shortcut。
- install 時用正確位元數的 `regsvr32` 做 deferred elevated registration；remove 前 unregister。
- 關閉 TIP host / Server，支援 MajorUpgrade；安裝後非同步啟動 native Server。

[`build_msi.ps1`](../build_msi.ps1) 先建三架構與 OpenCC dictionaries，再把三套 binaries 綁進 MSI。任一架構缺檔就不會產生 MSI。

### 10.3 開發安裝與移除 script

- [`install.ps1`](../install.ps1)：需要系統管理員；停止程序、建置/stage、設定 `ALL APPLICATION PACKAGES` read ACL、註冊各架構 TIP、重啟 `ctfmon` 與 Server。
- [`scripts/setup.ps1`](../scripts/setup.ps1)：從 staged `dist` 互動式安裝、註冊、Run entry 與啟動。
- [`scripts/uninstall.ps1`](../scripts/uninstall.ps1)：停止程序、unregister、刪 Run entry，可刪指定 install directory；不刪 AppData user data。

## 11. 建置與測試 baseline

### 11.1 本機工具

- Windows x64，非 elevated shell。
- CMake 4.2.2。
- 可用的 VS 2022 Build Tools 17.5 / MSVC 19.35 / v143，Windows SDK 10.0.22000.0。
- VS 安裝中有 x64/x86 C++ toolchain，沒有 `Microsoft.VisualStudio.Component.VC.Tools.ARM64`。
- WiX 7.0.0 已裝至 user-local tool directory，EULA 已接受，UI/Util extensions 7.0.0 已安裝；repository 未因此變更。

### 11.2 結果矩陣

| Target | Configure | Release build | 結果 |
|---|---:|---:|---|
| x64 | pass | pass | TIP、Server、ConfigApp 皆產生 |
| Win32/x86 | pass | pass | TIP、Server、ConfigApp 皆產生 |
| ARM64 | fail | 未開始 | VS ARM64 MSVC component 缺少，CMake generator 無 ARM64 platform |
| WiX MSI | prerequisite blocked | 未產生 | script 成功跑完 x64/x86，於 ARM64 configure 停止 |

已驗證的 x64 產物：

```text
build_verify/bin/Release/McBopomofoTIP_v2.dll
build_verify/bin/Release/McBopomofoServer.exe
build_verify/bin/Release/McBopomofoConfig.exe
```

完整 MSI 的唯一已知 blocker 是安裝 Visual Studio ARM64 C++ build tools。這需要 elevated Visual Studio Installer；本次非管理員執行環境無法補裝。沒有偽造 ARM64 binary，也沒有修改 build script 跳過架構。

建置有既存 warnings（BopomofoBraille narrowing、OpenCC/Marisa narrowing、Mandarin conditional assignment、unused parameter、ConfigApp resource macro redefinition），但專案明確使用 `/WX-`，未阻止建置。它們應建立 warning baseline，不能在功能 PR 中一次大量清理。

### 11.3 CTest

執行：

```powershell
ctest --test-dir build_verify -C Release --output-on-failure
```

結果：6/6 passed，0 failed，總時間約 1.42 秒。

| Test | 結果 |
|---|---|
| CandidateWindowTest | pass |
| BugReproTest | pass |
| IpcTest | pass |
| ConfigControlStateTest | pass |
| PipeTest | pass |
| InputMacroTest | pass |

重要 coverage gap：Engine 內另有 `McBopomofoLMTest`、`UserOverrideModelTest`、`UserPhrasesLMTest`、`reading_grid_test`、Mandarin、Big5、ChineseNumbers、Braille 等測試原始碼與子目錄 CMake，但 root build 的 [`src/Server/CMakeLists.txt`](../src/Server/CMakeLists.txt) 直接列入 engine sources，沒有走 [`src/Server/Engine/CMakeLists.txt`](../src/Server/Engine/CMakeLists.txt)；所以它們不在目前頂層 CTest，也不在現行 CI 的 ctest coverage 中。6/6 代表「已註冊測試全過」，不代表核心 engine 測試都跑過。

## 12. 未來功能的最小侵入 extension points

| 需求 | 建議切入點 | 不建議的做法 |
|---|---|---|
| 固定標點 mapping | `data/data.txt`、`data/data-plain-bpmf.txt`、`KeyHandler::handlePunctuation`，先加 regression test | 在 Client `OnKeyDown` 直接換字，會繞過 engine state/LM |
| 使用者自訂 key mapping | `Settings` schema → ConfigApp → `Settings::applyTo` → 一個 Server-side punctuation overlay；保留 built-in LM fallback | 每次設定都重寫 shipped `data.txt`；或把 mapping 放進 TIP DLL |
| 自動記住選字 | `KeyHandler::pinNode` / `UserOverrideModel::observe` 是 observation boundary；新增獨立、versioned persistence store | 把完整 composition/commit sentence 寫入歷史 |
| 自動學新詞 | 由 ReadingGrid walk nodes 產生有限長度 `(reading,value,count)`；設最小次數、最大詞長、衰減/容量，再以 LM overlay 注入 | 每次 commit 都直接 append 整句到 `user.txt` |
| 有限上下文加權 | 先延伸 `UserOverrideModel` 的兩節點 context/scoring；必要時再引入 LM scoring overlay | 第一版直接改 ReadingGrid/Viterbi 核心算法 |
| 永久個人詞庫 | 延用 `LanguageModelLoader`、`UserPhrasesLM`、`McBopomofoLM::getUnigrams`；頻率 metadata 另用 atomic/versioned store | 讓多個 process 直接並行 append、無 lock/backup |
| Import/export | ConfigApp 新按鈕 + `LanguageModelLoader` validation/atomic replace；只匯出 user words、readings、counts、必要 context | 匯出 log、完整句子、host 資訊或整個 AppData 目錄 |
| 保持 inline composition | 維持 `InputState` → `StateUpdatePayload` → `StateEditSession` contract | 新增 composition textbox 或讓 Server 操作 host document |

建議為個人化建立的新 store 由 Server 單一擁有，採 atomic temp-write + replace、version 欄位、上限、損毀復原與明確資料字典；Client 不保存內容。既有 `user.txt` 可維持手動詞庫與相容性，短期選字頻率另存，避免把兩種語意混在一起。

## 13. 最高風險項目

1. **TSF host compatibility / reentrancy / latency**：同步 IPC 與同步 edit session 都在 host 打字路徑；需測 Notepad、Office、Chromium、Firefox、UWP/WinUI、elevated/secure fields。
2. **UTF-8 ↔ UTF-16 index**：composition cursor、marked range、surrogate pair/variation selector 可能錯位或越界。
3. **雙候選 UI 路徑**：TSF UIElement 與 Server popup 的 state、selection、DPI、monitor geometry 和 thread timing 必須一致。
4. **Server 是全域單例**：多個 host process 共用 engine state；focus/reset、同步 pipe mutex 與 stale context 需要整合測試。
5. **個人化品質與隱私**：過度學習會污染分詞/排名；不當 persistence/logging 會保存完整輸入內容。
6. **持久檔案可靠度**：file watcher、memory map、外部編輯與 atomic replace 的協調不足。`LanguageModelLoader::removePhraseFromFile` 在 Windows 以 `std::filesystem::rename(temp, existingDestination)` 取代既有檔案，行為需專門驗證；候選 boost/exclude 的反向移除可能受影響。
7. **測試沒有完整接線**：核心 LM、ReadingGrid、UserOverrideModel 測試未進頂層 CTest/CI；在改 ranking 前這是實質風險。
8. **安裝/身份識別**：x86/x64/ARM64 COM 註冊、ACL、host process lock、unsigned MSI，以及 MioIME 若並存時必須換所有 identity GUID。
9. **第三方授權包裝**：目前 MSI license dialog 只由 root `LICENSE.txt` 轉成 RTF；OpenCC 與實際連結依賴的 notice/license 尚未成為 installer artifact。

## 14. 授權結論

### 主專案

根目錄 [`LICENSE.txt`](../LICENSE.txt) 是 MIT License。可使用、複製、修改、合併、發布、散布、再授權與販售，因此可 fork、改名為 MioIME、做個人版或散布 binary/source。義務是：所有 copies 或 substantial portions 必須保留原 copyright 與 MIT permission notice；免責條款也要保留。

實務建議：

- 保留原始 file headers 與 root MIT license；新增 MioIME 自己的 copyright，不要取代上游 notice。
- README / About / third-party notices 明確寫「based on OpenVanilla McBopomofo / win-mcbopomofo」。
- 改名本身允許，但 MIT 不授與商標權；不要暗示是 OpenVanilla 官方發行。
- 若公開 source，清楚標示 fork commit 與修改範圍，方便履約與追蹤 upstream。

### OpenCC 與 transitive dependencies

[`third_party/OpenCC/LICENSE`](../third_party/OpenCC/LICENSE) 是 Apache License 2.0。散布 source/object 時須附 license、保留適用 notices，修改過的 OpenCC files 要有 prominent change notice；Apache 2.0 提供有條件的 patent license，但不授與商標使用權。

OpenCC tree 另包含 marisa（BSD-2-Clause OR LGPL-2.1-or-later）、googletest、benchmark、pybind11、cppjieba/limonp 等 license files。最終 binary 實際包含哪些依賴應由 link/package manifest 決定，再生成 `THIRD_PARTY_NOTICES`；不要直接把整個 submodule 中只供測試/建置的依賴都宣稱為 runtime，也不要漏掉靜態連結的 runtime dependency。

目前 `build_msi.ps1` 僅把 root MIT license 做成 MSI RTF，且 installer 安裝 OpenCC library/data，這是公開散布前應補的 compliance 項目。本節是工程面判讀，不是法律意見。

## 15. 如果只允許一個最小功能

建議先做：**只讓左右方括號的一組輸出樣式可設定**，例如 `[` / `]` 可選 `「」`（維持現行預設）、`『』` 或 literal `[]`；先不要做任意 keymap editor。

理由：

- 直接對準未來「使用者自訂 key mapping」，但範圍可控。
- 不碰 TSF Client、IPC payload、ReadingGrid、Viterbi、LM ranking、永久學習或隱私資料。
- 可驗證完整設定鏈：ConfigApp → INI → Settings → InputController/KeyHandler。
- 現行 default 已是 `「」`，因此向下相容；功能關閉時所有行為完全不變。
- 做完可從兩個固定 keys 推廣成通用 punctuation overlay，而不必推翻第一版。

預計修改檔案：

- `src/Server/Settings.h`、`src/Server/Settings.cpp`：加入一個小型 enum/INI key 與 validation。
- `src/Server/InputController.h`、`src/Server/InputController.cpp`：把設定傳給 `KeyHandler`；也可只增加薄 setter。
- `src/Server/KeyHandler.h`、`src/Server/KeyHandler.cpp`：在既有 punctuation lookup 前處理這兩個 keys，其他情況仍走 LM data fallback。
- `src/ConfigApp/main.cpp`、`src/ConfigApp/McBopomofoConfig.rc`、`src/ConfigApp/resource.h`：加入單一選項。
- `tests/` 與 root `CMakeLists.txt`：新增「現行 default、每個選項、half-width mode、其他 punctuation 不受影響」的 regression tests。

不需修改 `src/Client/StateEditSession.cpp` 或建立任何 composition window。開始這項功能前，應先把 Engine tests 接進 root CTest；那是測試基礎修正，不算 MioIME 使用者功能。

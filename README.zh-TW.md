# VolRoute

[English](README.md) | 繁體中文

VolRoute 是一個輕量的 Windows 系統匣音訊小工具，用來依應用程式管理音量。從系統匣開啟的精簡面板可以調整系統輸出與輸入音量、選擇預設輸出與輸入裝置，並設定每個應用程式的音量、靜音狀態、輸出裝置與輸入裝置。設定會以每個應用程式的規則保存，下次應用程式啟動時自動套用。

## 功能

- 每個應用程式的音量與靜音，規則以執行檔完整路徑為鍵。
- 每個應用程式的輸出路由與輸入路由；路由寫入 Windows 的持久化端點設定，並保留在 VolRoute 規則中，供未執行的應用程式預先設定。
- 選擇系統預設輸出與輸入裝置。
- 從面板控制系統主音量與靜音。
- 從面板控制預設輸入裝置的輸入音量與靜音。
- 系統匣滑鼠滾輪快捷調整主音量：每格調整 2%（可設定），顯示 1.5 秒的螢幕顯示（OSD），調高音量時自動解除靜音。
- 與 Windows 雙向同步：從面板、Windows 音量混合器、快速設定、硬體音量鍵或 Windows 應用程式音量與裝置偏好設定所做的變更，都會反映到面板與 VolRoute 規則。
- 介面語言跟隨 Windows 顯示語言（繁體中文或英文），也可從系統匣選單覆寫。
- 淺色、深色與跟隨系統主題，並支援高對比色彩。
- 開機啟動選項寫入目前使用者的 Run 機碼。
- 系統匣圖示為執行期繪製的圓角混音器徽章，與 Windows 喇叭圖示不同，靜音時加上斜線；不依賴圖片或資源檔。
- 不輪詢：音訊變更透過 Core Audio 通知送達，UI 延遲建立，只有 OSD 使用計時器。

## 系統需求

- Windows 10 2004 版（組建 19041）或更新版本；建議使用 Windows 11。
- x64 組建，靜態 C 執行階段。
- 輸出與輸入裝置選擇需要 Windows 的持久化端點 API。路由變更只會套用到目前擁有使用中音訊工作階段的處理程序；對於沒有音訊工作階段的處理程序，Windows 會以 `E_INVALIDARG` 拒絕。

## 建置

前置需求：

- Visual Studio 2022 Build Tools，搭配「使用 C++ 的桌面開發」工作負載（MSVC v143 與 Windows 10/11 SDK），包含 Visual Studio 內附的 CMake 元件，或另行安裝 CMake 3.24 以上版本。
- PowerShell 5.1 以上版本。

建置使用 CMake 預設集，首次設定時會透過 `FetchContent` 下載 nlohmann/json 3.11.3 與 GoogleTest 1.14.0。

```powershell
.\scripts\build.ps1
```

建置單一目標或 Debug 設定：

```powershell
.\scripts\build.ps1 -Target VolRoute
.\scripts\build.ps1 -Configuration Debug
```

產物位於 `build\vs2022\Release\VolRoute.exe`。

腳本會先在 `PATH` 尋找 `cmake.exe` 與 `ctest.exe`，找不到時才透過 `vswhere.exe` 使用 Visual Studio 內附的版本。

## 打包與發布

建立包含 `VolRoute.exe`、兩份 README 與 `docs` 的免安裝發行壓縮檔：

```powershell
.\scripts\package.ps1 -Version v1.0.0
```

壓縮檔與 SHA-256 檢查碼會輸出到 `dist\VolRoute-v1.0.0-win-x64.zip` 與 `dist\VolRoute-v1.0.0-win-x64.zip.sha256`。推送 `v1.0.0` 這類標籤時，`.github/workflows/release.yml` 會自動建置、執行單元測試、打包並建立 GitHub Release。關於儲存庫公開或私人、手動發布與發布前檢查清單，請見[發布流程](docs/releasing.md)。

## 使用方式

- 左鍵點擊系統匣圖示可開啟或關閉面板。面板會固定在工作區右下角、工作列上方，失焦或按下 Esc 時關閉。
- 右鍵點擊系統匣圖示可開啟選單：開啟面板、切換開機啟動、選擇介面語言或結束程式。
- 面板由上到下包含：
  - 系統預設輸出列：同一列依序為輸出裝置選擇器、主靜音按鈕、主音量滑桿與百分比。
  - 系統預設輸入列：同一列依序為輸入裝置選擇器、輸入靜音按鈕、輸入音量滑桿與百分比。
  - 應用程式清單。只列出目前有播放或錄音音訊工作階段的應用程式；其他應用程式已儲存的規則仍會保留，並在下次開啟工作階段時套用。每一列顯示應用程式圖示與名稱、音量百分比、靜音按鈕、音量滑桿、輸出裝置標籤；應用程式使用輸入裝置時，另顯示輸入裝置標籤。在標籤選單選擇「跟隨系統預設」即可移除應用程式路由。
- 面板內的滑鼠滾輪：
  - 游標位於主音量滑桿上時，每格調整主音量 `wheelStepPercent` 百分比，顯示 OSD，並在調高音量時解除主靜音。
  - 游標位於輸入音量滑桿上時，每格調整輸入音量 `wheelStepPercent` 百分比，並顯示帶有麥克風圖示的 OSD。
  - 游標位於應用程式音量滑桿上時，每格調整該應用程式音量 `wheelStepPercent` 百分比並儲存規則。
  - 游標位於音量滑桿以外的位置時不會調整音量；應用程式清單需要捲動且游標位於清單區域時捲動清單。
- 游標位於系統匣圖示上時，可用滑鼠滾輪調整主音量。每格調整 `wheelStepPercent` 百分比（預設 2），顯示 OSD 1.5 秒，並在調高音量時解除主靜音。`wheelEnabled` 設定控制此系統匣快捷；面板內滾輪一律使用 `wheelStepPercent`。
- 新註冊的系統匣圖示可能會被 Windows 11 放入溢位區。將圖示拖到工作列上可保持可見；系統匣滾輪快捷與左鍵開啟功能需要圖示位於工作列或已開啟的溢位區中才能操作。

## 設定

VolRoute 的設定檔位於 `%APPDATA%\VolRoute\settings.json`。寫入時先寫入暫存檔，再以 `MoveFileExW` 原子替換。設定環境變數 `VOLROUTE_DATA_DIR` 可改用其他目錄，端對端測試即以此隔離資料。

```json
{
  "version": 1,
  "settings": {
    "language": "system",
    "wheelEnabled": true,
    "wheelStepPercent": 2,
    "theme": 0
  },
  "apps": {
    "c:\\program files\\example\\player.exe": {
      "volume": 0.3,
      "muted": false,
      "outputDeviceId": "{0.0.0.00000000}.{...}",
      "inputDeviceId": ""
    }
  }
}
```

- `language`：`system`、`zh-TW` 或 `en`。
- `wheelStepPercent`：1 到 20 的整數。
- `theme`：`0` 跟隨系統、`1` 淺色、`2` 深色。
- `apps` 的鍵為轉成小寫的執行檔絕對路徑。
- `volume` 是 WASAPI 純量值，範圍 0.0 到 1.0（百分比除以 100）。`outputDeviceId` 與 `inputDeviceId` 是 Core Audio 端點識別碼；空字串代表跟隨系統預設。
- 當應用程式規則的所有欄位皆為空時，該筆資料會自動移除。

## 規則與 Windows 狀態的互動

- 主音量與主靜音，以及輸入裝置音量與靜音，都屬於 Windows 端點狀態，不會重複保存在規則中。從面板、快速設定、Windows 設定或硬體控制項調整預設輸入裝置的音量或靜音時，會透過端點音量通知反映到面板；系統匣圖示與提示文字只代表主輸出音量。
- 應用程式音量與靜音屬於 Windows 工作階段狀態；Windows 沒有提供為未執行應用程式預設音量的 API，因此由 VolRoute 保存在規則中。新的播放工作階段出現時，會套用一次規則的音量與靜音。之後從 Windows 音量混合器所做的變更會透過 `IAudioSessionEvents` 偵測並寫回規則；從面板所做的變更則立即更新規則。
- 應用程式路由由 Windows 透過未公開的 `Windows.Media.Internal.AudioPolicyConfig` 啟用處理站（`SetPersistedDefaultAudioEndpoint` / `GetPersistedDefaultAudioEndpoint`）持久保存。VolRoute 會將路由套用到該執行檔所有執行中的處理程序，並將路由保存在規則中，以便面板顯示與套用到新處理程序。若非空的路由規則與 Windows 持久化路由不同，則以 Windows 的值為準並更新規則。清除路由會移除規則欄位，並以空字串清除持久化端點。
- 透過 VolRoute 切換系統預設裝置時，會同時設定 console、multimedia 與 communications 三種角色。Windows 原本允許分開設定這些角色。
- 「跟隨系統預設」一律對應空白的裝置識別碼。

## 限制

- 獨佔模式音訊串流會繞過 Windows 音訊引擎，無法控制。
- 受保護內容路徑可能不允許變更路由或音量。
- 系統音效（處理程序識別碼 0）與 Windows 音訊裝置圖形隔離程序（`audiodg.exe`）會略過。
- 應用程式目前擁有擷取工作階段、具有輸入路由規則，或出現在 Windows 近期麥克風清單且執行檔仍存在或執行中時，才會顯示輸入控制項。
- 只有目前擁有播放或錄音工作階段的應用程式會出現在清單中；單純執行但沒有音訊串流的應用程式不會列出。

## 測試

執行單元測試：

```powershell
.\scripts\test.ps1
```

以預設安全模式執行端對端測試：

```powershell
.\scripts\e2e.ps1
```

安全模式不會變更系統主音量、主靜音、輸入音量、輸入靜音或預設裝置。播放輔助程式在發出聲音前會先被路由到虛擬輸出裝置（例如 VB-Audio Virtual Cable），只執行不會改動系統音訊設定的檢查；會修改系統音訊的檢查會標示為略過。

若要包含系統層級的音訊檢查（主音量滑桿、主靜音、輸入音量滑桿、輸入靜音、預設裝置切換、系統匣滾輪與 OSD），請先關閉任何不希望被聽到的音訊，再執行：

```powershell
.\scripts\e2e.ps1 -AllowAudioChanges
```

測試執行器會備份並還原主音量、主靜音、輸入音量、輸入靜音與兩個預設裝置，也會清除輔助處理程序的持久化路由。

量測效能：

```powershell
.\scripts\perf.ps1
```

腳本會啟動隔離的 VolRoute 執行個體，量測測試管道可連線所需時間、60 秒閒置期間的 CPU 使用率與私有工作集、面板開啟時的私有工作集，以及面板關閉並釋放繪圖資源後的私有工作集，並與目標值比較。

## 文件

- [架構](docs/architecture.md)
- [音訊實作說明](docs/audio.md)
- [測試](docs/testing.md)
- [效能](docs/performance.md)
- [發布流程](docs/releasing.md)

## 專案結構

```text
src/core      純邏輯：規則、清單彙整、設定、在地化、音量曲線、路由同步
src/audio     Core Audio 包裝、通知、持久化路由、預設裝置切換
src/platform  Win32 輔助：系統匣圖示、滾輪鉤子、處理程序、圖示字形、主題、開機啟動、路徑
src/ui        Direct2D/DirectWrite 面板視窗、下拉選單、OSD、版面、主題
src/app       應用程式主控、系統匣選單、訊息迴圈、測試通道
src/res       資訊清單與資源腳本
tests/unit    GoogleTest 單元測試
tests/e2e     TestTone 輔助程式與 VolRoute.E2E 測試執行器
scripts       建置、單元測試、端對端測試、效能與打包腳本
docs          技術文件
```

## 授權條款

MIT 授權條款，詳見 [LICENSE](LICENSE)。

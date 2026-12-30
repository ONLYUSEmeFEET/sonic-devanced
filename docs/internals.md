# SonicN Retail v1.0.14 Binary Atlas (Internals)

Generated automatically by `tools/gen_internals.py` from `build/sonicn_retail_v1.0.14.elf.e32map.json`.

## 1. Canonical Binary Identity

| Field | Value |
|---|---|
| Canonical E32 | `system/apps/sonicn/sonicn.app` (Retail v1.0.14) |
| SHA-256 | `cd39a26ef1d077f2f9b76ca6e62c633b5310781d01f7a50fc72514d5f7a42a35` |
| UID1 / UID2 / UID3 | `0x10000079` / `0x100039CE` / `0x101FB882` |
| CPU / Flags / Tools | `0x2000` (ARMv4/ARMI) / `0x00000003` / `0x00AF0001` |
| Image Base | `0x10000000` |
| `.text` Size / Total Code Size | `0x14F43C` / `0x14F7E8` bytes |
| E32 File Offset Formula | `file_off = 0x7C + (va - 0x10000000)` |
| Export 1 (`NewApplication`) | `0x100163BC` |
| DLL Imports / Resolved | 233 total across 11 DLL blocks (228/233 resolved via Symbian 6.1 SDK) |
| ARM IAT Thunks Matched | 233 / 233 |

## 2. Verified Subsystem Addresses (Retail v1.0.14)

| Virtual Address | Subsystem | Ground-Truth Notes |
|---|---|---|
| `0x10000018`-`0x10000440` | Symbian `CFbsBitmap` / `CFbsBitGc` setup | Creates 12-bit RGB444 (`EColor4K`, mode `0xA`) framebuffers |
| `0x10003248` | Display mode scaler (`switch(mode)`) | Mode 0 (`0x1000326C`) LetterBox 3/4 scale `180x120` (clipped `176x120` at `Y=44`, 44 px bars); Mode 1 (`0x10003B54`) 1:1 crop `176x160` at `Y=24`; Mode 2 (`0x10003CC4`) 3/4 X + 1:1 Y `176x160` at `Y=24`; Mode 3 (`0x10003F44`) 1:1 top-left menu blit |
| `0x10004498` | Display buffer clear | Clears `176x208` N-Gage framebuffer (stride `0x200` bytes) |
| `0x10004544` | Virtual GBA PPU frame composer | Reads virtual `DISPCNT`, `BG0CNT`-`BG3CNT`, `BG0HOFS/VOFS`-`BG3HOFS/VOFS`, `BLDCNT`, `BLDALPHA`, `BLDY` |
| `0x100047C8` | Priority compositor (`prio 3..0`) | Renders regular BGs (`0x10004C08`), affine BGs (`0x10004EB0`), and OBJs (`0x10004F60`), then invokes `0x100078A8` |
| `0x100078A8` | RGB444 brightness/fade post-pass | Applies fade table across 240 visible pixels per row (`stride = 0x200`) |
| `0x10016090`-`0x100163B0` | AppView & bitmap fade helper | Loads `images.mbm`, allocates 12-bit `EColor4K` surfaces, handles RGB444 fade |
| `0x100163BC` | `export_ord_1` (`NewApplication`) | Primary Symbian application factory entry point |
| `0x100163FC` | `CSonicNAppUi::ConstructL` | Checks `User::Language()`, invokes `NOKIAFC`, allocates `CSonicNAppView` (`0x86920` bytes) at `[AppUi + 0x60]` (`vtable = 0x1014EF88`) |
| `0x100165BC` | `NOKIAFC` call site | Calls `NOKIAFC[101f8a5b].DLL` ordinal 1 (retail MMC check) |
| `0x10016990` | `CSonicNAppView::ConstructL` | Initializes window, `CPeriodic`, virtual GBA memory banks, and `images.mbm` |
| `0x100170D8` | `CPeriodic` tick callback | Drives frame update (`0x10017260` -> `0x100172D4` / `0x100180C0`) |
| `0x10018328`, `0x10018420` | `CWindowGc` screen blitters | Blits LetterBox top/bottom borders and `176x208` frame via `[SystemGc + 0xC4]` |
| `0x100188C8` | `CSonicNAppView::OfferKeyEventL` | Maps Symbian scan codes (`0x0E`-`0x11` D-pad, `0x35`/`0x37` A/B, `0x31`/`0x33` L/R, `0xA4`/`0xA5` Start/Select, `0x7F` `#` mode toggle, `0x30` `'0'` mute) |
| `0x100EB2C4` | Audio stream initialization | Calls `MEDIACLIENTAUDIOSTREAM` ordinal 2 (`CMdaAudioOutputStream::NewLegacyL`) |

## 3. Retail Import Summary by DLL

| DLL | Imports | SDK Resolved | Notes |
|---|---:|---:|---|
| `APPARC[10003a3d].DLL` | 4 | 4 | All ordinals resolved from Symbian 6.1 S60 1.2 SDK |
| `AVKON[100056c6].DLL` | 19 | 19 | All ordinals resolved from Symbian 6.1 S60 1.2 SDK |
| `BITGDI[10003b18].DLL` | 6 | 5 | Ord 170 is N-Gage S60 1.2 extension (CFbsBitmapDevice::NewL) |
| `CONE[10003a41].DLL` | 46 | 45 | Ord 318 is N-Gage S60 1.2 extension (CCoeControl) |
| `EFSRV[100039e4].DLL` | 13 | 13 | All ordinals resolved from Symbian 6.1 S60 1.2 SDK |
| `EIKCORE[10004892].DLL` | 55 | 55 | All ordinals resolved from Symbian 6.1 S60 1.2 SDK |
| `ESTLIB[10003b0b].DLL` | 3 | 3 | All ordinals resolved from Symbian 6.1 S60 1.2 SDK |
| `EUSER[100039e5].DLL` | 78 | 78 | All ordinals resolved from Symbian 6.1 S60 1.2 SDK |
| `FBSCLI[10003a15].DLL` | 7 | 6 | Ord 156 is N-Gage S60 1.2 extension (CFbsBitmap::Load) |
| `MEDIACLIENTAUDIOSTREAM[10003996].DLL` | 1 | 0 | Ord 2 confirmed as CMdaAudioOutputStream::NewLegacyL (epoc6) |
| `NOKIAFC[101f8a5b].DLL` | 1 | 0 | Ord 1 is N-Gage retail MMC/license check |

## 4. Canonical Retail Data Files

| File | Role |
|---|---|
| `system/apps/sonicn/sonicn.app` | Main ARMv4T Symbian E32 executable (code + GBA engine data) |
| `system/apps/sonicn/action_char4.bin` | 4bpp 8x8 tile bank (sprites and background tiles) |
| `system/apps/sonicn/action_char8.bin` | 8bpp 8x8 tile bank (256-color tiles) |
| `system/apps/sonicn/etcdata.bin` | BGR555 palettes, tilemaps, metatile chunks, collision/object tables |
| `system/apps/sonicn/snd000.bin`-`snd007.bin`, `snd099.bin` | `KCMA` N-Gage audio banks |
| `system/apps/sonicn/images.mbm`, `volume.mbm` | Symbian multi-bitmap UI assets |

## 5. Complete Import & IAT Map (233 Entries)

| Idx | IAT VA | DLL | Ord | Resolved Symbol |
|---:|---|---|---:|---|
| 0 | `0x1014F43C` | `APPARC` | 3 | `CApaApplication::AppFullName() const` |
| 1 | `0x1014F440` | `APPARC` | 6 | `CApaDocument::Capability() const` |
| 2 | `0x1014F444` | `APPARC` | 27 | `CApaDocument::GlassPictureL()` |
| 3 | `0x1014F448` | `APPARC` | 71 | `CApaDocument::ValidatePasswordL() const` |
| 4 | `0x1014F44C` | `AVKON` | 63 | `CAknAppUi::BaseConstructL(int)` |
| 5 | `0x1014F450` | `AVKON` | 662 | `CAknResourceNoteDialog::ExecuteLD(const TDesC16&)` |
| 6 | `0x1014F454` | `AVKON` | 750 | `CAknAppUi::HandleError(int, const SExtendedError&, TDes16&, T3)` |
| 7 | `0x1014F458` | `AVKON` | 757 | `CAknAppUi::HandleForegroundEventL(int)` |
| 8 | `0x1014F45C` | `AVKON` | 802 | `CAknAppUi::HandleStatusPaneSizeChange()` |
| 9 | `0x1014F460` | `AVKON` | 803 | `CAknAppUi::HandleSystemEventL(const TWsEvent&)` |
| 10 | `0x1014F464` | `AVKON` | 805 | `CAknAppUi::HandleViewDeactivation(const TVwsViewId&, T1)` |
| 11 | `0x1014F468` | `AVKON` | 808 | `CAknAppUi::HandleWsEventL(const TWsEvent&, CCoeControl*)` |
| 12 | `0x1014F46C` | `AVKON` | 1205 | `CAknDocument::OpenFileL(int, const TDesC16&, RFs&)` |
| 13 | `0x1014F470` | `AVKON` | 1206 | `CAknApplication::OpenIniFileLC(RFs&) const` |
| 14 | `0x1014F474` | `AVKON` | 1234 | `CAknApplication::PreDocConstructL()` |
| 15 | `0x1014F478` | `AVKON` | 1254 | `CAknAppUi::PrepareToExit()` |
| 16 | `0x1014F47C` | `AVKON` | 1267 | `CAknAppUi::ProcessCommandL(int)` |
| 17 | `0x1014F480` | `AVKON` | 1348 | `CAknAppUi::Reserved_MtsmObject()` |
| 18 | `0x1014F484` | `AVKON` | 1352 | `CAknAppUi::Reserved_MtsmPosition()` |
| 19 | `0x1014F488` | `AVKON` | 1529 | `CAknAppUi::SetKeyBlockMode(TAknKeyBlockMode)` |
| 20 | `0x1014F48C` | `AVKON` | 2048 | `CAknAppUi::~CAknAppUi()` |
| 21 | `0x1014F490` | `AVKON` | 2053 | `CAknDocument::CAknDocument(CEikApplication&)` |
| 22 | `0x1014F494` | `AVKON` | 2105 | `CAknInformationNote::CAknInformationNote()` |
| 23 | `0x1014F498` | `BITGDI` | 2 | `CFbsBitGc::Activate(CFbsDevice*)` |
| 24 | `0x1014F49C` | `BITGDI` | 23 | `CFbsDevice::CreateContext(CFbsBitGc*&)` |
| 25 | `0x1014F4A0` | `BITGDI` | 112 | `CFbsBitGc::SetDitherOrigin(const TPoint&)` |
| 26 | `0x1014F4A4` | `BITGDI` | 120 | `CFbsBitGc::SetShadowMode(int)` |
| 27 | `0x1014F4A8` | `BITGDI` | 123 | `CFbsBitGc::SetUserDisplayMode(TDisplayMode)` |
| 28 | `0x1014F4AC` | `BITGDI` | 170 | `(N-Gage extension / unresolved)` |
| 29 | `0x1014F4B0` | `CONE` | 3 | `CCoeControl::ActivateL()` |
| 30 | `0x1014F4B4` | `CONE` | 12 | `CCoeAppUi::AddToStackL(CCoeControl*, int, int)` |
| 31 | `0x1014F4B8` | `CONE` | 28 | `CCoeControl::ComponentControl(int) const` |
| 32 | `0x1014F4BC` | `CONE` | 29 | `CCoeControl::ConstructFromResourceL(TResourceReader&)` |
| 33 | `0x1014F4C0` | `CONE` | 33 | `CCoeControl::CountComponentControls() const` |
| 34 | `0x1014F4C4` | `CONE` | 40 | `CCoeControl::CreateWindowL()` |
| 35 | `0x1014F4C8` | `CONE` | 54 | `CCoeControl::Draw(const TRect&) const` |
| 36 | `0x1014F4CC` | `CONE` | 55 | `CCoeControl::DrawableWindow() const` |
| 37 | `0x1014F4D0` | `CONE` | 66 | `CCoeControl::FocusChanged(TDrawNow)` |
| 38 | `0x1014F4D4` | `CONE` | 72 | `CCoeControl::GetColorUseListL(t9CArrayFix1Z12TCoeColorUse) const` |
| 39 | `0x1014F4D8` | `CONE` | 74 | `CCoeControl::GetHelpContext(TCoeHelpContext&) const` |
| 40 | `0x1014F4DC` | `CONE` | 82 | `CCoeAppUi::HandleKeyEventL(const TKeyEvent&, TEventCode)` |
| 41 | `0x1014F4E0` | `CONE` | 84 | `CCoeControl::HandlePointerBufferReadyL()` |
| 42 | `0x1014F4E4` | `CONE` | 85 | `CCoeControl::HandlePointerEventL(const TPointerEvent&)` |
| 43 | `0x1014F4E8` | `CONE` | 87 | `CCoeControl::HandleResourceChange(int)` |
| 44 | `0x1014F4EC` | `CONE` | 90 | `CCoeAppUi::HandleSwitchOnEventL(CCoeControl*)` |
| 45 | `0x1014F4F0` | `CONE` | 95 | `CCoeControl::HasBorder() const` |
| 46 | `0x1014F4F4` | `CONE` | 96 | `CCoeAppUi::HelpContextL() const` |
| 47 | `0x1014F4F8` | `CONE` | 100 | `CCoeControl::InputCapabilities() const` |
| 48 | `0x1014F4FC` | `CONE` | 101 | `CCoeAppUi::InputCapabilities() const` |
| 49 | `0x1014F500` | `CONE` | 138 | `CCoeControl::MakeVisible(int)` |
| 50 | `0x1014F504` | `CONE` | 139 | `CCoeControl::MinimumSize()` |
| 51 | `0x1014F508` | `CONE` | 143 | `CCoeControl::OfferKeyEventL(const TKeyEvent&, TEventCode)` |
| 52 | `0x1014F50C` | `CONE` | 147 | `CCoeControl::PositionChanged()` |
| 53 | `0x1014F510` | `CONE` | 153 | `CCoeControl::PrepareForFocusLossL()` |
| 54 | `0x1014F514` | `CONE` | 167 | `CCoeAppUi::RemoveFromStack(CCoeControl*)` |
| 55 | `0x1014F518` | `CONE` | 173 | `CCoeControl::WriteInternalStateL(RWriteStream&) const` |
| 56 | `0x1014F51C` | `CONE` | 177 | `CCoeControl::Reserved_2()` |
| 57 | `0x1014F520` | `CONE` | 185 | `CCoeControl::SetAdjacent(int)` |
| 58 | `0x1014F524` | `CONE` | 187 | `CCoeAppUi::SetAndDrawFocus(int)` |
| 59 | `0x1014F528` | `CONE` | 197 | `CCoeControl::SetContainerWindowL(const CCoeControl&)` |
| 60 | `0x1014F52C` | `CONE` | 200 | `CCoeControl::SetDimmed(int)` |
| 61 | `0x1014F530` | `CONE` | 208 | `CCoeControl::SetNeighbor(CCoeControl*)` |
| 62 | `0x1014F534` | `CONE` | 221 | `CCoeControl::SizeChanged()` |
| 63 | `0x1014F538` | `CONE` | 226 | `CCoeControl::SystemGc() const` |
| 64 | `0x1014F53C` | `CONE` | 232 | `CCoeControl::~CCoeControl()` |
| 65 | `0x1014F540` | `CONE` | 236 | `CCoeControl::CCoeControl()` |
| 66 | `0x1014F544` | `CONE` | 255 | `MCoeMessageObserver::MCoeMessageObserver_Reserved_1()` |
| 67 | `0x1014F548` | `CONE` | 256 | `MCoeMessageObserver::MCoeMessageObserver_Reserved_2()` |
| 68 | `0x1014F54C` | `CONE` | 276 | `CCoeControl::PrepareForFocusGainL()` |
| 69 | `0x1014F550` | `CONE` | 292 | `MCoeViewDeactivationObserver::MCoeViewDeactivationObserver_Reserved_1()` |
| 70 | `0x1014F554` | `CONE` | 293 | `MCoeViewDeactivationObserver::MCoeViewDeactivationObserver_Reserved_2()` |
| 71 | `0x1014F558` | `CONE` | 312 | `CCoeControl::MopNext()` |
| 72 | `0x1014F55C` | `CONE` | 314 | `CCoeControl::MopSupplyObject(TTypeUid)` |
| 73 | `0x1014F560` | `CONE` | 315 | `CCoeControl::SetMopParent(MObjectProvider*)` |
| 74 | `0x1014F564` | `CONE` | 318 | `(N-Gage extension / unresolved)` |
| 75 | `0x1014F568` | `EFSRV` | 15 | `RFsBase::Close()` |
| 76 | `0x1014F56C` | `EFSRV` | 18 | `RFs::Connect(int)` |
| 77 | `0x1014F570` | `EFSRV` | 25 | `RFile::Create(RFs&, const TDesC16&, unsigned int)` |
| 78 | `0x1014F574` | `EFSRV` | 29 | `RFs::Delete(const TDesC16&)` |
| 79 | `0x1014F578` | `EFSRV` | 50 | `RFile::Flush()` |
| 80 | `0x1014F57C` | `EFSRV` | 86 | `RFs::MkDir(const TDesC16&)` |
| 81 | `0x1014F580` | `EFSRV` | 121 | `RFile::Open(RFs&, const TDesC16&, unsigned int)` |
| 82 | `0x1014F584` | `EFSRV` | 136 | `RFile::Read(TDes8&) const` |
| 83 | `0x1014F588` | `EFSRV` | 138 | `RFile::Read(TDes8&, int) const` |
| 84 | `0x1014F58C` | `EFSRV` | 162 | `RFile::Seek(TSeek, int&) const` |
| 85 | `0x1014F590` | `EFSRV` | 179 | `RFile::SetSize(int)` |
| 86 | `0x1014F594` | `EFSRV` | 185 | `RFile::Size(int&) const` |
| 87 | `0x1014F598` | `EFSRV` | 196 | `RFile::Write(const TDesC8&, int)` |
| 88 | `0x1014F59C` | `EIKCORE` | 20 | `CEikApplication::BitmapStoreName() const` |
| 89 | `0x1014F5A0` | `EIKCORE` | 30 | `CEikApplication::Capability(TDes8&) const` |
| 90 | `0x1014F5A4` | `EIKCORE` | 31 | `MEikMenuObserver::CheckHotKeyNotDimmedL(int)` |
| 91 | `0x1014F5A8` | `EIKCORE` | 40 | `CEikAppUi::ConstructL()` |
| 92 | `0x1014F5AC` | `EIKCORE` | 48 | `MEikCommandObserver::CreateCustomCommandControlL(int)` |
| 93 | `0x1014F5B0` | `EIKCORE` | 49 | `CEikApplication::CreateDocumentL(CApaProcess*)` |
| 94 | `0x1014F5B4` | `EIKCORE` | 51 | `CEikAppUi::CreateFileL(const TDesC16&)` |
| 95 | `0x1014F5B8` | `EIKCORE` | 52 | `CEikDocument::CreateFileStoreLC(RFs&, const TDesC16&)` |
| 96 | `0x1014F5BC` | `EIKCORE` | 64 | `MEikMenuObserver::DynInitMenuBarL(int, CEikMenuBar*)` |
| 97 | `0x1014F5C0` | `EIKCORE` | 65 | `MEikMenuObserver::DynInitMenuPaneL(int, CEikMenuPane*)` |
| 98 | `0x1014F5C4` | `EIKCORE` | 66 | `CEikDocument::EditL(MApaEmbeddedDocObserver*, int)` |
| 99 | `0x1014F5C8` | `EIKCORE` | 67 | `CEikAppUi::Exit()` |
| 100 | `0x1014F5CC` | `EIKCORE` | 68 | `CEikDocument::ExternalizeL(RWriteStream&) const` |
| 101 | `0x1014F5D0` | `EIKCORE` | 71 | `CEikApplication::GetDefaultDocumentFileName(t4TBuf1i256) const` |
| 102 | `0x1014F5D4` | `EIKCORE` | 74 | `CEikAppUi::HandleApplicationSpecificEventL(int, const TWsEvent&)` |
| 103 | `0x1014F5D8` | `EIKCORE` | 75 | `MEikMenuObserver::HandleAttemptDimmedSelectionL(int)` |
| 104 | `0x1014F5DC` | `EIKCORE` | 76 | `CEikAppUi::HandleCommandL(int)` |
| 105 | `0x1014F5E0` | `EIKCORE` | 80 | `CEikAppUi::HandleMessageL(unsigned long, TUid, const TDesC8&)` |
| 106 | `0x1014F5E4` | `EIKCORE` | 81 | `CEikAppUi::HandleModelChangeL()` |
| 107 | `0x1014F5E8` | `EIKCORE` | 82 | `CEikAppUi::HandleResourceChangeL(int)` |
| 108 | `0x1014F5EC` | `EIKCORE` | 84 | `CEikAppUi::HandleSideBarMenuL(int, const TPoint&, int, const CEikHotKeyTable*)` |
| 109 | `0x1014F5F0` | `EIKCORE` | 86 | `CEikDocument::HasChanged() const` |
| 110 | `0x1014F5F4` | `EIKCORE` | 100 | `CEikDocument::IsEmpty() const` |
| 111 | `0x1014F5F8` | `EIKCORE` | 116 | `CEikDocument::NewDocumentL()` |
| 112 | `0x1014F5FC` | `EIKCORE` | 121 | `MEikMenuObserver::OfferKeyToAppL(const TKeyEvent&, TEventCode)` |
| 113 | `0x1014F600` | `EIKCORE` | 122 | `CEikApplication::OpenAppInfoFileLC() const` |
| 114 | `0x1014F604` | `EIKCORE` | 124 | `CEikAppUi::OpenFileL(const TDesC16&)` |
| 115 | `0x1014F608` | `EIKCORE` | 130 | `CEikDocument::PrintL(const CStreamStore&)` |
| 116 | `0x1014F60C` | `EIKCORE` | 133 | `CEikAppUi::ProcessCommandParametersL(TApaCommand, t4TBuf1i256RC6TDesC8)` |
| 117 | `0x1014F610` | `EIKCORE` | 134 | `CEikAppUi::ProcessMessageL(TUid, const TDesC8&)` |
| 118 | `0x1014F614` | `EIKCORE` | 142 | `CEikDocument::Reserved_1()` |
| 119 | `0x1014F618` | `EIKCORE` | 143 | `CEikApplication::Reserved_1()` |
| 120 | `0x1014F61C` | `EIKCORE` | 144 | `CEikAppUi::Reserved_1()` |
| 121 | `0x1014F620` | `EIKCORE` | 146 | `CEikDocument::Reserved_2()` |
| 122 | `0x1014F624` | `EIKCORE` | 147 | `CEikAppUi::Reserved_2()` |
| 123 | `0x1014F628` | `EIKCORE` | 149 | `CEikAppUi::Reserved_3()` |
| 124 | `0x1014F62C` | `EIKCORE` | 150 | `CEikAppUi::Reserved_4()` |
| 125 | `0x1014F630` | `EIKCORE` | 151 | `CEikApplication::ResourceFileName() const` |
| 126 | `0x1014F634` | `EIKCORE` | 155 | `CEikDocument::RestoreL(const CStreamStore&, const CStreamDictionary&)` |
| 127 | `0x1014F638` | `EIKCORE` | 157 | `MEikMenuObserver::RestoreMenuL(CCoeControl*, int, MEikMenuObserver::TMenuType)` |
| 128 | `0x1014F63C` | `EIKCORE` | 161 | `CEikDocument::SaveL()` |
| 129 | `0x1014F640` | `EIKCORE` | 179 | `CEikAppUi::SetEmphasis(CCoeControl*, int)` |
| 130 | `0x1014F644` | `EIKCORE` | 198 | `CEikAppUi::StopDisplayingMenuBar()` |
| 131 | `0x1014F648` | `EIKCORE` | 200 | `CEikDocument::StoreL(CStreamStore&, CStreamDictionary&) const` |
| 132 | `0x1014F64C` | `EIKCORE` | 204 | `CEikDocument::UpdateTaskNameL(CApaWindowGroupName*)` |
| 133 | `0x1014F650` | `EIKCORE` | 206 | `CEikAppUi::ValidFileType(TUid) const` |
| 134 | `0x1014F654` | `EIKCORE` | 213 | `CEikDocument::~CEikDocument()` |
| 135 | `0x1014F658` | `EIKCORE` | 214 | `CEikApplication::~CEikApplication()` |
| 136 | `0x1014F65C` | `EIKCORE` | 222 | `CEikApplication::CEikApplication()` |
| 137 | `0x1014F660` | `EIKCORE` | 224 | `CEikAppUi::CEikAppUi()` |
| 138 | `0x1014F664` | `EIKCORE` | 226 | `MEikMenuObserver::Reserved_1_MenuObserver()` |
| 139 | `0x1014F668` | `EIKCORE` | 233 | `CEikAppUi::ApplicationRect() const` |
| 140 | `0x1014F66C` | `EIKCORE` | 253 | `CEikDocument::SaveL(MSaveObserver::TSaveType)` |
| 141 | `0x1014F670` | `EIKCORE` | 264 | `CEikAppUi::MopSupplyObject(TTypeUid)` |
| 142 | `0x1014F674` | `EIKCORE` | 290 | `CEikAppUi::MopNext()` |
| 143 | `0x1014F678` | `ESTLIB` | 9 | `strlen` |
| 144 | `0x1014F67C` | `ESTLIB` | 40 | `sqrt` |
| 145 | `0x1014F680` | `ESTLIB` | 181 | `strcpy` |
| 146 | `0x1014F684` | `EUSER` | 1 | `memset` |
| 147 | `0x1014F688` | `EUSER` | 2 | `memcpy` |
| 148 | `0x1014F68C` | `EUSER` | 3 | `CBase::newL(unsigned int)` |
| 149 | `0x1014F690` | `EUSER` | 13 | `CActiveScheduler::Add(CActive*)` |
| 150 | `0x1014F694` | `EUSER` | 21 | `User::After(TTimeIntervalMicroSeconds32)` |
| 151 | `0x1014F698` | `EUSER` | 23 | `RTimer::After(TRequestStatus&, TTimeIntervalMicroSeconds32)` |
| 152 | `0x1014F69C` | `EUSER` | 35 | `User::AllocL(int)` |
| 153 | `0x1014F6A0` | `EUSER` | 151 | `RTimer::Cancel()` |
| 154 | `0x1014F6A4` | `EUSER` | 152 | `CActive::Cancel()` |
| 155 | `0x1014F6A8` | `EUSER` | 172 | `RHandleBase::Close()` |
| 156 | `0x1014F6AC` | `EUSER` | 284 | `RTimer::CreateLocal()` |
| 157 | `0x1014F6B0` | `EUSER` | 397 | `User::Exit(int)` |
| 158 | `0x1014F6B4` | `EUSER` | 411 | `Mem::FillZ(void*, int)` |
| 159 | `0x1014F6B8` | `EUSER` | 467 | `TDes16::Format(t11TRefByValue1ZC7TDesC16e)` |
| 160 | `0x1014F6BC` | `EUSER` | 501 | `TInt64::GetTInt() const` |
| 161 | `0x1014F6C0` | `EUSER` | 531 | `TTime::HomeTime()` |
| 162 | `0x1014F6C4` | `EUSER` | 625 | `User::Language()` |
| 163 | `0x1014F6C8` | `EUSER` | 627 | `User::LeaveIfError(int)` |
| 164 | `0x1014F6CC` | `EUSER` | 711 | `TRect::Move(int, int)` |
| 165 | `0x1014F6D0` | `EUSER` | 738 | `CPeriodic::NewL(int)` |
| 166 | `0x1014F6D4` | `EUSER` | 809 | `User::Panic(const TDesC16&, int)` |
| 167 | `0x1014F6D8` | `EUSER` | 824 | `CleanupStack::PopAndDestroy()` |
| 168 | `0x1014F6DC` | `EUSER` | 825 | `CleanupStack::PopAndDestroy(int)` |
| 169 | `0x1014F6E0` | `EUSER` | 828 | `CleanupStack::Pop()` |
| 170 | `0x1014F6E4` | `EUSER` | 851 | `TDes8::PtrZ()` |
| 171 | `0x1014F6E8` | `EUSER` | 858 | `CleanupStack::PushL(CBase*)` |
| 172 | `0x1014F6EC` | `EUSER` | 869 | `Math::Rand(TInt64&)` |
| 173 | `0x1014F6F0` | `EUSER` | 962 | `CActive::RunError(int)` |
| 174 | `0x1014F6F4` | `EUSER` | 979 | `CActive::SetActive()` |
| 175 | `0x1014F6F8` | `EUSER` | 998 | `TDes8::SetLength(int)` |
| 176 | `0x1014F6FC` | `EUSER` | 1082 | `Math::Sin(double&, const double&)` |
| 177 | `0x1014F700` | `EUSER` | 1111 | `CPeriodic::Start(TTimeIntervalMicroSeconds32, T1, TCallBack)` |
| 178 | `0x1014F704` | `EUSER` | 1137 | `User::TickCount()` |
| 179 | `0x1014F708` | `EUSER` | 1148 | `TTrap::Trap(int&)` |
| 180 | `0x1014F70C` | `EUSER` | 1164 | `TTrap::UnTrap()` |
| 181 | `0x1014F710` | `EUSER` | 1262 | `CBase::~CBase()` |
| 182 | `0x1014F714` | `EUSER` | 1265 | `CActive::~CActive()` |
| 183 | `0x1014F718` | `EUSER` | 1283 | `TBufBase16::TBufBase16(int)` |
| 184 | `0x1014F71C` | `EUSER` | 1359 | `CBase::CBase()` |
| 185 | `0x1014F720` | `EUSER` | 1366 | `TPtr8::TPtr8(unsigned char*, int)` |
| 186 | `0x1014F724` | `EUSER` | 1367 | `TPtr8::TPtr8(unsigned char*, int, int)` |
| 187 | `0x1014F728` | `EUSER` | 1370 | `TRect::TRect(const TSize&)` |
| 188 | `0x1014F72C` | `EUSER` | 1373 | `TRect::TRect(int, int, int, int)` |
| 189 | `0x1014F730` | `EUSER` | 1379 | `TInt64::TInt64(int)` |
| 190 | `0x1014F734` | `EUSER` | 1381 | `TPtr16::TPtr16(unsigned short*, int)` |
| 191 | `0x1014F738` | `EUSER` | 1382 | `TPtr16::TPtr16(unsigned short*, int, int)` |
| 192 | `0x1014F73C` | `EUSER` | 1395 | `CActive::CActive(int)` |
| 193 | `0x1014F740` | `EUSER` | 1407 | `TPtrC16::TPtrC16(const unsigned short*)` |
| 194 | `0x1014F744` | `EUSER` | 1431 | `TBufBase8::TBufBase8(int)` |
| 195 | `0x1014F748` | `EUSER` | 1454 | `__adddf3` |
| 196 | `0x1014F74C` | `EUSER` | 1455 | `__addsf3` |
| 197 | `0x1014F750` | `EUSER` | 1504 | `__builtin_delete` |
| 198 | `0x1014F754` | `EUSER` | 1506 | `__builtin_vec_delete` |
| 199 | `0x1014F758` | `EUSER` | 1507 | `__builtin_vec_new` |
| 200 | `0x1014F75C` | `EUSER` | 1512 | `__divdf3` |
| 201 | `0x1014F760` | `EUSER` | 1514 | `__divsi3` |
| 202 | `0x1014F764` | `EUSER` | 1515 | `TInt64::operator/(const TInt64&) const` |
| 203 | `0x1014F768` | `EUSER` | 1526 | `__fixdfsi` |
| 204 | `0x1014F76C` | `EUSER` | 1527 | `__fixsfsi` |
| 205 | `0x1014F770` | `EUSER` | 1528 | `__floatsidf` |
| 206 | `0x1014F774` | `EUSER` | 1529 | `__floatsisf` |
| 207 | `0x1014F778` | `EUSER` | 1531 | `__gedf2` |
| 208 | `0x1014F77C` | `EUSER` | 1534 | `__gtdf2` |
| 209 | `0x1014F780` | `EUSER` | 1535 | `__gtsf2` |
| 210 | `0x1014F784` | `EUSER` | 1537 | `__ledf2` |
| 211 | `0x1014F788` | `EUSER` | 1538 | `__lesf2` |
| 212 | `0x1014F78C` | `EUSER` | 1541 | `__ltdf2` |
| 213 | `0x1014F790` | `EUSER` | 1569 | `__modsi3` |
| 214 | `0x1014F794` | `EUSER` | 1570 | `__muldf3` |
| 215 | `0x1014F798` | `EUSER` | 1571 | `__mulsf3` |
| 216 | `0x1014F79C` | `EUSER` | 1575 | `TInt64::operator!=(const TInt64&) const` |
| 217 | `0x1014F7A0` | `EUSER` | 1578 | `__nedf2` |
| 218 | `0x1014F7A4` | `EUSER` | 1579 | `__negdf2` |
| 219 | `0x1014F7A8` | `EUSER` | 1582 | `CBase::operator new(unsigned int)` |
| 220 | `0x1014F7AC` | `EUSER` | 1611 | `__pure_virtual` |
| 221 | `0x1014F7B0` | `EUSER` | 1613 | `__subdf3` |
| 222 | `0x1014F7B4` | `EUSER` | 1614 | `__subsf3` |
| 223 | `0x1014F7B8` | `EUSER` | 1616 | `__udivsi3` |
| 224 | `0x1014F7BC` | `FBSCLI` | 16 | `CFbsBitmap::Create(const TSize&, TDisplayMode)` |
| 225 | `0x1014F7C0` | `FBSCLI` | 17 | `CFbsBitmap::DataAddress() const` |
| 226 | `0x1014F7C4` | `FBSCLI` | 21 | `CFbsBitmap::DisplayMode() const` |
| 227 | `0x1014F7C8` | `FBSCLI` | 55 | `CFbsBitmap::Header() const` |
| 228 | `0x1014F7CC` | `FBSCLI` | 110 | `CFbsBitmap::SizeInPixels() const` |
| 229 | `0x1014F7D0` | `FBSCLI` | 135 | `CFbsBitmap::CFbsBitmap()` |
| 230 | `0x1014F7D4` | `FBSCLI` | 156 | `(N-Gage extension / unresolved)` |
| 231 | `0x1014F7D8` | `MEDIACLIENTAUDIOSTREAM` | 2 | `(N-Gage extension / unresolved)` |
| 232 | `0x1014F7DC` | `NOKIAFC` | 1 | `(N-Gage extension / unresolved)` |

## 6. NGPC Sonic Devanced Cartridge Layout, Save Journal & QA

### 4 MiB Dual-Chip Flash Map (`build/sonic_devanced.ngc`)

- **Base ROM for BPS v1 patch:** `Sonic The Hedgehog - Pocket Adventure (World).ngc` (`2,097,152 B`, `CRC32: 356F0849`, `SHA-256: 86d592daafd3392b26246212da7e50fca400e9fb0c511eced30242881b9e781a`).
- **Chip 0 (`CS0`, `0x200000..0x3FFFFF`, 2,097,152 B):** TLCS-900/H code (`f_code`, `crt0`), Z80 stereo PSG driver, Zones 1-4 assets, core tables, and embedded Tiny Chao Garden v2 code (`~1,931,867 B` used).
- **Chip 1 (`CS1`, `0x800000..0x9F7FFF`, 2,064,384 B usable):** `f_const2` data bank holding Zones 5-7 levels/audio, 4-character dual-layer sprites, menus/title/endings art, and Tiny Chao Garden v2 generated tables (`~1,199,317 B` used).
- **RAM Overlay & Stack (`src/ngpc/sn_ram_overlay.asm`):** Mutually exclusive 6,400 B BSS overlay shared between Sonic gameplay (`SnMainOverlay`) and embedded Tiny Chao Garden v2 (`_g_tcg_v2_ram`), with `_StackTop = 0x6C00` (`~9,502 B` total RAM, `~1,762 B` free stack headroom).

### Unified Dual-Bank CS1 Flash Save Journal (`src/ngpc/sn_save_v2.c`)

- **Legal Save Banks:** CS1 Block 32 (`F16_B32`, `0x9F8000..0x9F9FFF`, 8 KiB) and CS1 Block 33 (`F16_B33`, `0x9FA000..0x9FBFFF`, 8 KiB) form a 2-bank ping-pong journal. SNK-prohibited CS1 Block 34 (`F16_B34`, `0x9FC000..0x9FFFFF`) is strictly untouched (`0xFF`).
- **Co-Located Records:**
  - `SNDV` v4 (256 B, `CRC-16-CCITT`, tag `0x4A`, commit `0x00`): Main story unlocks, Chaos Emeralds, OPTION flags, ring bank (`0x18..0x1B`), and `ChaoExport128` bridge summary (`0x21..0xA0`).
  - `SNTA` v1 (256 B): 12-stage Time Attack personal bests (`Z1A1..Z6A2`).
  - `TCG2` v2 (9 x 256 B = 2,304 B): Verbatim 2,136 B EU Tiny Chao Garden save sector (`magic = 0x0817`, `CRC-16/X-25`) compatible with `tcg_ngpc` and **Chao Bridge** (`chao-bridge/ngpc_tcg.py`).
- **Multi-Emulator Flash Compatibility:**
  - Detects 4 MiB dual-chip carts via `cs1 != 0u || cs0 == 4u` (`0x6C58`/`0x6C59`), covering both real NGPC BIOS (`3, 3`) and RetroArch Beetle NeoPop / Mednafen (`1, 1`).
  - Bank erase tries real NGPC BIOS `VECT_FLASHERS` (`0xFF7082`), detects HLE no-op erase (Beetle NeoPop) via a 1-page `VECT_FLASHWRITE` probe using a 256 B ROM `0xFF` constant, and falls back to a stack-resident AMD sector erase stub for flashcarts.

### Automated Verification & Release Commands

```powershell
# Full regression suite (29 host tests + 14/14 SA1 object parity + 0 anomalies)
powershell -ExecutionPolicy Bypass -File tests\run_all.ps1 -Category regression -RebuildObjs

# GBA Sonic Advance (Europe ASOP) oracle trace suite (71/71 traces, 66,935 frames)
powershell -ExecutionPolicy Bypass -File tests\run_all.ps1 -Category trace

# NGPC hardware device trace suite in ares-v131 (71/71 traces + TLCS-900 ASM audit)
powershell -ExecutionPolicy Bypass -File tests\run_all.ps1 -Category device

# Rebuild clean Release 4 MiB ROM (MUST run after -Category device), verify BPS, and run 3-boot save E2E
powershell -ExecutionPolicy Bypass -File tools\build.ps1 -Size 4M
python tools\make_bps.py --verify
powershell -ExecutionPolicy Bypass -File tests\run_all.ps1 -Category save
```

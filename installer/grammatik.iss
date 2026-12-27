; Grammatik installer (Inno Setup 6.5+). Build it with scripts\build-installer.ps1.
;
; Installs for the current user, no admin rights needed. The model (several GB)
; does not fit into a Windows .exe (4 GB limit), so it is downloaded during setup.
; Offline install: put a .gguf file next to the setup .exe and it is copied instead.
;
; Silent install: Grammatik-Setup.exe /VERYSILENT /MODEL=e4b|e2b|qwen|none

#ifndef AppVersion
  #error Pass /DAppVersion=x.y.z
#endif
#ifndef StageDir
  #error Pass /DStageDir=folder with the app files
#endif

[Setup]
AppId={{6C0B9B5E-2C0B-4B0E-9B53-7B1D6B2E4A91}
AppName=Grammatik
AppVersion={#AppVersion}
AppVerName=Grammatik {#AppVersion}
AppPublisher=Grammatik
AppPublisherURL=https://github.com/midnightspecia1/grammatik
DefaultDirName={localappdata}\Programs\Grammatik
DisableProgramGroupPage=yes
DisableDirPage=no
PrivilegesRequired=lowest
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
MinVersion=10.0
AppMutex=Local\GrammatikSingleInstance
SetupIconFile=..\assets\grammatik.ico
UninstallDisplayIcon={app}\grammatik.exe
UninstallDisplayName=Grammatik
WizardStyle=modern
Compression=lzma2/max
SolidCompression=yes
OutputBaseFilename=Grammatik-Setup-{#AppVersion}

[Languages]
Name: "en"; MessagesFile: "compiler:Default.isl"
Name: "ru"; MessagesFile: "compiler:Languages\Russian.isl"
Name: "pl"; MessagesFile: "compiler:Languages\Polish.isl"

[CustomMessages]
en.ModelTitle=Language model
ru.ModelTitle=Языковая модель
pl.ModelTitle=Model językowy
en.ModelSub=Which model should check your text?
ru.ModelSub=Какая модель будет проверять ваш текст?
pl.ModelSub=Który model ma sprawdzać Twój tekst?
en.ModelText=Setup downloads the model once. After that Grammatik works offline and your text never leaves this computer. The option that suits this computer is already selected.
ru.ModelText=Модель скачивается один раз. После этого Grammatik работает без интернета, и ваш текст не покидает компьютер. Подходящий для этого компьютера вариант уже выбран.
pl.ModelText=Model jest pobierany tylko raz. Potem Grammatik działa bez internetu, a Twój tekst nie opuszcza komputera. Opcja odpowiednia dla tego komputera jest już zaznaczona.
en.ModelE4B=Gemma 4 E4B, 5.0 GB: best balance of speed and quality (16 GB RAM)
ru.ModelE4B=Gemma 4 E4B, 5,0 ГБ: лучший баланс скорости и качества (16 ГБ памяти)
pl.ModelE4B=Gemma 4 E4B, 5,0 GB: najlepszy balans szybkości i jakości (16 GB RAM)
en.ModelE2B=Gemma 4 E2B, 3.1 GB: for laptops and older computers
ru.ModelE2B=Gemma 4 E2B, 3,1 ГБ: для ноутбуков и слабых компьютеров
pl.ModelE2B=Gemma 4 E2B, 3,1 GB: do laptopów i starszych komputerów
en.ModelQwen=Qwen3.5 4B, 2.7 GB: most accurate for English, but slower
ru.ModelQwen=Qwen3.5 4B, 2,7 ГБ: самая точная для английского, но медленнее
pl.ModelQwen=Qwen3.5 4B, 2,7 GB: najdokładniejszy dla angielskiego, ale wolniejszy
en.ModelNone=Do not download now (later: tray icon > Model > Download)
ru.ModelNone=Не скачивать сейчас (позже: значок в трее > Model > Download)
pl.ModelNone=Nie pobieraj teraz (później: ikona w zasobniku > Model > Download)
en.Autostart=Start Grammatik when I sign in to Windows
ru.Autostart=Запускать Grammatik при входе в Windows
pl.Autostart=Uruchamiaj Grammatik po zalogowaniu do Windows
en.RemoveModels=Also delete the language models left in this folder?
ru.RemoveModels=Удалить также языковые модели, оставшиеся в этой папке?
pl.RemoveModels=Usunąć także modele językowe pozostałe w tym folderze?

[Tasks]
Name: "autostart"; Description: "{cm:Autostart}"
Name: "desktopicon"; Description: "{cm:CreateDesktopIcon}"; Flags: unchecked

[Dirs]
Name: "{app}\models"

[Files]
Source: "{#StageDir}\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs
; offline install: models lying next to the setup file
Source: "{src}\*.gguf"; DestDir: "{app}\models"; Flags: external ignoreversion skipifsourcedoesntexist; Check: HasLocalModel
; Pinned revisions, so the SHA-256 always matches. File names must match src/core/ModelCatalog.cpp.
Source: "https://huggingface.co/unsloth/gemma-4-E4B-it-GGUF/resolve/bfc15c382204943c3a8fff0c750b94ae2364d7a3/gemma-4-E4B-it-Q4_K_M.gguf"; DestDir: "{app}\models"; DestName: "gemma-4-E4B-it-Q4_K_M.gguf"; ExternalSize: 4977171584; Hash: "85a896a047553e842f25297ee5b031d64ff30147d9c4af17b1e4b394cd1fab87"; Flags: external download ignoreversion; Check: WantModel(0, 'gemma-4-E4B-it-Q4_K_M.gguf')
Source: "https://huggingface.co/unsloth/gemma-4-E2B-it-GGUF/resolve/0314792d7f1f7e229411f620751375812bb9faf2/gemma-4-E2B-it-Q4_K_M.gguf"; DestDir: "{app}\models"; DestName: "gemma-4-E2B-it-Q4_K_M.gguf"; ExternalSize: 3106738272; Hash: "740185b21d22ceb83a11c3aa62ad5842ef32c70f6096d756bbee85a1e4ec34b8"; Flags: external download ignoreversion; Check: WantModel(1, 'gemma-4-E2B-it-Q4_K_M.gguf')
Source: "https://huggingface.co/unsloth/Qwen3.5-4B-GGUF/resolve/e87f176479d0855a907a41277aca2f8ee7a09523/Qwen3.5-4B-Q4_K_M.gguf"; DestDir: "{app}\models"; DestName: "Qwen3.5-4B-Q4_K_M.gguf"; ExternalSize: 2740937888; Hash: "00fe7986ff5f6b463e62455821146049db6f9313603938a70800d1fb69ef11a4"; Flags: external download ignoreversion; Check: WantModel(2, 'Qwen3.5-4B-Q4_K_M.gguf')

[Icons]
Name: "{autoprograms}\Grammatik"; Filename: "{app}\grammatik.exe"; WorkingDir: "{app}"
Name: "{autodesktop}\Grammatik"; Filename: "{app}\grammatik.exe"; WorkingDir: "{app}"; Tasks: desktopicon
Name: "{userstartup}\Grammatik"; Filename: "{app}\grammatik.exe"; WorkingDir: "{app}"; Tasks: autostart

[Run]
Filename: "{app}\grammatik.exe"; WorkingDir: "{app}"; Description: "{cm:LaunchProgram,Grammatik}"; Flags: nowait postinstall skipifsilent

[Code]
var
  ModelPage: TInputOptionWizardPage;

function GetPhysicallyInstalledSystemMemory(var KiloBytes: Int64): Boolean;
  external 'GetPhysicallyInstalledSystemMemory@kernel32.dll stdcall';

function HasGguf(const Dir: String): Boolean;
var
  F: TFindRec;
begin
  Result := FindFirst(AddBackslash(Dir) + '*.gguf', F);
  if Result then FindClose(F);
end;

function HasLocalModel: Boolean;
begin
  Result := HasGguf(ExpandConstant('{src}'));
end;

{ Same rule as recommendModelId() in src/core/HardwareProbe.cpp }
function RecommendedModel: Integer;
var
  Kb: Int64;
begin
  Result := 1;
  if GetPhysicallyInstalledSystemMemory(Kb) and (Kb >= 15 * 1024 * 1024) and
     (StrToIntDef(GetEnv('NUMBER_OF_PROCESSORS'), 0) >= 8) then
    Result := 0;
end;

procedure InitializeWizard;
var
  Param: String;
begin
  ModelPage := CreateInputOptionPage(wpSelectTasks, CustomMessage('ModelTitle'), CustomMessage('ModelSub'),
    CustomMessage('ModelText'), True, False);
  ModelPage.Add(CustomMessage('ModelE4B'));
  ModelPage.Add(CustomMessage('ModelE2B'));
  ModelPage.Add(CustomMessage('ModelQwen'));
  ModelPage.Add(CustomMessage('ModelNone'));
  Param := Lowercase(ExpandConstant('{param:MODEL|}'));
  if Param = 'e4b' then ModelPage.SelectedValueIndex := 0
  else if Param = 'e2b' then ModelPage.SelectedValueIndex := 1
  else if Param = 'qwen' then ModelPage.SelectedValueIndex := 2
  else if Param = 'none' then ModelPage.SelectedValueIndex := 3
  else ModelPage.SelectedValueIndex := RecommendedModel;
end;

{ Nothing to ask when a model is supplied or already installed (upgrade). }
function ShouldSkipPage(PageID: Integer): Boolean;
begin
  Result := (PageID = ModelPage.ID) and (HasLocalModel or HasGguf(ExpandConstant('{app}\models')));
end;

function WantModel(Index: Integer; const FileName: String): Boolean;
begin
  Result := not HasLocalModel and (ModelPage.SelectedValueIndex = Index);
  if Result then
    if ExpandConstant('{param:MODEL|}') = '' then
      Result := not HasGguf(ExpandConstant('{app}\models'))
    else
      Result := not FileExists(ExpandConstant('{app}\models\') + FileName);
end;

{ Models installed by setup are removed automatically; ask about the others. }
procedure CurUninstallStepChanged(CurUninstallStep: TUninstallStep);
var
  Dir: String;
begin
  Dir := ExpandConstant('{app}\models');
  if (CurUninstallStep = usPostUninstall) and HasGguf(Dir) then
    if SuppressibleMsgBox(CustomMessage('RemoveModels') + #13#10#13#10 + Dir, mbConfirmation, MB_YESNO, IDNO) = IDYES then
    begin
      DelTree(Dir + '\*.gguf', False, True, False);
      RemoveDir(Dir);
      RemoveDir(ExpandConstant('{app}'));
    end;
end;

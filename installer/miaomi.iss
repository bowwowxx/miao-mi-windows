; 喵米安裝檔（Inno Setup）。用法：ISCC /DVersion=x.y.z miaomi.iss
#ifndef Version
  #error 需要 /DVersion=x.y.z
#endif
#define Out "..\out"

[Setup]
AppId={{9D1B7C52-3E48-4A0B-8F6E-2C5A7D91E304}
AppName=喵米
AppVersion={#Version}
AppPublisher=bowwow
DefaultDirName={autopf}\MiaoMi
DisableDirPage=yes
DisableProgramGroupPage=yes
PrivilegesRequired=admin
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
MinVersion=10.0.17763
OutputDir={#Out}
OutputBaseFilename=MiaoMi-{#Version}-Setup
SetupIconFile=..\assets\miaomi.ico
UninstallDisplayIcon={app}\{#Version}\MiaoMi.exe
UninstallDisplayName=喵米
WizardStyle=modern
Compression=lzma2
SolidCompression=yes
CloseApplications=no
LicenseFile=..\LICENSE

[Languages]
Name: "zh"; MessagesFile: "ChineseTraditional.isl"

; 每一版裝在自己的資料夾：舊版 DLL 可能正被開著的程式使用，不能覆蓋
[Files]
Source: "{#Out}\x64\MiaoMi.dll"; DestDir: "{app}\{#Version}"; Flags: ignoreversion regserver 64bit restartreplace uninsrestartdelete
Source: "{#Out}\x86\MiaoMi.dll"; DestDir: "{app}\{#Version}\x86"; Flags: ignoreversion regserver 32bit restartreplace uninsrestartdelete
Source: "{#Out}\app\MiaoMi.exe"; DestDir: "{app}\{#Version}"; Flags: ignoreversion uninsrestartdelete
Source: "..\LICENSE"; DestDir: "{app}"; Flags: ignoreversion

[Icons]
Name: "{autoprograms}\喵米"; Filename: "{app}\{#Version}\MiaoMi.exe"; Comment: "喵米設定"

[Run]
Filename: "{app}\{#Version}\MiaoMi.exe"; Description: "打開喵米，匯入字表"; Flags: postinstall nowait skipifsilent runasoriginaluser

[UninstallRun]
Filename: "{sys}\taskkill.exe"; Parameters: "/IM MiaoMi.exe /F"; Flags: runhidden; RunOnceId: "StopApp"

[Registry]
Root: HKCU; Subkey: "Software\Microsoft\Windows\CurrentVersion\Run"; ValueName: "MiaoMi"; Flags: uninsdeletevalue dontcreatekey

[Code]
// 更新時先關掉舊的喵米程式，並清掉舊版資料夾（還在使用的留到下次）
procedure CurStepChanged(Step: TSetupStep);
var
  Code: Integer;
  Found: TFindRec;
  Dir: String;
begin
  if Step = ssInstall then
    Exec(ExpandConstant('{sys}\taskkill.exe'), '/IM MiaoMi.exe /F', '', SW_HIDE, ewWaitUntilTerminated, Code);
  if Step = ssPostInstall then
    if FindFirst(ExpandConstant('{app}\*'), Found) then
    try
      repeat
        Dir := ExpandConstant('{app}\') + Found.Name;
        if ((Found.Attributes and FILE_ATTRIBUTE_DIRECTORY) <> 0) and (Pos('.', Found.Name) > 1) and (Found.Name <> '{#Version}') then
          DelTree(Dir, True, True, True);
      until not FindNext(Found);
    finally
      FindClose(Found);
    end;
end;

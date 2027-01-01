; Fortuan-Windows-Setup.exe: the installer of the Windows download (Inno Setup 6.7).
; Built by make_installer.ps1 from the same folder the update zip carries, so an installed copy and an unzipped one
; hold the same files and the app's own updater keeps working: it installs for the current user, into a folder that
; user may write in, and never asks for an administrator.
;   ISCC /DAppName=Fortuan /DAppVersion=1.864 /DFileVersion=1.864.0.900 /DSrc=<unzipped folder> /DOutDir=<dir> fortuan.iss
#ifndef AppName
  #define AppName "Fortuan"
#endif
#ifndef AppVersion
  #define AppVersion "0.0"
#endif
#ifndef FileVersion
  #define FileVersion "0.0.0.0"
#endif
#ifndef OutDir
  #define OutDir "."
#endif
#define Exe "Fortuan Native.exe"
#define Song "Fortuan.Song"

[Setup]
; Never change AppId: Windows knows an installed Fortuan by it, and a new installer replaces the old copy through it.
AppId={{1D1F54B1-8C46-4AAA-A85C-72A0E8ABECE4}
AppName={#AppName}
AppVersion={#AppVersion}
AppVerName={#AppName} {#AppVersion}
AppPublisher=Fortuan
AppPublisherURL=https://github.com/Fortuan421/Fortuan
AppSupportURL=https://github.com/Fortuan421/Fortuan/issues
AppCopyright=GPL-3.0-or-later
VersionInfoVersion={#FileVersion}
VersionInfoDescription={#AppName} Setup
DefaultDirName={autopf}\{#AppName}
PrivilegesRequired=lowest
PrivilegesRequiredOverridesAllowed=commandline
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
MinVersion=10.0
OutputDir={#OutDir}
OutputBaseFilename=Fortuan-Windows-Setup
Compression=lzma2/max
SolidCompression=yes
SetupIconFile=..\..\..\native\app\res\icon\icon.ico
UninstallDisplayIcon={app}\{#Exe}
UninstallDisplayName={#AppName}
WizardStyle=modern dark polar includetitlebar hidebevels
WizardBackColor=#12163a
WizardImageFile=art\side-100.png,art\side-125.png,art\side-150.png,art\side-175.png,art\side-200.png
WizardSmallImageFile=art\small-100.png,art\small-125.png,art\small-150.png,art\small-175.png,art\small-200.png
DisableWelcomePage=no
DisableDirPage=no
DisableProgramGroupPage=yes
DisableReadyPage=yes
AllowNoIcons=yes
ChangesAssociations=yes
CloseApplications=yes
RestartApplications=no
ShowLanguageDialog=no

[Messages]
WelcomeLabel1={#AppName} {#AppVersion}
WelcomeLabel2=A free and open source DAW, installed just for you.
FinishedHeadingLabel={#AppName} is installed
FinishedLabel=It is in the Start menu. To remove it later: Settings, Apps, {#AppName}.
FinishedLabelNoIcons=To remove it later: Settings, Apps, {#AppName}.

[Files]
Source: "{#Src}\*"; DestDir: "{app}"; Flags: recursesubdirs createallsubdirs ignoreversion

[Icons]
Name: "{autoprograms}\{#AppName}"; Filename: "{app}\{#Exe}"
Name: "{autodesktop}\{#AppName}"; Filename: "{app}\{#Exe}"; Check: WantDesktop

[Registry]
; Register links for this user, independently of the song association.
Root: HKCU; Subkey: "Software\Classes\fortuan"; ValueType: string; ValueName: ""; ValueData: "URL:Fortuan link"; Flags: uninsdeletekey
Root: HKCU; Subkey: "Software\Classes\fortuan"; ValueType: string; ValueName: "URL Protocol"; ValueData: ""
Root: HKCU; Subkey: "Software\Classes\fortuan\shell\open\command"; ValueType: string; ValueName: ""; ValueData: """{app}\{#Exe}"" --open-link ""%1"""
; a song opens with a double-click and shows Fortuan's icon; removed again with the program
Root: HKA; Subkey: "Software\Classes\.421\OpenWithProgids"; ValueType: string; ValueName: "{#Song}"; ValueData: ""; Flags: uninsdeletevalue; Check: WantSongs
Root: HKA; Subkey: "Software\Classes\{#Song}"; ValueType: string; ValueName: ""; ValueData: "Fortuan song"; Flags: uninsdeletekey; Check: WantSongs
Root: HKA; Subkey: "Software\Classes\{#Song}\DefaultIcon"; ValueType: string; ValueName: ""; ValueData: "{app}\{#Exe},0"; Check: WantSongs
Root: HKA; Subkey: "Software\Classes\{#Song}\shell\open\command"; ValueType: string; ValueName: ""; ValueData: """{app}\{#Exe}"" ""%1"""; Check: WantSongs
Root: HKA; Subkey: "Software\Classes\Applications\{#Exe}\SupportedTypes"; ValueType: string; ValueName: ".421"; ValueData: ""; Flags: uninsdeletekey; Check: WantSongs

[Run]
Filename: "{app}\{#Exe}"; Description: "Open {#AppName} now"; Flags: nowait postinstall skipifsilent

[UninstallDelete]
; what the app's own updates added after the install
Type: filesandordirs; Name: "{app}"

[Code]
// One page with everything on it (Ilja, 26 Dec 2026: nothing to show or hide): the folder, two tick boxes, Install.
// Without a window: /DIR="..." /DESKTOP=0 /SONGS=0
var
  Folder: TNewEdit;
  Desktop, Songs: TNewCheckBox;

function Choice(const Name: String): Boolean;   // the command line, else what was chosen last time, else yes
begin
  Result := ExpandConstant('{param:' + Name + '|' + GetPreviousData(Name, '1') + '}') <> '0';
end;

function WantDesktop: Boolean;
begin
  Result := Desktop.Checked;
end;

function WantSongs: Boolean;
begin
  Result := Songs.Checked;
end;

procedure RegisterPreviousData(PreviousDataKey: Integer);
begin
  if WantDesktop then SetPreviousData(PreviousDataKey, 'desktop', '1') else SetPreviousData(PreviousDataKey, 'desktop', '0');
  if WantSongs then SetPreviousData(PreviousDataKey, 'songs', '1') else SetPreviousData(PreviousDataKey, 'songs', '0');
end;

procedure BrowseClick(Sender: TObject);
var
  Dir: String;
begin
  Dir := Folder.Text;
  if BrowseForFolder('Folder for {#AppName}', Dir, True) then begin
    if CompareText(ExtractFileName(RemoveBackslashUnlessRoot(Dir)), '{#AppName}') <> 0 then Dir := AddBackslash(Dir) + '{#AppName}';
    Folder.Text := Dir;
  end;
end;

procedure InitializeWizard;
var
  Page: TNewNotebookPage;
  Caption, Note: TNewStaticText;
  Browse: TNewButton;
  X, W, Y: Integer;
begin
  Page := WizardForm.WelcomePage;
  X := WizardForm.WelcomeLabel2.Left;
  W := WizardForm.WelcomeLabel2.Width;
  WizardForm.WelcomeLabel1.Height := ScaleY(34);
  WizardForm.WelcomeLabel2.Top := WizardForm.WelcomeLabel1.Top + ScaleY(40);
  WizardForm.WelcomeLabel2.Height := ScaleY(34);
  Y := WizardForm.WelcomeLabel2.Top + ScaleY(46);

  Caption := TNewStaticText.Create(WizardForm);
  Caption.Parent := Page;
  Caption.Caption := 'Folder';
  Caption.Left := X;
  Caption.Top := Y;

  Browse := TNewButton.Create(WizardForm);
  Browse.Parent := Page;
  Browse.Caption := 'Browse...';
  Browse.Width := ScaleX(75);
  Browse.Height := ScaleY(23);
  Browse.Left := X + W - Browse.Width;
  Browse.Top := Y + ScaleY(18);
  Browse.OnClick := @BrowseClick;

  Folder := TNewEdit.Create(WizardForm);
  Folder.Parent := Page;
  Folder.Left := X;
  Folder.Top := Browse.Top;
  Folder.Width := W - Browse.Width - ScaleX(8);
  Folder.Text := WizardForm.DirEdit.Text;

  Desktop := TNewCheckBox.Create(WizardForm);
  Desktop.Parent := Page;
  Desktop.Caption := 'Shortcut on the desktop';
  Desktop.Left := X;
  Desktop.Top := Browse.Top + ScaleY(38);
  Desktop.Width := W;
  Desktop.Height := ScaleY(20);
  Desktop.Checked := Choice('desktop');

  Songs := TNewCheckBox.Create(WizardForm);
  Songs.Parent := Page;
  Songs.Caption := 'Open songs (.421) with {#AppName}';
  Songs.Left := X;
  Songs.Top := Desktop.Top + ScaleY(24);
  Songs.Width := W;
  Songs.Height := ScaleY(20);
  Songs.Checked := Choice('songs');

  Note := TNewStaticText.Create(WizardForm);
  Note.Parent := Page;
  Note.Caption := 'Licence: GNU GPL 3';
  Note.Left := X;
  Note.Top := Songs.Top + ScaleY(36);
end;

function ShouldSkipPage(PageID: Integer): Boolean;
begin
  Result := PageID = wpSelectDir;
end;

function IsEmpty(const Dir: String): Boolean;
var
  F: TFindRec;
begin
  Result := True;
  if FindFirst(AddBackslash(Dir) + '*', F) then
    try
      repeat
        if (F.Name <> '.') and (F.Name <> '..') then Result := False;
      until not Result or not FindNext(F);
    finally
      FindClose(F);
    end;
end;

// Uninstall removes the whole folder, so it must be Fortuan's own: a new or empty one, or one that already holds Fortuan.
function NextButtonClick(CurPageID: Integer): Boolean;
var
  Dir: String;
begin
  Result := True;
  if CurPageID <> wpWelcome then Exit;
  Dir := RemoveBackslashUnlessRoot(Trim(Folder.Text));
  if DirExists(Dir) and not FileExists(AddBackslash(Dir) + '{#Exe}') and not IsEmpty(Dir) then begin
    SuppressibleMsgBox('Other files are in this folder. Choose an empty one.', mbError, MB_OK, IDOK);
    Result := False;
  end else if not DirExists(Dir) then begin
    if ForceDirectories(Dir) then
      RemoveDir(Dir)
    else begin
      SuppressibleMsgBox('This folder cannot be made. Choose another one.', mbError, MB_OK, IDOK);
      Result := False;
    end;
  end;
  if Result then WizardForm.DirEdit.Text := Dir;
end;

procedure CurPageChanged(CurPageID: Integer);
begin
  if CurPageID = wpWelcome then WizardForm.NextButton.Caption := SetupMessage(msgButtonInstall);
end;

// ---- Uninstall: one question, with a tick box for the settings. Songs, unsaved work and presets always stay.
function HasParam(const Name: String): Boolean;
var
  I: Integer;
begin
  Result := False;
  for I := 1 to ParamCount do
    if CompareText(ParamStr(I), Name) = 0 then Result := True;
end;

function InitializeUninstall: Boolean;
var
  Ask: TSetupForm;
  Title, Text: TNewStaticText;
  Settings: TNewCheckBox;
  Yes, No: TNewButton;
  Code: Integer;
  Args: String;
begin
  Result := True;
  if UninstallSilent then Exit;
  Ask := CreateCustomForm(ScaleX(380), ScaleY(168), False, False);
  try
    Ask.Caption := '{#AppName}';
    Title := TNewStaticText.Create(Ask);
    Title.Parent := Ask;
    Title.Caption := 'Remove {#AppName} from this PC?';
    Title.Font.Style := [fsBold];
    Title.Left := ScaleX(20);
    Title.Top := ScaleY(20);
    Settings := TNewCheckBox.Create(Ask);
    Settings.Parent := Ask;
    Settings.Caption := 'Also remove my settings';
    Settings.Left := ScaleX(20);
    Settings.Top := ScaleY(52);
    Settings.Width := ScaleX(340);
    Settings.Height := ScaleY(20);
    Text := TNewStaticText.Create(Ask);
    Text.Parent := Ask;
    Text.Caption := 'Your songs and presets always stay.';
    Text.Left := ScaleX(20);
    Text.Top := ScaleY(82);
    Yes := TNewButton.Create(Ask);
    Yes.Parent := Ask;
    Yes.Caption := 'Remove';
    Yes.ModalResult := mrOk;
    Yes.Default := True;
    Yes.SetBounds(ScaleX(194), ScaleY(124), ScaleX(80), ScaleY(26));
    No := TNewButton.Create(Ask);
    No.Parent := Ask;
    No.Caption := 'Cancel';
    No.ModalResult := mrCancel;
    No.Cancel := True;
    No.SetBounds(ScaleX(282), ScaleY(124), ScaleX(80), ScaleY(26));
    // Inno would ask its own question next, so the uninstaller starts again without questions
    if Ask.ShowModal = mrOk then begin
      Args := '/SILENT /SUPPRESSMSGBOXES /NORESTART';
      if Settings.Checked then Args := Args + ' /SETTINGS';
      Exec(ExpandConstant('{uninstallexe}'), Args, '', SW_SHOW, ewNoWait, Code);
    end;
  finally
    Ask.Free;
  end;
  Result := False;
end;

procedure CurUninstallStepChanged(Step: TUninstallStep);
var
  Dir: String;
begin
  if (Step <> usPostUninstall) or not HasParam('/SETTINGS') then Exit;
  // only these files: the same folder holds unsaved songs (autosave), song backups, templates and presets
  Dir := ExpandConstant('{userappdata}\Fortuan Native\');
  DeleteFile(Dir + 'settings.json');
  DeleteFile(Dir + 'settings.json.bad');
  DeleteFile(Dir + 'settings-backups.json');
  DeleteFile(Dir + 'session.json');
  DeleteFile(Dir + 'window-place.json');
  DelTree(Dir + 'updates', True, True, True);
end;

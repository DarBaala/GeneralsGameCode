[Code]
{ The page "Game language": the language of the texts and the one of the voices, apart from each other. Shown on the first install
  only; an update leaves both as they are. The game (GameLanguage.cpp) reads the lines TextLanguage and VoiceLanguage of Options.ini.
  The list of Inno Setup on this page does the work, the painted buttons lie over it (see nmteg-look.iss).
  Russian is ticked at first, whatever language Windows has; a choice that is in Options.ini already stays. }
#ifdef VoicesDir
  #define public VoiceNames ""
  #define FindHandle
  #define FindResult
  #sub AddVoiceName
    #define public VoiceNames VoiceNames + FindGetFileName(FindHandle) + "|"
  #endsub
  #for {FindHandle = FindResult = FindFirst(AddBackslash(VoicesDir) + "*.ctr", 0); FindResult; FindResult = FindNext(FindHandle)} AddVoiceName
#else
  #define VoiceNames ""
#endif
const
  { painted lines of one column }
  LangRows = 5;

var
  LangPage: TInputOptionWizardPage;
  { the folder that the list was made for }
  LangDir: String;
  { what is written into Options.ini, in the order of the list }
  LangTexts, LangVoices: TStringList;
  { the voice of the game that is Russian under another name; empty when there is none }
  RussianVoice: String;
  LangReady: TNewStaticText;

{ A line of Options.ini; empty when it is not there. }
function ReadOption(const Key: String): String;
var
  Lines: TArrayOfString;
  I, P: Integer;
begin
  Result := '';
  if not LoadStringsFromFile(UserDataDir + '\Options.ini', Lines) then
    exit;
  for I := 0 to GetArrayLength(Lines) - 1 do
  begin
    P := Pos('=', Lines[I]);
    if (P > 0) and (CompareText(Trim(Copy(Lines[I], 1, P - 1)), Key) = 0) then
      Result := Trim(Copy(Lines[I], P + 1, Length(Lines[I])));
  end;
end;

function LanguageName(const Id: String): String;
begin
  case Lowercase(Id) of
    'russian': Result := 'Русский';
    'german', 'german2': Result := 'Deutsch';
    'french': Result := 'Français';
    'italian': Result := 'Italiano';
    'spanish': Result := 'Español';
    'polish': Result := 'Polski';
    'brazilian': Result := 'Português';
    'ukrainian': Result := 'Українська';
  else
    Result := Uppercase(Copy(Id, 1, 1)) + Copy(Id, 2, Length(Id));
  end;
end;

{ The Russian editions of the game keep their voices under the name "English". Their lines have other lengths than the English ones,
  so the list of files at the start of the archive tells them apart. The same lines stand in GameLanguage.cpp. }
function IsRussianVoices(const FileName: String): Boolean;
var
  F: TFileStream;
  Data: AnsiString;
  Names, Sizes: TStringList;
  I, P, Size, Found: Integer;
begin
  Result := False;
  SetLength(Data, 262144);
  try
    F := TFileStream.Create(FileName, fmOpenRead or fmShareDenyNone);
    try
      P := F.Read(Data, Length(Data));
    finally
      F.Free;
    end;
  except
    Log('Voices not read: ' + FileName + ': ' + GetExceptionMessage);
    exit;
  end;
  SetLength(Data, P);
  Found := 0;
  Names := SplitNames('dxxoc003.wav|dxxoc014.wav|dxxoc016.wav|dxxoc031.wav|dxxou001.wav|dxxou009.wav|dxxou015.wav|dxxou017.wav|dxxou026.wav|ttoxi104.wav|');
  Sizes := SplitNames('172092|223292|212540|155196|164924|181820|207420|225340|205884|175676|');
  try
    for I := 0 to Names.Count - 1 do
    begin
      { an entry: place (4 bytes), size (4 bytes, the high one first), Data\Audio\Speech\English\<name> }
      P := Pos(AnsiString(Names[I]), Data) - 26;
      if P > 4 then
      begin
        Size := Ord(Data[P - 4]) * 16777216 + Ord(Data[P - 3]) * 65536 + Ord(Data[P - 2]) * 256 + Ord(Data[P - 1]);
        if Size = StrToInt(Sizes[I]) then
          Found := Found + 1;
      end;
    end;
  finally
    Names.Free;
    Sizes.Free;
  end;
  Result := Found >= 7;
end;

{ What the list says for a voice: the one in the folder of the game can be Russian and be called "English". }
function VoiceName(const Id: String): String;
begin
  if CompareText(Id, RussianVoice) = 0 then
    Result := LanguageName('Russian')
  else
    Result := LanguageName(Id);
end;

procedure AddVoice(const Id: String);
var
  I: Integer;
begin
  if Id = '' then
    exit;
  for I := 0 to LangVoices.Count - 1 do
    if CompareText(LangVoices[I], Id) = 0 then
      exit;
  LangVoices.Add(Id);
end;

{ The languages for the folder that is chosen now, and what is ticked at first. }
procedure FillLanguages;
var
  Find: TFindRec;
  Names: TStringList;
  Dir, Own, Old: String;
  I, Chosen: Integer;
begin
  if CompareText(LangDir, WizardDirValue) = 0 then
    exit;
  LangDir := WizardDirValue;
  Dir := AddBackslash(LangDir);

  LangVoices.Clear;
  RussianVoice := '';
  if FindFirst(Dir + 'Speech*ZH.big', Find) then
  try
    repeat
      AddVoice(Copy(Find.Name, 7, Length(Find.Name) - 12));
    until not FindNext(Find);
  finally
    FindClose(Find);
  end;
  for I := 0 to LangVoices.Count - 1 do
    if (CompareText(LangVoices[I], 'Russian') <> 0) and IsRussianVoices(Dir + 'Speech' + LangVoices[I] + 'ZH.big') then
      RussianVoice := LangVoices[I];
  { the texts of the game itself have the language of its voices }
  Own := 'English';
  if LangVoices.Count > 0 then
    Own := LangVoices[0];
  Names := SplitNames('{#VoiceNames}');
  try
    for I := 0 to Names.Count - 1 do
      AddVoice(ChangeFileExt(Names[I], ''));
  finally
    Names.Free;
  end;

  LangPage.CheckListBox.Items.Clear;
  LangTexts.Clear;
  LangPage.CheckListBox.AddGroup(CustomMessage('LookLangTexts'), '', 0, nil);
#ifdef RussianDir
  LangTexts.Add('Russian');
#else
  if FileExists(Dir + '00RussianZH.big') then
    LangTexts.Add('Russian');
#endif
  if (CompareText(Own, 'Russian') <> 0) or (LangTexts.Count = 0) then
    LangTexts.Add('English');
  Chosen := LangTexts.Count - 1;
  Old := ReadOption('TextLanguage');
  if (LangTexts[0] = 'Russian') and ((Old = '') or (CompareText(Old, 'Russian') = 0)) then
    Chosen := 0;
  for I := 0 to LangTexts.Count - 1 do
    if LangTexts[I] = 'Russian' then
      LangPage.CheckListBox.AddRadioButton(LanguageName('Russian'), '', 1, I = Chosen, True, nil)
    else
      LangPage.CheckListBox.AddRadioButton(LanguageName(Own), '', 1, I = Chosen, True, nil);

  if LangVoices.Count = 0 then
    exit;
  Chosen := 0;
  Old := ReadOption('VoiceLanguage');
  for I := 0 to LangVoices.Count - 1 do
    if (CompareText(LangVoices[I], Old) = 0) or ((Old = '') and ((CompareText(LangVoices[I], 'Russian') = 0) or (CompareText(LangVoices[I], RussianVoice) = 0))) then
      Chosen := I;
  LangPage.CheckListBox.AddGroup(CustomMessage('LookLangVoices'), '', 0, nil);
  for I := 0 to LangVoices.Count - 1 do
    LangPage.CheckListBox.AddRadioButton(VoiceName(LangVoices[I]), '', 1, I = Chosen, True, nil);
end;

{ The line of the list for a text or for a voice. }
function TextLine(const Index: Integer): Integer;
begin
  Result := 1 + Index;
end;

function VoiceLine(const Index: Integer): Integer;
begin
  Result := 2 + LangTexts.Count + Index;
end;

function ChosenText: Integer;
var
  I: Integer;
begin
  Result := 0;
  for I := 0 to LangTexts.Count - 1 do
    if LangPage.CheckListBox.Checked[TextLine(I)] then
      Result := I;
end;

function ChosenVoice: Integer;
var
  I: Integer;
begin
  Result := -1;
  for I := 0 to LangVoices.Count - 1 do
    if LangPage.CheckListBox.Checked[VoiceLine(I)] then
      Result := I;
end;

procedure LangPaint;
var
  I: Integer;
begin
  for I := 0 to LangRows - 1 do
  begin
    LookLangs[I].Visible := I < LangTexts.Count;
    if I < LangTexts.Count then
      LookPaintTick(LookLangs[I], True, I = ChosenText, LangPage.CheckListBox.ItemCaption[TextLine(I)]);
    LookLangs[LangRows + I].Visible := I < LangVoices.Count;
    if I < LangVoices.Count then
      LookPaintTick(LookLangs[LangRows + I], True, I = ChosenVoice, LangPage.CheckListBox.ItemCaption[VoiceLine(I)]);
  end;
end;

procedure LangClick(Sender: TObject);
var
  I: Integer;
begin
  for I := 0 to LangRows - 1 do
    if Sender = LookLangs[I] then
      LangPage.CheckListBox.Checked[TextLine(I)] := True
    else if Sender = LookLangs[LangRows + I] then
      LangPage.CheckListBox.Checked[VoiceLine(I)] := True;
  LangPaint;
end;

{ Two columns: the texts on the left, the voices on the right. }
procedure LangBuild;
var
  I, Half, Top, Y: Integer;
begin
  Half := WizardForm.InnerNotebook.Width div 2;
  LangPage.SubCaptionLabel.Visible := False;
  LangPage.CheckListBox.Visible := False;
  Top := LookBelow(LookText(LangPage.Surface, 0, LS(2), Half - LS(12), 120, LookYellow, True, CustomMessage('LookLangTexts'))) + LS(8);
  if LangVoices.Count > 0 then
    LookText(LangPage.Surface, Half, LS(2), Half, 120, LookYellow, True, CustomMessage('LookLangVoices'));
  SetArrayLength(LookLangs, 2 * LangRows);
  for I := 0 to LangRows - 1 do
  begin
    Y := Top + I * LS(33);
    LookLangs[I] := LookButton(LangPage.Surface, -LS(4), Y, Half - LS(12), LS(30), @LangClick);
    LookLangs[LangRows + I] := LookButton(LangPage.Surface, Half - LS(4), Y, Half, LS(30), @LangClick);
  end;
  I := LangTexts.Count;
  if LangVoices.Count > I then
    I := LangVoices.Count;
  if I > LangRows then
    I := LangRows;
  LookText(LangPage.Surface, 0, Top + I * LS(33) + LS(14), WizardForm.InnerNotebook.Width, 100, LookGrey, False, CustomMessage('LookLangNote'));
end;

<event('InitializeWizard')>
procedure LangInitializeWizard;
begin
  LangTexts := TStringList.Create;
  LangVoices := TStringList.Create;
  LangPage := CreateInputOptionPage(wpSelectTasks, CustomMessage('LookLang'), '', CustomMessage('LookLangNote'), False, False);
end;

<event('ShouldSkipPage')>
function LangSkipPage(PageID: Integer): Boolean;
begin
  Result := (PageID = LangPage.ID) and not IsFirstInstall;
end;

<event('CurPageChanged')>
procedure LangPageChanged(CurPageID: Integer);
var
  Text: TNewStaticText;
begin
  if CurPageID = LangPage.ID then
  begin
    FillLanguages;
    if LookOn then
    begin
      WizardForm.PageNameLabel.Caption := CustomMessage('LookLang');
      if GetArrayLength(LookLangs) = 0 then
        LangBuild;
      LangPaint;
    end;
  end;
  if (CurPageID = wpReady) and LookOn then
  begin
    if LangReady = nil then
    begin
      Text := LookText(WizardForm.ReadyPage, 0, LookBelow(LookReadyKeys) + LS(14), WizardForm.InnerNotebook.Width, 95, LookGrey, False, CustomMessage('LookLang'));
      LangReady := LookText(WizardForm.ReadyPage, 0, LookBelow(Text) + LS(2), WizardForm.InnerNotebook.Width, 110, LookWhite, False, ' ');
      if not IsFirstInstall then
      begin
        Text.Visible := False;
        LangReady.Visible := False;
      end;
    end;
    if IsFirstInstall then
    begin
      FillLanguages;
      if ChosenVoice >= 0 then
        LangReady.Caption := FmtMessage(CustomMessage('LookLangReady'), [LangPage.CheckListBox.ItemCaption[TextLine(ChosenText)], VoiceName(LangVoices[ChosenVoice])])
      else
        LangReady.Caption := FmtMessage(CustomMessage('LookLangReadyTexts'), [LangPage.CheckListBox.ItemCaption[TextLine(ChosenText)]]);
    end;
  end;
end;

{ Called by CurStepChanged on the first install only, when the options file is there. }
procedure WriteLanguages;
begin
  FillLanguages;
  SetOption('TextLanguage', LangTexts[ChosenText], True);
  if ChosenVoice >= 0 then
    SetOption('VoiceLanguage', LangVoices[ChosenVoice], True);
  Log('Language: texts ' + LangTexts[ChosenText] + ', voices ' + IntToStr(ChosenVoice) + ' of ' + IntToStr(LangVoices.Count) + ', Russian under the name "' + RussianVoice + '"');
end;

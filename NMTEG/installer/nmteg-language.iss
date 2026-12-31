[Code]
{ The page "Game language": the language of the texts and the one of the voices, apart from each other. Shown on the first install
  only; an update leaves both as they are. The game (GameLanguage.cpp) reads the lines TextLanguage and VoiceLanguage of Options.ini.
  The list of Inno Setup on this page does the work, the painted buttons lie over it (see nmteg-look.iss).
  /TestUILanguage=<number>   with /TestMode=1: takes this for the language of Windows }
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

{ Windows in Russian or in the language of a country where most players read Russian. }
function IsRussianWindows: Boolean;
var
  Language: Integer;
begin
  Language := GetUILanguage;
  if TestMode then
    Language := StrToIntDef(ExpandConstant('{param:TestUILanguage|}'), Language);
  case Language and $3FF of
    $19, { Russian }
    $22, { Ukrainian }
    $23, { Belarusian }
    $3F, { Kazakh }
    $40, { Kyrgyz }
    $43, { Uzbek }
    $28, { Tajik }
    $42, { Turkmen }
    $2B, { Armenian }
    $2C, { Azerbaijani }
    $44, { Tatar }
    $6D: { Bashkir }
      Result := True;
  else
    Result := False;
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
  if FindFirst(Dir + 'Speech*ZH.big', Find) then
  try
    repeat
      AddVoice(Copy(Find.Name, 7, Length(Find.Name) - 12));
    until not FindNext(Find);
  finally
    FindClose(Find);
  end;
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
  if (LangTexts[0] = 'Russian') and ((CompareText(Old, 'Russian') = 0) or ((Old = '') and IsRussianWindows)) then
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
    if CompareText(LangVoices[I], Old) = 0 then
      Chosen := I;
  LangPage.CheckListBox.AddGroup(CustomMessage('LookLangVoices'), '', 0, nil);
  for I := 0 to LangVoices.Count - 1 do
    LangPage.CheckListBox.AddRadioButton(LanguageName(LangVoices[I]), '', 1, I = Chosen, True, nil);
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
        LangReady.Caption := FmtMessage(CustomMessage('LookLangReady'), [LangPage.CheckListBox.ItemCaption[TextLine(ChosenText)], LanguageName(LangVoices[ChosenVoice])])
      else
        LangReady.Caption := FmtMessage(CustomMessage('LookLangReadyTexts'), [LangPage.CheckListBox.ItemCaption[TextLine(ChosenText)]]);
    end;
  end;
end;

{ After the options file is there (CurStepChanged in nmteg-zh64.iss). An update or a repair changes nothing here. }
<event('CurStepChanged')>
procedure LangStepChanged(CurStep: TSetupStep);
begin
  if (CurStep <> ssPostInstall) or not FirstInstall then
    exit;
  FillLanguages;
  SetOption('TextLanguage', LangTexts[ChosenText], True);
  if ChosenVoice >= 0 then
    SetOption('VoiceLanguage', LangVoices[ChosenVoice], True);
  Log('Language: texts ' + LangTexts[ChosenText] + ', voices ' + IntToStr(ChosenVoice) + ' of ' + IntToStr(LangVoices.Count));
end;

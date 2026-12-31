[Code]
{ The pages of the setup, see nmteg-look.iss. }
var
  LookOn, LookInfoLong: Boolean;
  LookBackShown: String;
  LookFocusBefore: Longword;
  LookPageTicks: Integer;
  LookLeft, LookRight, LookMore, LookBrowse, LookTickKeys, LookTickOld, LookTickRun: TBitmapButton;
  LookLeftState, LookRightState: String;
  LookGames: array of TBitmapButton;
  { the page of nmteg-language.iss: two for the texts, the others for the voices }
  LookLangs: array of TBitmapButton;
  LookInfoShort: array of TNewStaticText;
  LookReadyDir, LookReadyKeys, LookPercent: TNewStaticText;
  LookBarBack, LookBarFill, LookHere: TBitmapImage;

{ ---- background ---- }
procedure LookSetBack(const Name: String);
var
  Images: TArrayOfGraphic;
  Sizes: TArrayOfInteger;
  I, Best: Integer;
  FileName: String;
begin
  if LookBackShown = Name then
    exit;
  Sizes := [596, 796, 994, 1193, 1272, 1630];
  Best := 0;
  for I := 1 to GetArrayLength(Sizes) - 1 do
    if Abs(Sizes[I] - WizardForm.ClientWidth) < Abs(Sizes[Best] - WizardForm.ClientWidth) then
      Best := I;
  FileName := Name + '-' + IntToStr(Sizes[Best]) + '.png';
  SetArrayLength(Images, 1);
  Images[0] := TPngImage.Create;
  try
    if not FileExists(ExpandConstant('{tmp}\') + FileName) then
      ExtractTemporaryFile(FileName);
    Images[0].LoadFromFile(ExpandConstant('{tmp}\') + FileName);
    WizardSetBackImage(Images, True, False, 255);
    LookBackShown := Name;
  finally
    Images[0].Free;
  end;
end;

{ ---- the two buttons ---- }
{ The setup has refused to install (a file is missing for the light setup, for example): its page says "press Cancel". }
function LookRefused: Boolean;
begin
  Result := (WizardForm.CurPageID = wpPreparing) and not (WizardForm.NextButton.Visible and WizardForm.NextButton.Enabled);
end;

function LookLeftButton: TNewButton;
begin
  if WizardForm.BackButton.Visible and not LookRefused then
    Result := WizardForm.BackButton
  else
    Result := WizardForm.CancelButton;
end;

{ A small yellow bar beside the tick, the choice or the line that has the keyboard, only after Tab. }
procedure LookMarkFocus;
var
  All: array of TBitmapButton;
  Page: TWinControl;
  A, B: TLookRect;
  I, Here: Integer;
begin
  All := [LookTickOld, LookTickKeys, LookTickRun, LookMore, LookBrowse];
  for I := 0 to GetArrayLength(LookGames) - 1 do
  begin
    SetArrayLength(All, GetArrayLength(All) + 1);
    All[GetArrayLength(All) - 1] := LookGames[I];
  end;
  for I := 0 to GetArrayLength(LookLangs) - 1 do
  begin
    SetArrayLength(All, GetArrayLength(All) + 1);
    All[GetArrayLength(All) - 1] := LookLangs[I];
  end;
  Here := -1;
  for I := 0 to GetArrayLength(All) - 1 do
    if (All[I] <> nil) and All[I].Focused then
      Here := I;
  { Inno Setup itself gives it the keyboard when the page opens; a click does so too, but then the mouse is still there }
  LookPageTicks := LookPageTicks + 1;
  if (Here >= 0) and (LookPageTicks > 5) and (LookFocus <> LookFocusBefore) and not LookOver(All[Here]) then
    LookKeyboard := True;
  LookFocusBefore := LookFocus;
  if (Here < 0) or not LookKeyboard then
  begin
    LookHere.Visible := False;
    exit;
  end;
  if WizardForm.CurPageID = wpFinished then
    Page := WizardForm.FinishedPage
  else
    Page := WizardForm.InnerPage;
  if LookHere.Parent <> Page then
    LookHere.Parent := Page;
  if LookGetWindowRect(All[Here].Handle, A) and LookGetWindowRect(Page.Handle, B) then
    LookHere.SetBounds(A.Left - B.Left - LS(8), A.Top - B.Top + LS(3), LS(3), All[Here].Height - LS(6));
  LookHere.Visible := True;
end;

procedure LookSync;
var
  Left: String;
begin
  LookWatchFocus([WizardForm.NextButton, WizardForm.BackButton, WizardForm.CancelButton]);
  LookMarkFocus;
  Left := '';
  if WizardForm.CurPageID = wpWelcome then
    Left := CustomMessage('LookExit');
  LookSyncOne(LookRight, WizardForm.NextButton, True, WizardForm.CurPageID <> wpFinished, '', LookRightState);
  LookSyncOne(LookLeft, LookLeftButton, False, False, Left, LookLeftState);
  if LookRefused then
  begin
    LookRight.Visible := False;
    WizardForm.NextButton.Left := -2 * WizardForm.NextButton.Width;
    WizardForm.CancelButton.TabStop := True;
  end
  else
    WizardForm.NextButton.Left := LookRight.Left;
  WizardForm.BackButton.TabStop := LookRight.Visible;
end;

procedure LookLeftClick(Sender: TObject);
var
  Real: TNewButton;
begin
  Real := LookLeftButton;
  if Real.Visible and Real.Enabled then
    Real.OnClick(Real);
end;

procedure LookRightClick(Sender: TObject);
begin
  if WizardForm.NextButton.Visible and WizardForm.NextButton.Enabled then
    WizardForm.NextButton.OnClick(WizardForm.NextButton);
end;

procedure LookTick(Wnd, Msg, Id, Time: Longword);
begin
  if LookAsking then
    LookAskSync
  else if LookOn and (LookTimer <> 0) then
    LookSync;
end;

{ The mouse and the keyboard are looked at only while the pages wait for the player, never while something is installed. }
procedure LookWatch(const Active: Boolean);
begin
  if Active and (LookTimer = 0) then
    LookTimer := LookSetTimer(0, 0, 60, CreateCallback(@LookTick))
  else if not Active and (LookTimer <> 0) then
  begin
    LookKillTimer(0, LookTimer);
    LookTimer := 0;
  end;
end;

{ ---- what the ticks do: they set the real list ---- }
procedure LookPaintKeys;
begin
  LookPaintTick(LookTickKeys, False, WizardIsTaskSelected('wasd'), CustomMessage('LookKeysTick'));
end;

procedure LookKeysClick(Sender: TObject);
var
  I: Integer;
begin
  I := WizardForm.TasksList.Items.Count - 1;
  WizardForm.TasksList.Checked[I] := not WizardForm.TasksList.Checked[I];
  LookPaintKeys;
end;

procedure LookOldClick(Sender: TObject);
begin
  if Sender <> nil then
    OldPage.Values[0] := not OldPage.Values[0];
  LookPaintTick(LookTickOld, False, OldPage.Values[0], CustomMessage('LookOldTick'));
end;

procedure LookRunClick(Sender: TObject);
begin
  if WizardForm.RunList.Items.Count = 0 then
    exit;
  if Sender <> nil then
    WizardForm.RunList.Checked[0] := not WizardForm.RunList.Checked[0];
  LookPaintTick(LookTickRun, False, WizardForm.RunList.Checked[0], CustomMessage('RunGame'));
end;

procedure LookGameClick(Sender: TObject);
var
  I, Width: Integer;
  Text: String;
begin
  for I := 0 to GetArrayLength(LookGames) - 1 do
    if Sender = LookGames[I] then
      GamePage.SelectedValueIndex := I;
  for I := 0 to GetArrayLength(LookGames) - 1 do
  begin
    Text := GamePage.CheckListBox.ItemCaption[I];
    Width := LookGames[I].Width - LS(36);
    LookFont(LookGames[I].Bitmap.Canvas.Font, 110, LookWhite, False);
    if LookGames[I].Bitmap.Canvas.TextWidth(Text) > Width then
      Text := MinimizePathName(Text, LookGames[I].Bitmap.Canvas.Font, Width);
    LookPaintTick(LookGames[I], True, GamePage.SelectedValueIndex = I, Text);
  end;
end;

procedure LookBrowseClick(Sender: TObject);
begin
  WizardForm.DirBrowseButton.OnClick(WizardForm.DirBrowseButton);
end;

procedure LookMoreClick(Sender: TObject);
var
  I: Integer;
  Text: String;
  Canvas: TCanvas;
begin
  if Sender <> nil then
    LookInfoLong := not LookInfoLong;
  for I := 0 to GetArrayLength(LookInfoShort) - 1 do
    LookInfoShort[I].Visible := not LookInfoLong;
  WizardForm.InfoBeforeMemo.Visible := LookInfoLong;
  if LookInfoLong then
    Text := CustomMessage('LookLess')
  else
    Text := CustomMessage('LookMore');
  LookCanvas(LookMore, StrToColor(LookBack));
  Canvas := LookMore.Bitmap.Canvas;
  LookFont(Canvas.Font, 95, LookYellow, False);
  Canvas.Font.Style := [fsUnderline];
  Canvas.Brush.Color := StrToColor(LookBack);
  Canvas.TextOut(LS(4), (LookMore.Height - Canvas.TextHeight(Text)) div 2, Text);
  LookMore.Caption := Text;
  LookMore.Invalidate;
end;

{ ---- the pages ---- }
procedure LookKeyCaps(Parent: TWinControl; const X, Y: Integer);
var
  Image: TBitmapImage;
  Canvas: TCanvas;
  I, Size, Gap, Left, Top: Integer;
  Letter: String;
begin
  Size := LS(34);
  Gap := LS(5);
  Image := TBitmapImage.Create(WizardForm);
  Image.Parent := Parent;
  Image.SetBounds(X, Y, 3 * Size + 2 * Gap, 2 * Size + Gap);
  Image.Bitmap.Width := Image.Width;
  Image.Bitmap.Height := Image.Height;
  Canvas := Image.Bitmap.Canvas;
  LookFill(Canvas, 0, 0, Image.Width, Image.Height, StrToColor(LookBack));
  for I := 1 to 4 do
  begin
    Letter := Copy('WASD', I, 1);
    if I = 1 then
    begin
      Left := Size + Gap;
      Top := 0;
    end
    else
    begin
      Left := (I - 2) * (Size + Gap);
      Top := Size + Gap;
    end;
    LookFill(Canvas, Left, Top, Size, Size, StrToColor('#16222d'));
    LookFrame(Canvas, Left, Top, Size, Size, LS(1), StrToColor('#3a5063'));
    LookFill(Canvas, Left, Top + Size - LS(2), Size, LS(2), StrToColor(LookYellow));
    LookFont(Canvas.Font, 120, LookWhite, True);
    Canvas.Brush.Color := StrToColor('#16222d');
    Canvas.TextOut(Left + (Size - Canvas.TextWidth(Letter)) div 2, Top + (Size - LS(2) - Canvas.TextHeight(Letter)) div 2, Letter);
  end;
end;

procedure LookFolder(Button: TBitmapButton);
var
  Canvas: TCanvas;
  W, H, T, X, Y, C: Integer;
begin
  LookCanvas(Button, StrToColor('#16222d'));
  Canvas := Button.Bitmap.Canvas;
  T := LS(1);
  LookFrame(Canvas, 0, 0, Button.Width, Button.Height, T, StrToColor('#3a5063'));
  C := StrToColor(LookYellow);
  W := LS(18);
  H := LS(13);
  X := (Button.Width - W) div 2;
  Y := (Button.Height - H) div 2 + LS(1);
  LookFrame(Canvas, X, Y, W, H, T, C);
  LookFill(Canvas, X, Y - LS(3), LS(7), LS(3), C);
  LookFill(Canvas, X, Y + LS(3), W, T, C);
  Button.Caption := CustomMessage('LookBrowse');
  Button.Invalidate;
end;

procedure LookBuildFirst;
var
  Text: TNewStaticText;
  Page: TNewNotebookPage;
begin
  Page := WizardForm.WelcomePage;
  WizardForm.WelcomeLabel1.Visible := False;
  WizardForm.WelcomeLabel2.Visible := False;
  WizardForm.WizardBitmapImage.Visible := False;
  Text := LookText(Page, LS(39), LS(160), LS(230), 90, LookGrey, False, FmtMessage(CustomMessage('LookVersion'), ['{#PatchVersion}']));
  Text := LookText(Page, LS(36), LookBelow(Text) + LS(6), LS(250), 285, LookWhite, True, 'Generals');
#ifdef ContraDir
  LookText(Page, LS(39), LookBelow(Text) + LS(6), LS(230), 115, LookGrey, True, 'Zero Hour + Contra 009');
#else
  LookText(Page, LS(39), LookBelow(Text) + LS(6), LS(230), 115, LookGrey, True, 'Zero Hour');
#endif
end;

{ The same text in our colour: this kind of field takes a colour only from RTF. }
function LookColored(const Text: String): AnsiString;
var
  I, Code: Integer;
begin
  Result := '{\rtf1\ansi{\fonttbl{\f0 Segoe UI;}}{\colortbl;\red223\green231\blue238;}\f0\fs' + IntToStr(2 * WizardForm.Font.Size) + '\cf1 ';
  for I := 1 to Length(Text) do
  begin
    Code := Ord(Text[I]);
    if Code = 10 then
      Result := Result + '\par '
    else if Code >= 128 then
      Result := Result + '\u' + IntToStr(Code) + '?'
    else if (Text[I] = '\') or (Text[I] = '{') or (Text[I] = '}') then
      Result := Result + '\' + AnsiString(Text[I])
    else if Code >= 32 then
      Result := Result + AnsiString(Text[I]);
  end;
  Result := Result + '}';
end;

procedure LookBuildInfo;
var
  I, Y, Width: Integer;
  Page: TNewNotebookPage;
begin
  Page := WizardForm.InfoBeforePage;
  Width := WizardForm.InnerNotebook.Width;
  WizardForm.InfoBeforeClickLabel.Visible := False;
  WizardForm.InfoBeforeMemo.SetBounds(0, 0, Width, LS(196));
  LookField(WizardForm.InfoBeforeMemo, WizardForm.InfoBeforeMemo.Font);
  WizardForm.InfoBeforeMemo.Color := StrToColor('#111d27');
  WizardForm.InfoBeforeMemo.RTFText := LookColored(WizardForm.InfoBeforeMemo.Text);
  SetArrayLength(LookInfoShort, 9);
  Y := LS(2);
  for I := 0 to 2 do
  begin
    LookInfoShort[I * 3] := LookText(Page, LS(2), Y, LS(20), 120, LookYellow, True, #$2713);
    LookInfoShort[I * 3].Font.Name := 'Segoe UI Symbol';
    LookInfoShort[I * 3 + 1] := LookText(Page, LS(28), Y, Width - LS(28), 120, LookWhite, True, CustomMessage('LookInfo' + IntToStr(I + 1)));
    Y := LookBelow(LookInfoShort[I * 3 + 1]) + LS(1);
    LookInfoShort[I * 3 + 2] := LookText(Page, LS(28), Y, Width - LS(28), 100, LookGrey, False, CustomMessage('LookInfo' + IntToStr(I + 1) + 'b'));
    Y := LookBelow(LookInfoShort[I * 3 + 2]) + LS(12);
  end;
  LookMore := LookButton(Page, -LS(4), LS(204), LS(330), LS(26), @LookMoreClick);
  LookMoreClick(nil);
end;

procedure LookBuildDir;
var
  Page: TNewNotebookPage;
  Text: TNewStaticText;
  Width: Integer;
begin
  Page := WizardForm.SelectDirPage;
  Width := WizardForm.InnerNotebook.Width;
  WizardForm.SelectDirBitmapImage.Visible := False;
  WizardForm.SelectDirLabel.Visible := False;
  WizardForm.SelectDirBrowseLabel.Visible := False;
  WizardForm.DirBrowseButton.Visible := False;
  Text := LookText(Page, 0, LS(2), Width, 105, LookGrey, False, CustomMessage('LookDirText'));
  WizardForm.DirEdit.Font.Height := MulDiv(LookFontHeight, 110, 90);
  LookField(WizardForm.DirEdit, WizardForm.DirEdit.Font);
  WizardForm.DirEdit.Color := StrToColor('#111d27');
  WizardForm.DirEdit.SetBounds(0, LookBelow(Text) + LS(12), Width - LS(48), WizardForm.DirEdit.Height);
  LookStrip(Page, 0, LookBelow(WizardForm.DirEdit), WizardForm.DirEdit.Width, LS(2), LookYellow);
  LookBrowse := LookButton(Page, Width - LS(38), WizardForm.DirEdit.Top, LS(38), WizardForm.DirEdit.Height + LS(2), @LookBrowseClick);
  LookFolder(LookBrowse);
  Text := LookText(Page, 0, LookBelow(LookBrowse) + LS(18), Width, 105, LookWhite, False, CustomMessage('LookDirText2'));
  WizardForm.DiskSpaceLabel.StyleElements := WizardForm.DiskSpaceLabel.StyleElements - [seFont];
  LookFont(WizardForm.DiskSpaceLabel.Font, 95, LookGrey, False);
  WizardForm.DiskSpaceLabel.SetBounds(0, LookBelow(Text) + LS(8), Width, LS(20));
end;

procedure LookBuildKeys;
var
  Page: TNewNotebookPage;
  Width: Integer;
begin
  Page := WizardForm.SelectTasksPage;
  Width := WizardForm.InnerNotebook.Width;
  WizardForm.SelectTasksLabel.Visible := False;
  WizardForm.TasksList.Visible := False;
  LookKeyCaps(Page, 0, LS(4));
  LookTickKeys := LookButton(Page, -LS(4), LS(92), Width, LS(30), @LookKeysClick);
  LookText(Page, LS(28), LookBelow(LookTickKeys) + LS(6), Width - LS(28), 100, LookGrey, False, CustomMessage('LookKeysText'));
end;

procedure LookBuildReady;
var
  Page: TNewNotebookPage;
  Text: TNewStaticText;
  Width: Integer;
begin
  Page := WizardForm.ReadyPage;
  Width := WizardForm.InnerNotebook.Width;
  WizardForm.ReadyLabel.Visible := False;
  WizardForm.ReadyMemo.Visible := False;
  Text := LookText(Page, 0, LS(2), Width, 110, LookWhite, False, CustomMessage('LookReadyText'));
  Text := LookText(Page, 0, LookBelow(Text) + LS(20), Width, 95, LookGrey, False, CustomMessage('LookReadyDir'));
  LookReadyDir := LookText(Page, 0, LookBelow(Text) + LS(2), Width, 110, LookWhite, False, ' ');
  Text := LookText(Page, 0, LookBelow(LookReadyDir) + LS(14), Width, 95, LookGrey, False, CustomMessage('LookReadyKeys'));
  LookReadyKeys := LookText(Page, 0, LookBelow(Text) + LS(2), Width, 110, LookWhite, False, ' ');
end;

procedure LookBuildCopy;
var
  Page: TNewNotebookPage;
  Width: Integer;
begin
  Page := WizardForm.InstallingPage;
  Width := WizardForm.InnerNotebook.Width;
  WizardForm.ProgressGauge.Visible := False;
  WizardForm.FilenameLabel.Visible := False;
  LookPercent := LookText(Page, 0, LS(6), Width, 300, LookWhite, True, '0 %');
  LookBarBack := LookStrip(Page, 0, LookBelow(LookPercent) + LS(12), Width, LS(8), '#1d2c3a');
  LookBarFill := LookStrip(Page, 0, LookBarBack.Top, 0, LS(8), LookYellow);
  WizardForm.StatusLabel.StyleElements := WizardForm.StatusLabel.StyleElements - [seFont];
  LookFont(WizardForm.StatusLabel.Font, 100, LookGrey, False);
  WizardForm.StatusLabel.SetBounds(0, LookBelow(LookBarBack) + LS(12), Width, LS(20));
  LookText(Page, 0, LookBelow(WizardForm.StatusLabel) + LS(16), Width, 105, LookWhite, False, CustomMessage('LookCopyText'));
end;

procedure LookBuildLast;
var
  Page: TNewNotebookPage;
  Text: TNewStaticText;
begin
  Page := WizardForm.FinishedPage;
  WizardForm.WizardBitmapImage2.Visible := False;
  WizardForm.FinishedHeadingLabel.Visible := False;
  WizardForm.FinishedLabel.Visible := False;
  Text := LookText(Page, LS(36), LS(150), LS(240), 285, LookWhite, True, CustomMessage('LookDone'));
  Text := LookText(Page, LS(39), LookBelow(Text) + LS(6), LS(210), 105, LookGrey, False, CustomMessage('LookDoneText'));
  LookTickRun := LookButton(Page, LS(35), LookBelow(Text) + LS(14), LS(180), LS(30), @LookRunClick);
end;

{ pages that the script itself makes when it needs them }
procedure LookBuildOwn(const PageID: Integer);
var
  I, Width: Integer;
begin
  Width := WizardForm.InnerNotebook.Width;
  if (OldPage <> nil) and (PageID = OldPage.ID) and (LookTickOld = nil) then
  begin
    OldPage.SubCaptionLabel.Visible := False;
    OldPage.CheckListBox.Visible := False;
    I := LookBelow(LookText(OldPage.Surface, 0, LS(2), Width, 110, LookWhite, False, CustomMessage('LookOldText')));
    LookTickOld := LookButton(OldPage.Surface, -LS(4), I + LS(18), Width, LS(30), @LookOldClick);
    LookOldClick(nil);
  end;
  { more copies than fit: the list of Inno Setup stays, it can scroll }
  if (GamePage <> nil) and (PageID = GamePage.ID) and (GetArrayLength(LookGames) = 0) then
  begin
    GamePage.SubCaptionLabel.Visible := False;
    I := LookBelow(LookText(GamePage.Surface, 0, LS(2), Width, 110, LookWhite, False, CustomMessage('LookPickText'))) + LS(12);
    if GamePage.CheckListBox.Items.Count > 5 then
    begin
      GamePage.CheckListBox.SetBounds(0, I, Width, WizardForm.InnerNotebook.Height - I);
      exit;
    end;
    GamePage.CheckListBox.Visible := False;
    SetArrayLength(LookGames, GamePage.CheckListBox.Items.Count);
    Width := I;
    for I := 0 to GetArrayLength(LookGames) - 1 do
      LookGames[I] := LookButton(GamePage.Surface, -LS(4), Width + I * LS(33), WizardForm.InnerNotebook.Width + LS(4), LS(30), @LookGameClick);
    LookGameClick(nil);
  end;
end;

function LookTitle(const PageID: Integer): String;
begin
  Result := '';
  case PageID of
    wpInfoBefore: Result := 'LookInfo';
    wpSelectDir: Result := 'LookDir';
    wpSelectTasks: Result := 'LookKeys';
    wpReady: Result := 'LookReady';
    wpInstalling: Result := 'LookCopy';
  else
    if (OldPage <> nil) and (PageID = OldPage.ID) then
      Result := 'LookOld'
    else if (GamePage <> nil) and (PageID = GamePage.ID) then
      Result := 'LookPick';
  end;
end;

<event('InitializeWizard')>
procedure LookInitializeWizard;
begin
  LookOn := IsDarkInstallMode and (Pos('/verysilent', Lowercase(GetCmdTail)) = 0);
  if not LookOn then
    exit;
  LookWide := WizardForm.ClientWidth;
  LookMeasure(WizardForm);
  LookTitleBar(WizardForm);
  LookSetBack('h');
  WizardForm.MainPanel.SetBounds(0, 0, WizardForm.ClientWidth, LS(112));
  WizardForm.PageDescriptionLabel.Visible := False;
  WizardForm.WizardSmallBitmapImage.Visible := False;
  WizardForm.PageNameLabel.StyleElements := WizardForm.PageNameLabel.StyleElements - [seFont];
  LookFont(WizardForm.PageNameLabel.Font, 165, LookWhite, True);
  WizardForm.PageNameLabel.SetBounds(LS(37), LS(68), LS(520), LS(36));
  LookText(WizardForm.MainPanel, LS(193), LS(23), LS(100), 100, LookGrey, False, '{#PatchVersion}');
  WizardForm.InnerNotebook.SetBounds(LS(38), LS(114), LS(520), LS(238));
  WizardForm.BeveledLabel.Visible := False;

  LookLeft := LookButton(WizardForm, LS(24), LS(377), LS(144), LS(38), @LookLeftClick);
  LookRight := LookButton(WizardForm, LS(398), LS(377), LS(174), LS(38), @LookRightClick);
  LookHere := LookStrip(WizardForm.InnerPage, 0, 0, LS(3), LS(3), LookYellow);
  LookHere.Visible := False;
  LookLeft.TabStop := False;
  LookRight.TabStop := False;
  WizardForm.NextButton.SetBounds(LookRight.Left, LookRight.Top, LookRight.Width, LookRight.Height);
  WizardForm.BackButton.SetBounds(LookLeft.Left, LookLeft.Top, LookLeft.Width, LookLeft.Height);
  WizardForm.CancelButton.SetBounds(LookLeft.Left, LookLeft.Top, LookLeft.Width, LookLeft.Height);
  LookLeft.BringToFront;
  LookRight.BringToFront;

  LookBuildFirst;
  LookBuildInfo;
  LookBuildDir;
  LookBuildKeys;
  LookBuildReady;
  LookBuildCopy;
  LookBuildLast;
end;

<event('CurPageChanged')>
procedure LookPageChanged(CurPageID: Integer);
begin
  if not LookOn then
    exit;
  if (CurPageID = wpWelcome) or (CurPageID = wpFinished) then
    LookSetBack('h')
  else
    LookSetBack('p');
  LookBuildOwn(CurPageID);
  if LookTitle(CurPageID) <> '' then
    WizardForm.PageNameLabel.Caption := CustomMessage(LookTitle(CurPageID));
  case CurPageID of
    { Inno Setup shows the texts of these two pages again when it opens them }
    wpInfoBefore:
      LookMoreClick(nil);
    wpSelectTasks:
      LookPaintKeys;
    wpReady:
      begin
        WizardForm.ReadyMemo.Visible := False;
        LookReadyDir.Caption := MinimizePathName(WizardDirValue, LookReadyDir.Font, LookReadyDir.Width);
        if WizardIsTaskSelected('wasd') then
          LookReadyKeys.Caption := CustomMessage('LookReadyKeysOn')
        else
          LookReadyKeys.Caption := CustomMessage('LookReadyKeysOff');
      end;
    wpFinished:
      begin
        { the list stays "visible", only out of sight: Inno Setup starts what is ticked in it }
        WizardForm.RunList.TabStop := False;
        WizardForm.RunList.Left := -2 * WizardForm.ClientWidth;
        LookTickRun.Visible := WizardForm.RunList.Items.Count > 0;
        LookRunClick(nil);
      end;
  end;
  { Escape and the X of the window press the Cancel button, so it has to stay: out of sight where "Back" has its place }
  if WizardForm.BackButton.Visible then
    WizardForm.CancelButton.Left := -2 * WizardForm.CancelButton.Width
  else
    WizardForm.CancelButton.Left := LookLeft.Left;
  WizardForm.CancelButton.TabStop := not WizardForm.BackButton.Visible;
  LookFocusAtStart := 0;
  LookPageTicks := 0;
  LookKeyboard := False;
  LookRightState := '';
  LookLeftState := '';
  LookSync;
  LookWatch(CurPageID <> wpInstalling);
end;

<event('NextButtonClick')>
function LookNextClick(CurPageID: Integer): Boolean;
begin
  Result := True;
  if LookOn and (CurPageID = wpFinished) then
    LookWatch(False);
end;

<event('CurInstallProgressChanged')>
procedure LookProgress(CurProgress, MaxProgress: Integer);
var
  Part: Integer;
begin
  if not LookOn or (MaxProgress <= 0) then
    exit;
  Part := MulDiv(LookBarBack.Width, CurProgress, MaxProgress);
  if Part <> LookBarFill.Width then
    LookBarFill.Width := Part;
  Part := MulDiv(100, CurProgress, MaxProgress);
  if LookPercent.Caption <> IntToStr(Part) + ' %' then
    LookPercent.Caption := IntToStr(Part) + ' %';
end;

<event('DeinitializeSetup')>
procedure LookEnd;
begin
  LookWatch(False);
end;

{ "Exit?" in our window instead of the one of Inno Setup, with the same text and the same answer. }
<event('CancelButtonClick')>
procedure LookCancel(CurPageID: Integer; var Cancel, Confirm: Boolean);
begin
  if LookOn and Confirm and not Restarting then
  begin
    Cancel := LookMsgBox(SetupMessage(msgExitSetupMessage), mbConfirmation, MB_YESNO or MB_DEFBUTTON2) = IDYES;
    Confirm := False;
  end;
end;

{ ---- uninstall ---- }
<event('InitializeUninstallProgressForm')>
procedure LookUninstall;
begin
  if not IsDarkInstallMode then
    exit;
  LookMeasure(UninstallProgressForm);
  LookTitleBar(UninstallProgressForm);
  LookStrip(UninstallProgressForm, 0, 0, UninstallProgressForm.ClientWidth, LS(3), LookYellow).BringToFront;
end;

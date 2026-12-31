[CustomMessages]
; The look of the setup: dark blue, the logo, a yellow button. This file (before the code of nmteg-zh64.iss) holds the texts, the
; painting and the message window; nmteg-look-pages.iss (after it) the pages. Nothing here decides what is installed. The buttons, lists and fields of Inno Setup stay and do the work:
; the painted ones lie on top of them or call them, so keyboard, Escape and silent runs are as they were.
; Not used with /VERYSILENT and with a high-contrast theme of Windows (then the wizard looks as Inno Setup makes it).
; The backgrounds are made by look\look.ps1.

ru.LookVersion=Версия %1
en.LookVersion=Version %1
ru.LookExit=Выход
en.LookExit=Exit
ru.LookInfo=Что будет установлено
en.LookInfo=What will be installed
#ifdef ContraDir
ru.LookInfo1=Zero Hour в 64 битах и мод Contra 009
en.LookInfo1=64-bit Zero Hour and the mod Contra 009
#else
ru.LookInfo1=Zero Hour в 64 битах
en.LookInfo1=64-bit Zero Hour
#endif
ru.LookInfo1b=Ставится поверх вашей купленной игры.
en.LookInfo1b=It is added to the game you bought.
ru.LookInfo2=Старая игра останется
en.LookInfo2=The old game stays
ru.LookInfo2b=Если удалить эту версию, всё вернётся как было.
en.LookInfo2b=Remove this version and everything is as it was before.
ru.LookInfo3=Сохранения и повторы не изменятся
en.LookInfo3=Saves and replays are not changed
ru.LookInfo3b=При первой установке игра получит разрешение вашего экрана.
en.LookInfo3b=On the first install the game gets the resolution of your screen.
ru.LookMore=Авторы, лицензии, предупреждение Windows
en.LookMore=Authors, licences, Windows warning
ru.LookLess=Назад к короткому описанию
en.LookLess=Back to the short text
ru.LookOld=Старый патч
en.LookOld=Old patch
ru.LookOldText=На компьютере есть старый 32-битный NMTEG Patch. Новая версия его заменяет, файлы игры при этом не пострадают.
en.LookOldText=The old 32-bit NMTEG Patch is on this computer. The new version replaces it; the game files are not touched.
ru.LookOldTick=Удалить старый патч (советуем)
en.LookOldTick=Remove the old patch (recommended)
ru.LookPick=Куда установить?
en.LookPick=Where to install?
ru.LookPickText=Найдено несколько копий Zero Hour. Выберите одну.
en.LookPickText=Several copies of Zero Hour were found. Choose one.
ru.LookDir=Папка игры
en.LookDir=Game folder
ru.LookDirText=Укажите папку, где установлена Zero Hour.
en.LookDirText=Choose the folder where Zero Hour is installed.
ru.LookDirText2=На рабочем столе появится ярлык «Generals NMTEG».
en.LookDirText2=A shortcut "Generals NMTEG" appears on the desktop.
ru.LookBrowse=Выбрать папку
en.LookBrowse=Choose a folder
ru.LookKeys=Управление камерой
en.LookKeys=Camera keys
ru.LookKeysTick=Двигать камеру клавишами W, A, S, D
en.LookKeysTick=Move the camera with W, A, S, D
ru.LookKeysText=Стрелки тоже работают. Приказы на этих буквах тогда нажимаются с Alt: например, «стоп» = Alt+S. Это можно поменять потом в настройках игры.
en.LookKeysText=The arrow keys work too. Orders on these letters then need Alt: for example, stop = Alt+S. You can change this later in the game settings.
ru.LookLang=Язык игры
en.LookLang=Game language
ru.LookLangTexts=Тексты
en.LookLangTexts=Texts
ru.LookLangVoices=Озвучка
en.LookLangVoices=Voices
ru.LookLangNote=В списке только та озвучка, которая уже есть в вашей игре. Тексты и озвучку можно поменять потом в настройках игры.
en.LookLangNote=The list shows only the voices that are already in your game. You can change the texts and the voices later in the game settings.
ru.LookLangReady=Тексты: %1. Озвучка: %2
en.LookLangReady=Texts: %1. Voices: %2
ru.LookLangReadyTexts=Тексты: %1
en.LookLangReadyTexts=Texts: %1
ru.LookReady=Всё готово
en.LookReady=Ready to install
ru.LookReadyText=Нажмите «Установить». Игра должна быть закрыта.
en.LookReadyText=Press "Install". The game must be closed.
ru.LookReadyDir=Папка игры
en.LookReadyDir=Game folder
ru.LookReadyKeys=Камера
en.LookReadyKeys=Camera
ru.LookReadyKeysOn=W, A, S, D и стрелки
en.LookReadyKeysOn=W, A, S, D and the arrow keys
ru.LookReadyKeysOff=стрелки
en.LookReadyKeysOff=arrow keys
ru.LookCopy=Идёт установка
en.LookCopy=Installing
ru.LookCopyText=Не закрывайте это окно и не запускайте игру.
en.LookCopyText=Do not close this window and do not start the game.
ru.LookDone=Готово!
en.LookDone=Done!
ru.LookDoneText=Игра установлена. Запускайте её ярлыком «Generals NMTEG».
en.LookDoneText=The game is installed. Start it with the shortcut "Generals NMTEG".
ru.LookOn=включено
en.LookOn=on
ru.LookOff=выключено
en.LookOff=off

[Code]
const
  LookBack = '#0a1119';
  LookBar = '#0e1822';
  LookYellow = '#ffb52e';
  LookWhite = '#dfe7ee';
  LookGrey = '#a9b8c6';

type
  TLookPoint = record X, Y: Integer; end;
  TLookRect = record Left, Top, Right, Bottom: Integer; end;

var
  LookWide, LookFontHeight: Integer;
  LookKeyboard, LookAsking, LookEnding: Boolean;
  LookAskForm: TSetupForm;
  LookFocusAtStart, LookTimer: Longword;
  { the buttons of the message window: painted, real, what is painted }
  LookAskPainted: array of TBitmapButton;
  LookAskReal: array of TNewButton;
  LookAskState: array of String;

function LookSetTimer(Wnd, Id, Elapse, Proc: Longword): Longword;
external 'SetTimer@user32.dll stdcall';
function LookKillTimer(Wnd, Id: Longword): Boolean;
external 'KillTimer@user32.dll stdcall';
function LookGetCursorPos(var P: TLookPoint): Boolean;
external 'GetCursorPos@user32.dll stdcall';
function LookGetWindowRect(Wnd: Longword; var R: TLookRect): Boolean;
external 'GetWindowRect@user32.dll stdcall';
function LookWindowsBox(Wnd: Longword; Text, Title: String; Kind: Longword): Integer;
external 'MessageBoxW@user32.dll stdcall';
function LookFocus: Longword;
external 'GetFocus@user32.dll stdcall';
function LookActiveWindow: Longword;
external 'GetActiveWindow@user32.dll stdcall';
function LookForeground: Longword;
external 'GetForegroundWindow@user32.dll stdcall';
function LookDwm(Wnd, Attribute: Longword; var Value: Integer; Size: Longword): Longword;
external 'DwmSetWindowAttribute@dwmapi.dll stdcall delayload';

{ The places are given for a window of 596 x 432, as at 100 %; the backgrounds are made for the same places. }
function LS(const Value: Integer): Integer;
begin
  Result := MulDiv(Value, LookWide, 596);
end;

{ The first call comes from a message before the wizard is there. }
procedure LookMeasure(Form: TSetupForm);
begin
  if LookWide = 0 then
    LookWide := MulDiv(ScaleX(4970), 12, 100);
  LookFontHeight := Form.Font.Height;
end;

procedure LookFont(Font: TFont; const Points10: Integer; const Color: String; const Strong: Boolean);
begin
  if Strong then
    Font.Name := 'Segoe UI Semibold'
  else
    Font.Name := 'Segoe UI';
  Font.Height := MulDiv(LookFontHeight, Points10, 90);
  Font.Color := StrToColor(Color);
end;

function LookText(Parent: TWinControl; const X, Y, Width, Points10: Integer; const Color: String; const Strong: Boolean; const Caption: String): TNewStaticText;
begin
  Result := TNewStaticText.Create(Parent);
  Result.Parent := Parent;
  Result.AutoSize := False;
  Result.WordWrap := True;
  Result.ShowAccelChar := False;
  Result.StyleElements := Result.StyleElements - [seFont];
  LookFont(Result.Font, Points10, Color, Strong);
  Result.SetBounds(X, Y, Width, LS(20));
  Result.Caption := Caption;
  Result.AdjustHeight;
end;

{ a field or a long text on our dark blue instead of the grey of the style }
procedure LookField(Edit: TWinControl; Font: TFont);
begin
  Edit.StyleElements := Edit.StyleElements - [seClient];
  Font.Color := StrToColor(LookWhite);
end;

function LookBelow(Control: TControl): Integer;
begin
  Result := Control.Top + Control.Height;
end;

{ ---- painting ---- }
function LookStrip(Parent: TWinControl; const X, Y, W, H: Integer; const Color: String): TBitmapImage;
begin
  Result := TBitmapImage.Create(Parent);
  Result.Parent := Parent;
  Result.SetBounds(X, Y, W, H);
  Result.Stretch := True;
  Result.Bitmap.Width := 1;
  Result.Bitmap.Height := 1;
  Result.Bitmap.Canvas.Pixels[0, 0] := StrToColor(Color);
end;

procedure LookFill(Canvas: TCanvas; const X, Y, W, H: Integer; const Color: Integer);
var
  I: Integer;
begin
  Canvas.Pen.Color := Color;
  Canvas.Pen.Width := 1;
  if W < H then
    for I := X to X + W - 1 do
    begin
      Canvas.MoveTo(I, Y);
      Canvas.LineTo(I, Y + H);
    end
  else
    for I := Y to Y + H - 1 do
    begin
      Canvas.MoveTo(X, I);
      Canvas.LineTo(X + W, I);
    end;
end;

procedure LookFrame(Canvas: TCanvas; const X, Y, W, H, Thick: Integer; const Color: Integer);
begin
  LookFill(Canvas, X, Y, W, Thick, Color);
  LookFill(Canvas, X, Y + H - Thick, W, Thick, Color);
  LookFill(Canvas, X, Y, Thick, H, Color);
  LookFill(Canvas, X + W - Thick, Y, Thick, H, Color);
end;

function LookMix(const A, B: Integer; const PartB: Integer): Integer;
begin
  Result := ((A and $FF) * (100 - PartB) + (B and $FF) * PartB) div 100
    + (((A shr 8) and $FF) * (100 - PartB) + ((B shr 8) and $FF) * PartB) div 100 * $100
    + (((A shr 16) and $FF) * (100 - PartB) + ((B shr 16) and $FF) * PartB) div 100 * $10000;
end;

{ A disc with smooth edges in the middle of a square of the size S. }
procedure LookDisc(Canvas: TCanvas; const Left, Top, S, Size: Integer; const Color, Around: Integer);
var
  X, Y: Integer;
  D: Extended;
begin
  for Y := 0 to S - 1 do
    for X := 0 to S - 1 do
    begin
      D := Size / 2 + 0.5 - Sqrt((X + 0.5 - S / 2) * (X + 0.5 - S / 2) + (Y + 0.5 - S / 2) * (Y + 0.5 - S / 2));
      if D >= 1 then
        Canvas.Pixels[Left + X, Top + Y] := Color
      else if D > 0 then
        Canvas.Pixels[Left + X, Top + Y] := LookMix(Around, Color, Round(D * 100));
    end;
end;

procedure LookCanvas(Button: TBitmapButton; const Back: Integer);
begin
  Button.Bitmap.Width := Button.Width;
  Button.Bitmap.Height := Button.Height;
  LookFill(Button.Bitmap.Canvas, 0, 0, Button.Width, Button.Height, Back);
end;

{ One of the two big buttons. State: 0 normal, 1 mouse over it, 2 it has the keyboard, 3 both }
procedure LookPaintButton(Button: TBitmapButton; const Yellow, Arrow: Boolean; const Text: String; const State: Integer);
var
  Canvas: TCanvas;
  Face, Ink, Back, W, H, C, I, T: Integer;
begin
  Back := StrToColor(LookBar);
  if Yellow then
  begin
    Face := StrToColor(LookYellow);
    Ink := StrToColor(LookBack);
  end
  else
  begin
    Face := StrToColor('#1a2733');
    Ink := StrToColor(LookWhite);
  end;
  if (State = 1) or (State = 3) then
    Face := LookMix(Face, clWhite, 22 - 12 * Ord(not Yellow));
  LookCanvas(Button, Back);
  Canvas := Button.Bitmap.Canvas;
  W := Button.Width;
  H := Button.Height;
  LookFill(Canvas, 0, 0, W, H, Face);
  T := LS(1);
  if Yellow then
  begin
    { two corners are cut at 45 degrees; the pixels on the cut are half covered }
    C := LS(9);
    for I := 0 to C - 1 do
    begin
      LookFill(Canvas, 0, I, C - 1 - I, 1, Back);
      Canvas.Pixels[C - 1 - I, I] := LookMix(Face, Back, 50);
      LookFill(Canvas, W - I, H - C + I, I, 1, Back);
      Canvas.Pixels[W - 1 - I, H - C + I] := LookMix(Face, Back, 50);
    end;
    if State >= 2 then
      LookFrame(Canvas, C, LS(4), W - 2 * C, H - 2 * LS(4), T, LookMix(Face, Ink, 55));
  end
  else if State >= 2 then
    LookFrame(Canvas, 0, 0, W, H, T, StrToColor(LookYellow))
  else
    LookFrame(Canvas, 0, 0, W, H, T, StrToColor('#3a5063'));
  LookFont(Canvas.Font, 110, LookWhite, Yellow);
  Canvas.Font.Color := Ink;
  Canvas.Brush.Color := Face;
  I := (W - Canvas.TextWidth(Text)) div 2;
  if Arrow then
    I := I - LS(8);
  Canvas.TextOut(I, (H - Canvas.TextHeight(Text)) div 2, Text);
  if Arrow then
  begin
    I := W - LS(38);
    T := H div 2;
    C := LS(5);
    LookFill(Canvas, I, T - LS(1) div 2, LS(16), LS(1) + LS(1) div 2, Ink);
    Canvas.Pen.Width := LS(1) + LS(1) div 2;
    Canvas.Pen.Color := Ink;
    Canvas.MoveTo(I + LS(16) - C, T - C);
    Canvas.LineTo(I + LS(16), T);
    Canvas.LineTo(I + LS(16) - C - 1, T + C + 1);
  end;
  Button.Caption := Text;
  Button.Invalidate;
end;

{ A tick (or, for a choice, a dot) with its text. The whole line can be clicked. }
procedure LookPaintTick(Button: TBitmapButton; const Dot, Checked: Boolean; const Text: String);
var
  Canvas: TCanvas;
  Y, S, T, I, Tall: Integer;
  Mark: String;
begin
  LookCanvas(Button, StrToColor(LookBack));
  Canvas := Button.Bitmap.Canvas;
  S := LS(18);
  T := LS(1);
  Y := (Button.Height - S) div 2;
  I := LS(4);
  if Dot then
  begin
    if Checked then
    begin
      LookDisc(Canvas, I, Y, S, S, StrToColor(LookYellow), StrToColor(LookBack));
      LookDisc(Canvas, I, Y, S, S * 38 div 100, StrToColor(LookBack), StrToColor(LookYellow));
    end
    else
    begin
      LookDisc(Canvas, I, Y, S, S, StrToColor('#5a7186'), StrToColor(LookBack));
      LookDisc(Canvas, I, Y, S, S - 2 * T, StrToColor('#16222d'), StrToColor('#5a7186'));
    end;
  end
  else if Checked then
  begin
    LookFill(Canvas, I, Y, S, S, StrToColor(LookYellow));
    { the tick as a letter, so that its edges are smooth }
    Canvas.Font.Name := 'Segoe UI Symbol';
    Canvas.Font.Height := -(S * 85 div 100);
    Canvas.Font.Color := StrToColor(LookBack);
    Canvas.Brush.Style := bsClear;
    Mark := #$2714;
    Tall := Canvas.TextHeight(Mark);
    Canvas.TextOut(I + (S - Canvas.TextWidth(Mark)) div 2, Y + (S - Tall) div 2, Mark);
    Canvas.Brush.Style := bsSolid;
  end
  else
  begin
    LookFill(Canvas, I, Y, S, S, StrToColor('#16222d'));
    LookFrame(Canvas, I, Y, S, S, T, StrToColor('#5a7186'));
  end;
  LookFont(Canvas.Font, 110, LookWhite, False);
  Canvas.Brush.Color := StrToColor(LookBack);
  Canvas.TextOut(I + S + LS(10), (Button.Height - Canvas.TextHeight(Text)) div 2, Text);
  if Checked then
    Button.Caption := Text + ', ' + CustomMessage('LookOn')
  else
    Button.Caption := Text + ', ' + CustomMessage('LookOff');
  Button.Invalidate;
end;

function LookButton(Parent: TWinControl; const X, Y, W, H: Integer; const Click: TNotifyEvent): TBitmapButton;
begin
  Result := TBitmapButton.Create(Parent);
  Result.Parent := Parent;
  Result.SetBounds(X, Y, W, H);
  Result.Cursor := crHandPoint;
  Result.OnClick := Click;
end;

{ ---- the buttons: the real one below does the work ---- }
function LookPlain(Caption: String): String;
begin
  StringChangeEx(Caption, '&', '', True);
  StringChangeEx(Caption, ' >', '', True);
  StringChangeEx(Caption, '< ', '', True);
  Result := Caption;
end;

function LookOver(Control: TWinControl): Boolean;
var
  P: TLookPoint;
  R: TLookRect;
begin
  Result := (LookForeground <> 0) and (LookForeground = LookActiveWindow) and LookGetCursorPos(P) and LookGetWindowRect(Control.Handle, R) and
    (P.X >= R.Left) and (P.X < R.Right) and (P.Y >= R.Top) and (P.Y < R.Bottom);
end;

{ Copies text and state of a real button to the painted one; paints only what has changed. }
procedure LookSyncOne(Painted: TBitmapButton; Real: TNewButton; const Yellow, Arrow: Boolean; Text: String; var State: String);
var
  Look: Integer;
  Now: String;
begin
  Painted.Visible := Real.Visible;
  Painted.Enabled := Real.Enabled;
  if not Real.Visible then
    exit;
  if Text = '' then
    Text := LookPlain(Real.Caption);
  Look := Ord(Real.Enabled and LookOver(Painted)) + 2 * Ord(LookKeyboard and Real.Focused);
  Now := Text + IntToStr(Look);
  if Now <> State then
    LookPaintButton(Painted, Yellow, Arrow, Text, Look);
  State := Now;
end;

{ As in Windows, the frame of the button that has the keyboard shows only after the player has gone there with Tab. }
procedure LookWatchFocus(const Buttons: array of TNewButton);
var
  I: Integer;
begin
  if LookKeyboard then
    exit;
  if LookFocusAtStart = 0 then
    LookFocusAtStart := LookFocus
  else if LookFocus <> LookFocusAtStart then
    for I := 0 to GetArrayLength(Buttons) - 1 do
      if Buttons[I].Focused then
        LookKeyboard := True;
end;

{ The title bar in the colour of the window; only Windows 11 can do that. }
procedure LookTitleBar(Form: TSetupForm);
var
  Color: Integer;
begin
  if (GetWindowsVersion and $FFFF) < 22000 then
    exit;
  Color := StrToColor(LookBack);
  try
    LookDwm(Form.Handle, 35, Color, 4);
    LookDwm(Form.Handle, 34, Color, 4);
  except
    Log('Title bar: ' + GetExceptionMessage);
  end;
end;

{ ---- the message window ---- }
procedure LookAskClick(Sender: TObject);
var
  I: Integer;
begin
  for I := 0 to GetArrayLength(LookAskPainted) - 1 do
    if Sender = LookAskPainted[I] then
      PostMessage(LookAskReal[I].Handle, $F5, 0, 0);   { BM_CLICK }
end;

procedure LookAskSync;
var
  I: Integer;
begin
  { the window is made anew when it is shown }
  if LookAskForm.Showing and (LookAskForm.Tag = 0) then
  begin
    LookAskForm.Tag := 1;
    LookTitleBar(LookAskForm);
  end;
  if LookAskForm.Showing then
    LookWatchFocus(LookAskReal);
  for I := 0 to GetArrayLength(LookAskReal) - 1 do
    LookSyncOne(LookAskPainted[I], LookAskReal[I], LookAskReal[I].Default, False, '', LookAskState[I]);
end;

procedure LookTick(Wnd, Msg, Id, Time: Longword); forward;

function LookAsk(const Text: String; const Typ: TMsgBoxType; const Buttons: Integer): Integer;
var
  Form: TSetupForm;
  Label1: TNewStaticText;
  Mark: TBitmapImage;
  Names: TArrayOfString;
  Codes: TArrayOfInteger;
  I, Count, First, Height, Width, X: Integer;
  OldFocus, OwnTimer: Longword;
  Sign: String;
begin
  Form := CreateCustomForm(ScaleX(300), ScaleY(100), True, True);
  try
    LookMeasure(Form);
    LookAskForm := Form;
    Form.Caption := 'Generals NMTEG';
    Width := LS(470);
    Form.ClientWidth := Width;
    LookStrip(Form, 0, 0, Width, LS(3), LookYellow);
    Mark := LookStrip(Form, LS(24), LS(26), LS(34), LS(34), LookBack);
    Mark.Bitmap.Width := Mark.Width;
    Mark.Bitmap.Height := Mark.Height;
    LookFill(Mark.Bitmap.Canvas, 0, 0, Mark.Width, Mark.Height, StrToColor(LookBack));
    LookDisc(Mark.Bitmap.Canvas, 0, 0, Mark.Width, Mark.Width, StrToColor(LookYellow), StrToColor(LookBack));
    if Typ = mbConfirmation then
      Sign := '?'
    else if Typ = mbInformation then
      Sign := 'i'
    else
      Sign := '!';
    LookFont(Mark.Bitmap.Canvas.Font, 160, LookBack, True);
    Mark.Bitmap.Canvas.Brush.Style := bsClear;
    Mark.Bitmap.Canvas.TextOut((Mark.Width - Mark.Bitmap.Canvas.TextWidth(Sign)) div 2, (Mark.Height - Mark.Bitmap.Canvas.TextHeight(Sign)) div 2, Sign);
    Label1 := LookText(Form, LS(76), LS(24), Width - LS(100), 105, LookWhite, False, Text);
    Height := Label1.Top + Label1.Height;
    if Height < Mark.Top + Mark.Height then
      Height := Mark.Top + Mark.Height;
    Height := Height + LS(24);
    LookStrip(Form, 0, Height, Width, LS(66), LookBar);
    LookStrip(Form, 0, Height, Width, LS(1), '#1d2c3a');
    Form.ClientHeight := Height + LS(66);

    case Buttons and $F of
      MB_OKCANCEL:
        begin
          Names := [SetupMessage(msgButtonOK), SetupMessage(msgButtonCancel)];
          Codes := [IDOK, IDCANCEL];
        end;
      MB_YESNO:
        begin
          Names := [SetupMessage(msgButtonYes), SetupMessage(msgButtonNo)];
          Codes := [IDYES, IDNO];
        end;
      MB_YESNOCANCEL:
        begin
          Names := [SetupMessage(msgButtonYes), SetupMessage(msgButtonNo), SetupMessage(msgButtonCancel)];
          Codes := [IDYES, IDNO, IDCANCEL];
        end;
    else
      begin
        Names := [SetupMessage(msgButtonOK)];
        Codes := [IDOK];
      end;
    end;
    Count := GetArrayLength(Names);
    First := Ord(Buttons and $F00 = MB_DEFBUTTON2);
    SetArrayLength(LookAskReal, Count);
    SetArrayLength(LookAskPainted, Count);
    SetArrayLength(LookAskState, Count);
    X := Width - LS(24) - Count * LS(112) - (Count - 1) * LS(10);
    for I := 0 to Count - 1 do
    begin
      LookAskReal[I] := TNewButton.Create(Form);
      LookAskReal[I].Parent := Form;
      LookAskReal[I].Caption := Names[I];
      LookAskReal[I].ModalResult := Codes[I];
      LookAskReal[I].Default := I = First;
      { Escape and the X: as in the message boxes of Windows not for a plain Yes or No }
      LookAskReal[I].Cancel := (Codes[I] = IDCANCEL) or (Count = 1);
      LookAskReal[I].SetBounds(X, Height + LS(16), LS(112), LS(34));
      LookAskPainted[I] := LookButton(Form, X, Height + LS(16), LS(112), LS(34), @LookAskClick);
      LookAskPainted[I].TabStop := False;
      LookAskPainted[I].BringToFront;
      LookAskState[I] := '';
      X := X + LS(122);
    end;
    Form.ActiveControl := LookAskReal[First];
    Form.Position := poScreenCenter;
    OldFocus := LookFocusAtStart;
    LookFocusAtStart := 0;
    LookAsking := True;
    OwnTimer := 0;
    if LookTimer = 0 then
      OwnTimer := LookSetTimer(0, 0, 60, CreateCallback(@LookTick));
    LookAskSync;
    try
      repeat
        Result := Form.ShowModal;
        { the X of the window says "cancel"; where there is no such button the question stays }
        if (Result = IDCANCEL) and (Buttons and $F = MB_OK) then
          Result := IDOK;
      until (Result <> IDCANCEL) or (Buttons and $F = MB_OKCANCEL) or (Buttons and $F = MB_YESNOCANCEL);
    finally
      if OwnTimer <> 0 then
        LookKillTimer(0, OwnTimer);
      LookAsking := False;
      LookFocusAtStart := OldFocus;
      SetArrayLength(LookAskReal, 0);
      SetArrayLength(LookAskPainted, 0);
    end;
  finally
    Form.Free;
  end;
end;

{ The same as MsgBox and SuppressibleMsgBox of Inno Setup, in our look. Theirs are used where ours cannot be. }
function LookMsgBox(const Text: String; const Typ: TMsgBoxType; const Buttons: Integer): Integer;
begin
  { After "Exit" the setup is on its way out: a window of its own closes at once then, and so does the dark one of Inno Setup.
    Only the plain box of Windows stays until the player has read it. }
  if LookEnding then
  begin
    Log('Message: ' + Text);
    Result := LookWindowsBox(WizardForm.Handle, Text, 'Generals NMTEG', $10 or Buttons);   { MB_ICONERROR }
    exit;
  end;
  if IsDarkInstallMode and not IsUninstaller and not LookAsking then
  try
    Result := LookAsk(Text, Typ, Buttons);
    Log('Message: ' + Text + ' -> ' + IntToStr(Result));
    exit;
  except
    Log('Message window: ' + GetExceptionMessage);
  end;
  Result := MsgBox(Text, Typ, Buttons);
end;

function LookSuppressibleMsgBox(const Text: String; const Typ: TMsgBoxType; const Buttons, Default: Integer): Integer;
begin
  if IsUninstaller or (Pos('/suppressmsgboxes', Lowercase(GetCmdTail)) > 0) then
    Result := SuppressibleMsgBox(Text, Typ, Buttons, Default)
  else
    Result := LookMsgBox(Text, Typ, Buttons);
end;

{ The small window "Checking the game files"; its size before it is shown, so that it comes up in the middle }
procedure LookWaitSize(Form: TSetupForm);
begin
  if not IsDarkInstallMode then
    exit;
  LookMeasure(Form);
  Form.ClientWidth := LS(420);
  Form.ClientHeight := LS(66);
end;

procedure LookWait(Form: TSetupForm; Text: TNewStaticText);
begin
  if not IsDarkInstallMode then
    exit;
  LookMeasure(Form);
  LookTitleBar(Form);
  LookStrip(Form, 0, 0, Form.ClientWidth, LS(3), LookYellow);
  Text.StyleElements := Text.StyleElements - [seFont];
  LookFont(Text.Font, 100, LookWhite, False);
  Text.Top := (Form.ClientHeight - Text.Height + LS(3)) div 2;
end;

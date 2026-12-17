# S60 keypad on Siemens phones

## Scope and status

The donor is Nokia E50 RM-170 v07.36 with S60 3rd Edition. The target is a
Siemens keypad with two soft keys, Call, End, a five-way navigation pad and
the number pad. BenQ-Siemens E71 and Nokia E71 are different phones.

The [EL71 layout](README.md#el71-keys-in-s60) works today. The compact
layout below is a design proposal. Only the key table lookup has been
exercised in isolation on donor code. No new bindings are enabled.

## Proposed compact layout

| Key | Tap | Hold |
| --- | --- | --- |
| Left soft key | Contacts on standby, otherwise the displayed command | Preserve the current command |
| Centre | Main menu on basic standby, OK or select elsewhere | Preserve the current behaviour |
| Right soft key | Camera on standby, Back or Cancel in navigation, delete in an active editor | Clear the editable field when deletion is active |
| Call | Preserve the native call or application action | Open the task list where the key is available |
| End | Preserve the native end or exit action | Open the power menu where the key is available |
| Directions, digits, star, hash and volume | Preserve the native action | Preserve the native action |

The standby shortcuts are proposed defaults. Preserve user assignments.
The table assumes an idle screen with no number entered, popup, keyguard
or active call. Call handling takes priority. A hold must not also trigger
the tap action. The original EL71 bindings remain useful on boards with
extra keys.

### Native E50 behaviour to preserve

| Context | Call | End |
| --- | --- | --- |
| Standby | Show recently dialled numbers | Return to standby if needed |
| Number entry | Dial | Cancel dialling or leave number entry |
| Contacts | Call the selected contact | Exit to standby |
| Incoming call | Answer | Reject |
| Active call | Answer a waiting call and hold the first | End the active call |
| Other applications | Application-specific, for example message reading | Can close an application |
| Data connection | Context-dependent | Holding End can disconnect GPRS or a data call |

Menu opens the application menu. Holding Menu opens the task list. End
can close the foreground application, so it cannot substitute for switching
tasks. Long End already has a data connection action. The compact mapping
must resolve that conflict and check for other captured long presses before
enabling either hold. No network implementation is required for this study.

E50 guide, physical controls, standby, application switching, calls and
standby settings, pages 11, 14–15, 21 and 68.
<https://altehandys.de/downloads/man-no-e50.pdf>

## Current hardware and software paths

[board_keypad.cpp](baseport/siemens/specific/board_keypad.cpp) maps the
matrix to Symbian scan codes. Keep editor state and application policy out
of the keypad driver.

| EL71 key | Host | Scan code | S60 action |
| --- | --- | --- | --- |
| Centre | Keypad Enter | EStdKeyDevice3 (A7) | Select |
| Left / right | F1 / F2 | EStdKeyDevice0 / EStdKeyDevice1 (A4 / A5) | Displayed commands |
| Call / End | F3 / F4 | EStdKeyYes / EStdKeyNo | Native actions |
| Browser | F9 | EStdKeyApplication0 (B4) | Menu and task list |
| Music | F5 | EStdKeyDevice2 | Power menu |
| Play/Pause | F6 | EStdKeyBackspace (01) | Clear |

On EL71 standby, entering 123 and tapping F6 leaves 12. F2 cancels the
entry. [TextShell](baseport/siemens/rom/textshell.oby) uses Simba's
[keymap.cpp](baseport/siemens/specific/keymap.cpp), where F2 also deletes
one character. The RM-170 build selects the S60 variant of
the same table, preserving Back and Select and translating the numeric
keypad asterisk to the character expected by the unlock prompt.
Globally changing F2 would also remove the original Back and Cancel actions.

The BenQ-Siemens E71 has no dedicated PTT or camera key. Its front shows
two soft keys and Call/End around the navigation pad. The side has a volume
rocker. The sibling emulator's bsp/lib/data/board/siemens-e71.toml lists
MUSIC [1,6] and PLAY_PAUSE [2,6]. The firmware table for HWID 0x2D also
contains the common media positions. Neither proves there are physical
switches at those positions. Keep the hardware question open pending a
matrix check. The compact layout should work without them.

- E71 review and photo — <https://mobile-review.com/review/benq-siemens-e71.shtml>
- Front view — <https://mobile-review.com/review/image/benq-siemens/e71/pic01.jpg>

## EL71 slider

The original E50 ekdata.dll omits scan codes 0x85 and 0x9A–0x9B.
The S60 table translates slider open and close to EKeyDeviceA and
EKeyDeviceB. RM-170 AknCapServer captures them at F8DD087A and publishes
KUikFlipStatus at F8DD099A. Its initial value is zero even on an open phone.

The keyboard HAL returns a movement counter whose low bit gives the
position. The slider service checks that position against KUikFlipStatus.
An open-close-open sequence can yield a single notification, but its
counter still differs from the last successful update. A transient
notifier failure schedules up to three retries at 100 ms intervals.
A new movement supersedes a pending retry. The service
runs without WriteDeviceData or TrustedUI. TextShell retains its native
EKeySliderUp and EKeySliderDown codes.

The EL71 manual describes ProSlide lock under Security. Opening always
releases keypad lock. Simba currently enables locking on close without
exposing a setting for it.
<https://manuzoid.com/manuals/vxYG6-BENQ-SIEMENS%20EL71%20User%20manual>

## Main menu and task switching

Basic standby exposes a separate Selection key shortcut when Active standby
is off. Active standby uses the joystick for navigation. The donor ROM
contains sys/bin/menu.exe with UID 0x101F4CD2 and sys/bin/idle.exe with
UID 0x101FD64C. Check whether the built-in shortcut picker or the corresponding
Central Repository setting accepts the menu UID. Neither the setting ID
nor a successful launch through this shortcut has been established.
A global centre-to-Menu mapping would break selection in other views.

In RM-170 AknCapServer, F8DD0850 passes B4 to the window server capture
call. F8DD0C38 compares the scan code against B4. F8DD0BB8 handles down
and up separately. The CPeriodic::Start call at F8DD0BF2 uses 0x927C0
microseconds (600 ms) as the initial delay. A synthetic Menu tap alone
cannot be assumed to open the task list. Check the actual down/up sequence
and avoid adding a second hold delay.

## Context-sensitive Clear

| State | Right soft key |
| --- | --- |
| Empty editor, including PIN | Original Back or Cancel |
| Editable text or masked digits with a deletion available | Delete |
| Last character removed, editor dismissed or focus changed | Restore the previous command and label |
| Read-only view or unrelated command | Leave unchanged |

Use the same state transition for the displayed label and the action.
Send the normal deletion operation through the input path so selection,
cursor position, inline composition and predictive input remain consistent.
After deleting the last character, consume any remaining repeats from that
press. Never let the same press execute the restored Cancel command.
Check whether holding the key can clear the field safely, especially with
a selection or the cursor in the middle. Do not copy or log PIN contents.

The later Symbian Classic UI source provides a precedent in
CAknSearchField::UpdatePopupCBAL and RestorePopupCBA. They use
CEikButtonGroupContainer::Current, AddCommandToStackL, DrawNow and
UpdateCommandObserverL, then restore the observer and command stack on
the same container. CEikCba handles EKeyCBA2 through the current command.
A static key table alone cannot inspect text or change the label.

An input-method integration could use MCoeFepAwareTextEditor for document
length and selection. Verify that E50 supports the required APIs and that
the original Nokia FEP and T9 can remain in control. A separate extension
point has not been confirmed. Test the dialler and PIN dialog independently
because they can own their input handling.

Source comparison at Classic UI revision dcea899, later than the E50 donor.

- <https://github.com/SymbianSource/oss.FCL.sf.mw.classicui/blob/dcea899/uifw/AvKon/src/aknsfld.cpp#L921>
- <https://github.com/SymbianSource/oss.FCL.sf.mw.classicui/blob/dcea899/uifw/EikStd/coctlsrc/eikcba.cpp#L3321>
- <https://github.com/SymbianSource/oss.FCL.sf.mw.classicui/blob/dcea899/uifw/AvKon/animdllsrc/AknKeyEventMap.cpp>

## Alternative key map experiment

RM-170 includes Z:\resource\AknKeyEventMap.rsc and sys/bin/aknanimdll.dll.
Resource 0x01FE0002 contains version FF00 (bytes 00 FF). The reader at
F8FB4398 expects FF01 at F8FB4404. The stock resource therefore leaves
the map disabled. S60_HWSTATE_KEYCODE in wsini.ini concerns hardware
layout states. It does not configure editor commands.

An isolated Unicorn probe executed F8FB426C to populate a single-key
mapping and F8FB47C4 to look it up, substituting the array accessor at
F8FB5724. Mode 0 and the fallback from mode 1 produced the same results.
The probe set the hold state directly.

| Input scan | Tap result | Hold result | Returned flags |
| --- | --- | --- | --- |
| A7 centre | A7 centre | B4 Menu scan | 0C |
| A5 right soft key | A5 right soft key | 0008 Backspace key code | 0E |

This alternative differs from the proposed standby and editor behaviour.
It demonstrates lookup only. Resource loading, event delivery, autorepeat,
timing and consumption by S60 applications remain unverified.

## Checks before enabling a compact layout

1. Compare basic and active standby with and without a virtual SIM. Verify
   centre in Menu, Contacts, a dialog and the application switcher.
2. Check both the label and action for empty and populated fields, selected
   text, T9, number entry and PIN. Check Back after release and after a view change.
3. Check taps and holds for Call and End. Verify no accidental dial, exit,
   disconnect or shutdown. Preserve emergency input and keyguard behaviour.
4. Repeat the EL71 F1–F6 and F9 checks and keep TextShell independent.

## Series 60 survey

The [model index](#model-index) follows the 161 rows of
<https://lpcwiki.miraheze.org/wiki/Series_60>. It includes regional variants,
cancelled devices, concepts and touch models. UIQ and MOAP(S) are outside
this list. No verified numeric-keypad model running the full classic S60
interface was found without both Menu and Clear or equivalent controls.
A photograph alone cannot establish what a key does.

| Example | Finding | Reference |
| --- | --- | --- |
| Nokia 5500 Sport | Menu and C sit below the call keys. The guide labels them 10 and 11. | <https://nds1.webapps.microsoft.com/phones/files/guides/Nokia_5500_Sport_UG_en.pdf#page=15> |
| Nokia N91 | Menu is on the right side. | <https://www.cellphonesguide.net/manuals/133_n91.pdf#page=14> |
| Nokia E52 | Home and Backspace cover menu and deletion functions. | <https://nokia-e52.helpdoc.net/en/nokia-e52-user-guide/new-from-nokia-eseries/one-touch-keys-2/home-key/> |
| Nokia E71 | Home and a QWERTY Backspace key. | <https://nds1.webapps.microsoft.com/files/support/nam/phones/guides/Nokia_E71_UG_en-US.pdf#page=12> |
| Samsung L870 | C is above digit 2 under the slider. | See row 123. |
| LG KT610 | The outer screen exposes six basic functions. The inner keyboard includes Menu and Clear. | <https://gscs-b2c.lge.com/downloadFile?fileId=KROWM000298042.pdf#page=15> and <https://gsm2indonesia.wordpress.com/2011/02/04/lg-kt610-2/> |
| Nokia 5800 | Touch input provides Backspace. A physical Menu key remains. | <https://www.manualzz.com/doc/54757404/nokia-5800-owner-manual> |

## Model index

114 entries have individual images. 43 use an image shared with another
model and four lack a confirmed image. Shared images are references only.
The links below point to the original images, which may change over time.

| No. | Model | Image coverage | Source |
| --- | --- | --- | --- |
| 1 | Nokia 3600 | Shared with Nokia 3650 | <https://static.wikitide.net/lpcwikiwiki/thumb/d/dc/Nokia_3650_front.jpg/250px-Nokia_3650_front.jpg> |
| 2 | Nokia 3620 | Individual | <https://static-data2.manualslib.com/product-images/12/1121/112019/raw.jpg> |
| 3 | Nokia 3650 | Individual | <https://static.wikitide.net/lpcwikiwiki/thumb/d/dc/Nokia_3650_front.jpg/250px-Nokia_3650_front.jpg> |
| 4 | Nokia 3660 | Individual | <https://p.turbosquid.com/ts-thumb/u1/9MGIce/XnpGa6fz/turntablefile_360/jpg/1412350863/1920x1080/turn_fit_q99/54e49aae72b92aff5ee38f89aab33575f9c2194e/turntablefile_360-1.jpg> |
| 5 | Nokia 7650 | Individual | <https://static.wikitide.net/lpcwikiwiki/thumb/4/49/Nokia_7650_front.jpg/250px-Nokia_7650_front.jpg> |
| 6 | Nokia N-Gage | Individual | <https://thumb.wikimedia.org/wikipedia/commons/thumb/1/11/Nokia-NGage-LL.jpg/250px-Nokia-NGage-LL.jpg> |
| 7 | Nokia N-Gage QD | Individual | <https://img.websosanh.vn/v2/users/root_product/images/dien-thoai-nokia-n-gage-qd/5n3da1qadp3ym.jpg> |
| 8 | Sendo X | Individual | <https://files.gsmchoice.com/phones/sendo-x/sendo-x-01.jpg> |
| 9 | Sendo X2 | Individual | <https://static-mpm-optimized.s3.eu-west-2.amazonaws.com/191d7751-db23-4111-a8d3-51d7ad30ac86_large.png> |
| 10 | Siemens SX1 | Individual | <https://static.wikitide.net/lpcwikiwiki/thumb/b/b7/SX1front.jpg/250px-SX1front.jpg> |
| 11 | Samsung SGH-D700 | Individual | <https://files.gsmchoice.com/phones/samsung-sgh-d700/samsung-sgh-d700-01.jpg> |
| 12 | Samsung SGH-D710 | Individual | <https://allaboutsymbian.com/devices/images/d710/sgh-d710.jpg> |
| 13 | Nokia 6600 | Individual | <https://static.wikitide.net/lpcwikiwiki/thumb/2/21/Nokia_6600.jpg/250px-Nokia_6600.jpg> |
| 14 | Panasonic X700 | Individual | <https://i.ebayimg.com/images/g/wVQAAOSwXARlXPLT/s-l1200.jpg> |
| 15 | Panasonic X800 | Individual | <https://static-mpm-optimized.s3.eu-west-2.amazonaws.com/5ea978b6-9466-4604-aa67-fba2492122f3_large.png> |
| 16 | Samsung SGH-D720 | Individual | <https://m-cdn.phonearena.com/images/phones/5264-940/Samsung-SGH-D720.jpg?w=1> |
| 17 | Samsung SGH-D728 | Shared with Samsung SGH-D720 | <https://m-cdn.phonearena.com/images/phones/5264-940/Samsung-SGH-D720.jpg?w=1> |
| 18 | Samsung SGH-D730 | Individual | <https://www.ixbt.com/mobile/images/expo05/expo05-samsung-d730-1.jpg> |
| 19 | Samsung SGH-Z600 | Individual | <https://m-cdn.phonearena.com/images/phones/5744-940/Samsung-SGH-Z600.jpg> |
| 20 | Nokia 3230 | Individual | <https://static.wikitide.net/lpcwikiwiki/thumb/0/0d/Nokia_3230.jpg/250px-Nokia_3230.jpg> |
| 21 | Nokia 6260 | Individual | <https://static.wikitide.net/lpcwikiwiki/thumb/f/fa/6260_open.jpg/250px-6260_open.jpg> |
| 22 | Nokia 6620 | Individual | <https://thumb.wikimedia.org/wikipedia/commons/thumb/e/e7/Nokia-6620-1.jpg/250px-Nokia-6620-1.jpg> |
| 23 | Nokia 6670 | Individual | <https://fs.siteor.com/gsmonline/images/1_testy_telefonow/153_nokia_6670/img_2217.jpg> |
| 24 | Nokia 7610 | Individual | <https://static.wikitide.net/lpcwikiwiki/thumb/3/39/Nokia7610front.jpg/250px-Nokia7610front.jpg> |
| 25 | Nokia N-Gage IC | Shared with Nokia N-Gage | <https://thumb.wikimedia.org/wikipedia/commons/thumb/1/11/Nokia-NGage-LL.jpg/250px-Nokia-NGage-LL.jpg> |
| 26 | Lenovo P930 | Unconfirmed | — |
| 27 | FOMA NM850iG | Shared with Nokia 6630 | <https://static.wikitide.net/lpcwikiwiki/thumb/0/08/Nokia_6630_front.jpg/250px-Nokia_6630_front.jpg> |
| 28 | Nokia 6630 | Individual | <https://static.wikitide.net/lpcwikiwiki/thumb/0/08/Nokia_6630_front.jpg/250px-Nokia_6630_front.jpg> |
| 29 | Nokia 6638 | Shared with Nokia 6630 | <https://static.wikitide.net/lpcwikiwiki/thumb/0/08/Nokia_6630_front.jpg/250px-Nokia_6630_front.jpg> |
| 30 | Nokia 6680 | Individual | <https://static.wikitide.net/lpcwikiwiki/thumb/0/09/Nokia_6680_2.jpg/300px-Nokia_6680_2.jpg> |
| 31 | Nokia 6681 | Shared with Nokia 6680 | <https://static.wikitide.net/lpcwikiwiki/thumb/0/09/Nokia_6680_2.jpg/300px-Nokia_6680_2.jpg> |
| 32 | Nokia 6682 | Shared with Nokia 6680 | <https://static.wikitide.net/lpcwikiwiki/thumb/0/09/Nokia_6680_2.jpg/300px-Nokia_6680_2.jpg> |
| 33 | Vodafone 702NK | Shared with Nokia 6630 | <https://static.wikitide.net/lpcwikiwiki/thumb/0/08/Nokia_6630_front.jpg/250px-Nokia_6630_front.jpg> |
| 34 | Vodafone 702NK II | Shared with Nokia 6680 | <https://static.wikitide.net/lpcwikiwiki/thumb/0/09/Nokia_6680_2.jpg/300px-Nokia_6680_2.jpg> |
| 35 | Nokia N70 | Individual | <https://static.wikitide.net/lpcwikiwiki/thumb/d/d5/N70_front.jpg/250px-N70_front.jpg> |
| 36 | Nokia N72 | Individual | <https://static.wikitide.net/lpcwikiwiki/thumb/f/fe/N72front.jpg/280px-N72front.jpg> |
| 37 | Nokia N90 | Individual | <https://static.wikitide.net/lpcwikiwiki/thumb/8/8a/N90_open.jpg/250px-N90_open.jpg> |
| 38 | Nokia 3250 | Individual | <https://static.wikitide.net/lpcwikiwiki/thumb/9/97/N3250Outside.jpg/250px-N3250Outside.jpg> |
| 39 | Nokia 5500 Sport | Individual | <https://static.wikitide.net/lpcwikiwiki/thumb/f/fa/Nokia_5500_front_2.jpg/250px-Nokia_5500_front_2.jpg> |
| 40 | Nokia E50 | Individual | <https://thumb.wikimedia.org/wikipedia/commons/thumb/7/7c/Nokia_E50_-_Front.jpg/250px-Nokia_E50_-_Front.jpg> |
| 41 | Nokia E60 | Individual | <https://static.wikitide.net/lpcwikiwiki/thumb/2/21/E60front.jpg/250px-E60front.jpg> |
| 42 | Nokia E61 | Individual | <https://static.wikitide.net/lpcwikiwiki/thumb/8/89/E61_front.jpg/250px-E61_front.jpg> |
| 43 | Nokia E61i | Individual | <https://static.wikitide.net/lpcwikiwiki/thumb/d/dd/Nokia_E61i_front.jpg/250px-Nokia_E61i_front.jpg> |
| 44 | Nokia E62 | Individual | <https://thumb.wikimedia.org/wikipedia/commons/thumb/5/56/Nokia_E62_%283216225057%29.jpg/250px-Nokia_E62_%283216225057%29.jpg> |
| 45 | Nokia E65 | Individual | <https://static.wikitide.net/lpcwikiwiki/thumb/2/2e/E65_Internet_Limited_Edition_Open.jpg/256px-E65_Internet_Limited_Edition_Open.jpg> |
| 46 | Nokia E70 | Individual | <https://static.wikitide.net/lpcwikiwiki/thumb/d/db/Nokia_E70_front.jpg/250px-Nokia_E70_front.jpg> |
| 47 | Nokia E80 | Individual | <https://static.wikitide.net/lpcwikiwiki/thumb/4/4e/Nokia_E80_proto_front.jpg/250px-Nokia_E80_proto_front.jpg> |
| 48 | Nokia N71 | Individual | <https://files.gsmchoice.com/phones/nokia-n71/nokia-n71-01.jpg> |
| 49 | Nokia N73 | Individual | <https://static.wikitide.net/lpcwikiwiki/thumb/c/c1/Nokia_N73_.jpg/250px-Nokia_N73_.jpg> |
| 50 | Nokia N75 | Individual | <https://m-cdn.phonearena.com/images/articles/9420-image/Nokia-N75-2.webp> |
| 51 | Nokia N77 | Individual | <https://static.wikitide.net/lpcwikiwiki/thumb/7/79/IMG20260524113641.jpg/250px-IMG20260524113641.jpg> |
| 52 | Nokia N80 | Individual | <https://static.wikitide.net/lpcwikiwiki/thumb/b/b4/Nokia_N80_SliderOpen.jpg/300px-Nokia_N80_SliderOpen.jpg> |
| 53 | Nokia N91 | Individual | <https://static.wikitide.net/lpcwikiwiki/thumb/2/26/NN91OOutdoors.jpg/250px-NN91OOutdoors.jpg> |
| 54 | Nokia N91 8GB | Shared with Nokia N91 | <https://static.wikitide.net/lpcwikiwiki/thumb/2/26/NN91OOutdoors.jpg/250px-NN91OOutdoors.jpg> |
| 55 | Nokia N92 | Individual | <https://awsimages.detik.net.id/community/media/visual/2022/09/07/nokia-n92-5.jpeg?q=90&w=750> |
| 56 | Nokia N93 | Individual | <https://static.wikitide.net/lpcwikiwiki/thumb/b/b9/Nokia_N93.jpg/250px-Nokia_N93.jpg> |
| 57 | Nokia N93i | Individual | <https://static.wikitide.net/lpcwikiwiki/thumb/f/fa/N93i_Opened.jpg/250px-N93i_Opened.jpg> |
| 58 | Samsung SGH-i570 | Unconfirmed | — |
| 59 | SoftBank 705NK | Shared with Nokia N73 | <https://static.wikitide.net/lpcwikiwiki/thumb/c/c1/Nokia_N73_.jpg/250px-Nokia_N73_.jpg> |
| 60 | SoftBank X01NK | Shared with Nokia E61 | <https://static.wikitide.net/lpcwikiwiki/thumb/8/89/E61_front.jpg/250px-E61_front.jpg> |
| 61 | Vodafone 804NK | Individual | <https://img1.kakaku.k-img.com/images/productimage/fullscale/31102000799.jpg> |
| 62 | FOMA NM705i | Shared with Nokia 6120 classic | <https://static.wikitide.net/lpcwikiwiki/thumb/3/3a/Nokia_6120c_Movistar_front.jpg/250px-Nokia_6120c_Movistar_front.jpg> |
| 63 | FOMA NM706i | Shared with Nokia 6120 classic | <https://static.wikitide.net/lpcwikiwiki/thumb/3/3a/Nokia_6120c_Movistar_front.jpg/250px-Nokia_6120c_Movistar_front.jpg> |
| 64 | LG KS10 | Individual | <https://lg-firmwares.com/uploads/media/phone_picture/0001/05/thumb_4336_phone_picture_big.jpeg> |
| 65 | LG KT610 | Individual | <https://static.wikitide.net/lpcwikiwiki/thumb/5/54/LG_KT610_FRONT.jpg/250px-LG_KT610_FRONT.jpg> |
| 66 | LG KT615 | Individual | <https://m-cdn.phonearena.com/images/phones/12114-940/LG-KT615.jpg?w=1> |
| 67 | Nokia 5700 XpressMusic | Individual | <https://static.wikitide.net/lpcwikiwiki/thumb/9/9a/Nokia_5700_XM_%28Front%29.jpg/250px-Nokia_5700_XM_%28Front%29.jpg> |
| 68 | Nokia 6110 Navigator | Individual | <https://static.wikitide.net/lpcwikiwiki/thumb/a/a8/Nokia_6110n_Movistar_front.jpg/300px-Nokia_6110n_Movistar_front.jpg> |
| 69 | Nokia 6120 classic | Individual | <https://static.wikitide.net/lpcwikiwiki/thumb/3/3a/Nokia_6120c_Movistar_front.jpg/250px-Nokia_6120c_Movistar_front.jpg> |
| 70 | Nokia 6120i classic | Shared with Nokia 6120 classic | <https://static.wikitide.net/lpcwikiwiki/thumb/3/3a/Nokia_6120c_Movistar_front.jpg/250px-Nokia_6120c_Movistar_front.jpg> |
| 71 | Nokia 6121 classic | Shared with Nokia 6120 classic | <https://static.wikitide.net/lpcwikiwiki/thumb/3/3a/Nokia_6120c_Movistar_front.jpg/250px-Nokia_6120c_Movistar_front.jpg> |
| 72 | Nokia 6122 classic | Shared with Nokia 6120 classic | <https://static.wikitide.net/lpcwikiwiki/thumb/3/3a/Nokia_6120c_Movistar_front.jpg/250px-Nokia_6120c_Movistar_front.jpg> |
| 73 | Nokia 6124 classic | Shared with Nokia 6120 classic | <https://static.wikitide.net/lpcwikiwiki/thumb/3/3a/Nokia_6120c_Movistar_front.jpg/250px-Nokia_6120c_Movistar_front.jpg> |
| 74 | Nokia 6290 | Individual | <https://static.wikitide.net/lpcwikiwiki/thumb/7/72/6290_open.jpg/250px-6290_open.jpg> |
| 75 | Nokia E51 | Individual | <https://thumb.wikimedia.org/wikipedia/commons/thumb/8/89/Nokia_E51_%28White_Steel%29_-_Front.jpg/250px-Nokia_E51_%28White_Steel%29_-_Front.jpg> |
| 76 | Nokia E63 | Individual | <https://static.wikitide.net/lpcwikiwiki/thumb/0/08/Nokia_E63_front.png/250px-Nokia_E63_front.png> |
| 77 | Nokia E66 | Individual | <https://static.wikitide.net/lpcwikiwiki/thumb/0/06/E66whitesteelfront.jpeg/250px-E66whitesteelfront.jpeg> |
| 78 | Nokia E71 | Individual | <https://thumb.wikimedia.org/wikipedia/commons/thumb/3/35/Nokia_E71_%28Grey_Steel%29_-_Front.jpg/250px-Nokia_E71_%28Grey_Steel%29_-_Front.jpg> |
| 79 | Nokia E90 Communicator | Individual | <https://static.wikitide.net/lpcwikiwiki/thumb/b/b5/Nokia_E90.jpg/250px-Nokia_E90.jpg> |
| 80 | Nokia N76 | Individual | <https://static.wikitide.net/lpcwikiwiki/thumb/c/c9/N76_Black_Open.jpg/250px-N76_Black_Open.jpg> |
| 81 | Nokia N81 | Individual | <https://static.wikitide.net/lpcwikiwiki/thumb/1/1d/N81_gray_front_slid_open.jpg/250px-N81_gray_front_slid_open.jpg> |
| 82 | Nokia N81 8GB | Shared with Nokia N81 | <https://static.wikitide.net/lpcwikiwiki/thumb/1/1d/N81_gray_front_slid_open.jpg/250px-N81_gray_front_slid_open.jpg> |
| 83 | Nokia N82 | Individual | <https://static.wikitide.net/lpcwikiwiki/thumb/6/65/N82_black_front.jpeg/250px-N82_black_front.jpeg> |
| 84 | Nokia N95 | Individual | <https://static.wikitide.net/lpcwikiwiki/thumb/f/fc/Nokia_N95-1_Open.jpg/300px-Nokia_N95-1_Open.jpg> |
| 85 | Nokia N95 8GB | Individual | <https://upload.wikimedia.org/wikipedia/commons/thumb/2/22/Nokia_N95_8GB_-_Front_%28Open%29.jpg/500px-Nokia_N95_8GB_-_Front_%28Open%29.jpg> |
| 86 | Nokia Star Trek Communicator | Shared with Nokia N76 | <https://static.wikitide.net/lpcwikiwiki/thumb/c/c9/N76_Black_Open.jpg/250px-N76_Black_Open.jpg> |
| 87 | Samsung SGH-G810 | Individual | <https://thumb.wikimedia.org/wikipedia/commons/thumb/0/00/Samsung_SGH-G810_-_Front_%28Open%29.jpg/250px-Samsung_SGH-G810_-_Front_%28Open%29.jpg> |
| 88 | Samsung SGH-i400 | Individual | <https://static.wikitide.net/lpcwikiwiki/thumb/5/52/I400frontopen.jpeg/250px-I400frontopen.jpeg> |
| 89 | Samsung SGH-i408 | Shared with Samsung SGH-i400 | <https://static.wikitide.net/lpcwikiwiki/thumb/5/52/I400frontopen.jpeg/250px-I400frontopen.jpeg> |
| 90 | Samsung SGH-i450 | Individual | <https://static.wikitide.net/lpcwikiwiki/thumb/1/14/Samsung_i450_front.jpg/250px-Samsung_i450_front.jpg> |
| 91 | Samsung SGH-i458 | Shared with Samsung SGH-i450 | <https://static.wikitide.net/lpcwikiwiki/thumb/1/14/Samsung_i450_front.jpg/250px-Samsung_i450_front.jpg> |
| 92 | Samsung SGH-i520 | Individual | <https://i.ebayimg.com/images/g/h~QAAOSwg-Rmw-Ez/s-l1600.png> |
| 93 | Samsung SGH-i550 | Individual | <https://static.wikitide.net/lpcwikiwiki/thumb/f/f7/I550_front.jpeg/250px-I550_front.jpeg> |
| 94 | Samsung SGH-i550w | Shared with Samsung SGH-i550 | <https://static.wikitide.net/lpcwikiwiki/thumb/f/f7/I550_front.jpeg/250px-I550_front.jpeg> |
| 95 | Samsung SGH-i560 | Individual | <https://thumb.wikimedia.org/wikipedia/commons/thumb/b/b6/Samsung_SGH-i560V_-_Front_%28Open%29.jpg/330px-Samsung_SGH-i560V_-_Front_%28Open%29.jpg> |
| 96 | Samsung SGH-i568 | Unconfirmed | — |
| 97 | SoftBank X02NK | Shared with Nokia N95 | <https://static.wikitide.net/lpcwikiwiki/thumb/f/fc/Nokia_N95-1_Open.jpg/300px-Nokia_N95-1_Open.jpg> |
| 98 | Nokia 5320 XpressMusic | Individual | <https://static.wikitide.net/lpcwikiwiki/thumb/a/a0/N5320XMNature.jpg/250px-N5320XMNature.jpg> |
| 99 | Nokia 5630 XpressMusic | Individual | <https://static.wikitide.net/lpcwikiwiki/thumb/4/46/5630fo.jpg/300px-5630fo.jpg> |
| 100 | Nokia 5710 XpressMusic | Shared with Nokia 5700 XpressMusic | <https://static.wikitide.net/lpcwikiwiki/thumb/9/9a/Nokia_5700_XM_%28Front%29.jpg/250px-Nokia_5700_XM_%28Front%29.jpg> |
| 101 | Nokia 5730 XpressMusic | Individual | <https://static.wikitide.net/lpcwikiwiki/thumb/0/0b/Nokia_5730XM_front_open.jpg/250px-Nokia_5730XM_front_open.jpg> |
| 102 | Nokia 6210 Navigator | Individual | <https://thumb.wikimedia.org/wikipedia/commons/thumb/2/21/Nokia_6210_Navigator_-_Front_%28Open%29.jpg/250px-Nokia_6210_Navigator_-_Front_%28Open%29.jpg> |
| 103 | Nokia 6220 classic | Individual | <https://thumb.wikimedia.org/wikipedia/commons/thumb/c/cd/Nokia_6220_classic_front.jpg/250px-Nokia_6220_classic_front.jpg> |
| 104 | Nokia 6650 fold | Individual | <https://upload.wikimedia.org/wikipedia/commons/8/87/Nokia_6650_fold_%D0%BE%D1%82%D0%BA%D1%80%D1%8B%D1%82%D1%8B%D0%B9.jpg> |
| 105 | Nokia 6720 classic | Individual | <https://static.wikitide.net/lpcwikiwiki/thumb/d/d7/Nokia_6720c_front.jpg/250px-Nokia_6720c_front.jpg> |
| 106 | Nokia 6760 slide | Individual | <https://static.wikitide.net/lpcwikiwiki/thumb/b/ba/Nokia_6760_slide.jpg/350px-Nokia_6760_slide.jpg> |
| 107 | Nokia 6788 | Individual | <https://static.wikitide.net/lpcwikiwiki/thumb/8/82/Nokia_6788_slid_up_home.jpg/250px-Nokia_6788_slid_up_home.jpg> |
| 108 | Nokia 6788i | Shared with Nokia 6788 | <https://static.wikitide.net/lpcwikiwiki/thumb/8/82/Nokia_6788_slid_up_home.jpg/250px-Nokia_6788_slid_up_home.jpg> |
| 109 | Nokia 6790 Surge | Shared with Nokia 6760 slide | <https://static.wikitide.net/lpcwikiwiki/thumb/b/ba/Nokia_6760_slide.jpg/350px-Nokia_6760_slide.jpg> |
| 110 | Nokia C5-01 | Individual | <https://techtickerblog.com/wp-content/uploads/2010/04/Nokia-C5-TDSCDMA.jpg> |
| 111 | Nokia E71x | Shared with Nokia E71 | <https://thumb.wikimedia.org/wikipedia/commons/thumb/3/35/Nokia_E71_%28Grey_Steel%29_-_Front.jpg/250px-Nokia_E71_%28Grey_Steel%29_-_Front.jpg> |
| 112 | Nokia E75 | Individual | <https://static.wikitide.net/lpcwikiwiki/thumb/a/ab/NokiaE75open.jpg/250px-NokiaE75open.jpg> |
| 113 | Nokia N78 | Individual | <https://static.wikitide.net/lpcwikiwiki/thumb/f/f0/N78_front.jpg/250px-N78_front.jpg> |
| 114 | Nokia N79 | Individual | <https://static.wikitide.net/lpcwikiwiki/thumb/8/85/Nokia_N79_front.jpg/275px-Nokia_N79_front.jpg> |
| 115 | Nokia N85 | Individual | <https://a.allegroimg.com/original/1e8a85/0c133b5b430cabcbf75aff1c0a10> |
| 116 | Nokia N86 8MP | Individual | <https://static.wikitide.net/lpcwikiwiki/thumb/d/da/Nokia_N86_Front.jpg/250px-Nokia_N86_Front.jpg> |
| 117 | Nokia N96 | Individual | <https://static.wikitide.net/lpcwikiwiki/thumb/1/12/Nokia_N96_slid_open.jpg/270px-Nokia_N96_slid_open.jpg> |
| 118 | Nokia X5-00 | Individual | <https://mobile-review.com/sadm_files/Nokia-X5-01.jpg> |
| 119 | LG KT770 | Individual | <https://ik.imagekit.io/inponsel/images/galeri/0-inponsel-lg-kt770-121225.jpg> |
| 120 | Samsung B5210U | Shared with Samsung SGH-L870 | <https://static.wikitide.net/lpcwikiwiki/thumb/d/d3/Samsung_L870_front.jpg/250px-Samsung_L870_front.jpg> |
| 121 | Samsung i8510 (INNOV8) | Individual | <https://thumb.wikimedia.org/wikipedia/commons/thumb/6/65/Samsung_INNOV8_%28Mirror_Black%29_-_Front_%28Open%29.jpg/250px-Samsung_INNOV8_%28Mirror_Black%29_-_Front_%28Open%29.jpg> |
| 122 | Samsung i7110 (Pilot) | Individual | <https://pliki.telepolis.pl/images/katalog/Samsung/Samsung_i7110/samsung-i7110_1.jpg> |
| 123 | Samsung SGH-L870 | Individual | <https://static.wikitide.net/lpcwikiwiki/thumb/d/d3/Samsung_L870_front.jpg/250px-Samsung_L870_front.jpg> |
| 124 | Samsung SGH-L878 | Shared with Samsung SGH-L870 | <https://static.wikitide.net/lpcwikiwiki/thumb/d/d3/Samsung_L870_front.jpg/250px-Samsung_L870_front.jpg> |
| 125 | Nokia 6700 slide | Individual | <https://static.wikitide.net/lpcwikiwiki/thumb/e/e6/6700s_TMO_front.jpeg/250px-6700s_TMO_front.jpeg> |
| 126 | Nokia 6702 slide | Shared with Nokia 6700 slide | <https://static.wikitide.net/lpcwikiwiki/thumb/e/e6/6700s_TMO_front.jpeg/250px-6700s_TMO_front.jpeg> |
| 127 | Nokia 6710 Navigator | Individual | <https://static.wikitide.net/lpcwikiwiki/thumb/8/89/6710navi.png/256px-6710navi.png> |
| 128 | Nokia 6730 classic | Individual | <https://static.wikitide.net/lpcwikiwiki/thumb/9/9d/Nokia_6730c.jpg/250px-Nokia_6730c.jpg> |
| 129 | Nokia C5-00 | Individual | <https://static.wikitide.net/lpcwikiwiki/thumb/a/a4/Nokia_C5-00.jpg/250px-Nokia_C5-00.jpg> |
| 130 | Nokia C5-00 5MP | Shared with Nokia C5-00 | <https://static.wikitide.net/lpcwikiwiki/thumb/a/a4/Nokia_C5-00.jpg/250px-Nokia_C5-00.jpg> |
| 131 | Nokia E5-00 | Individual | <https://static.wikitide.net/lpcwikiwiki/thumb/b/b7/E5front.jpg/250px-E5front.jpg> |
| 132 | Nokia E52 | Individual | <https://static.wikitide.net/lpcwikiwiki/thumb/4/4d/Nokia_E52.jpg/250px-Nokia_E52.jpg> |
| 133 | Nokia E55 | Individual | <https://news-cdn.softpedia.com/images/news2/Nokia-Announces-the-Ovi-Store-and-New-Devices-2.jpg> |
| 134 | Nokia E72 | Individual | <https://static.wikitide.net/lpcwikiwiki/thumb/0/03/Nokia_E72_front.jpg/250px-Nokia_E72_front.jpg> |
| 135 | Nokia E73 Mode | Shared with Nokia E72 | <https://static.wikitide.net/lpcwikiwiki/thumb/0/03/Nokia_E72_front.jpg/250px-Nokia_E72_front.jpg> |
| 136 | Nokia X5-01 | Individual | <https://thumb.wikimedia.org/wikipedia/commons/thumb/a/a6/Nokia_X5-01.jpg/250px-Nokia_X5-01.jpg> |
| 137 | Vertu Constellation Quest | Individual | <https://static-data2.manualslib.com/product-images/60/5908/590774/raw.jpg> |
| 138 | Nokia 5228 | Shared with Nokia 5230 | <https://static.wikitide.net/lpcwikiwiki/thumb/f/fc/Nokia_5230.jpg/250px-Nokia_5230.jpg> |
| 139 | Nokia 5230 | Individual | <https://static.wikitide.net/lpcwikiwiki/thumb/f/fc/Nokia_5230.jpg/250px-Nokia_5230.jpg> |
| 140 | Nokia 5232 | Shared with Nokia 5230 | <https://static.wikitide.net/lpcwikiwiki/thumb/f/fc/Nokia_5230.jpg/250px-Nokia_5230.jpg> |
| 141 | Nokia 5233 | Shared with Nokia 5230 | <https://static.wikitide.net/lpcwikiwiki/thumb/f/fc/Nokia_5230.jpg/250px-Nokia_5230.jpg> |
| 142 | Nokia 5235 Comes With Music Edition | Shared with Nokia 5230 | <https://static.wikitide.net/lpcwikiwiki/thumb/f/fc/Nokia_5230.jpg/250px-Nokia_5230.jpg> |
| 143 | Nokia 5238 | Shared with Nokia 5230 | <https://static.wikitide.net/lpcwikiwiki/thumb/f/fc/Nokia_5230.jpg/250px-Nokia_5230.jpg> |
| 144 | Nokia 5250 | Individual | <https://static.wikitide.net/lpcwikiwiki/thumb/5/5f/Nokia_5250_front.jpg/250px-Nokia_5250_front.jpg> |
| 145 | Nokia 5530 XpressMusic | Individual | <https://static.wikitide.net/lpcwikiwiki/thumb/4/43/5530front.jpg/320px-5530front.jpg> |
| 146 | Nokia 5800 XpressMusic | Individual | <https://thumb.wikimedia.org/wikipedia/commons/thumb/b/ba/Nokia_5800_XpressMusic_%28Blue%29_-_Front.jpg/250px-Nokia_5800_XpressMusic_%28Blue%29_-_Front.jpg> |
| 147 | Nokia 5800i XpressMusic | Shared with Nokia 5800 XpressMusic | <https://thumb.wikimedia.org/wikipedia/commons/thumb/b/ba/Nokia_5800_XpressMusic_%28Blue%29_-_Front.jpg/250px-Nokia_5800_XpressMusic_%28Blue%29_-_Front.jpg> |
| 148 | Nokia 5802 XpressMusic | Shared with Nokia 5800 XpressMusic | <https://thumb.wikimedia.org/wikipedia/commons/thumb/b/ba/Nokia_5800_XpressMusic_%28Blue%29_-_Front.jpg/250px-Nokia_5800_XpressMusic_%28Blue%29_-_Front.jpg> |
| 149 | Nokia C5-03 | Individual | <https://static.wikitide.net/lpcwikiwiki/thumb/5/5a/Nokia_C5-03_front.jpg/270px-Nokia_C5-03_front.jpg> |
| 150 | Nokia C5-04 | Shared with Nokia C5-03 | <https://static.wikitide.net/lpcwikiwiki/thumb/5/5a/Nokia_C5-03_front.jpg/270px-Nokia_C5-03_front.jpg> |
| 151 | Nokia C5-05 | Shared with Nokia C5-03 | <https://static.wikitide.net/lpcwikiwiki/thumb/5/5a/Nokia_C5-03_front.jpg/270px-Nokia_C5-03_front.jpg> |
| 152 | Nokia C5-06 | Shared with Nokia C5-03 | <https://static.wikitide.net/lpcwikiwiki/thumb/5/5a/Nokia_C5-03_front.jpg/270px-Nokia_C5-03_front.jpg> |
| 153 | Nokia C6-00 | Individual | <https://thumb.wikimedia.org/wikipedia/commons/thumb/3/32/Nokia_C6-00_-_Front_%28Open%29.jpg/250px-Nokia_C6-00_-_Front_%28Open%29.jpg> |
| 154 | Nokia N97 | Individual | <https://static.wikitide.net/lpcwikiwiki/thumb/8/81/Nokia_N97.jpg/250px-Nokia_N97.jpg> |
| 155 | Nokia N97 mini | Individual | <https://farm3.static.flickr.com/2632/4077405519_1ce1ea77e7_b.jpg> |
| 156 | Nokia X6-00 | Individual | <https://static.wikitide.net/lpcwikiwiki/thumb/3/37/Nokia_X6-00_front.jpg/300px-Nokia_X6-00_front.jpg> |
| 157 | Samsung i8910 (Omnia HD) | Individual | <https://static.wikitide.net/lpcwikiwiki/thumb/5/5e/I8910front.jpg/250px-I8910front.jpg> |
| 158 | Sony Ericsson Satio | Individual | <https://static.wikitide.net/lpcwikiwiki/thumb/8/87/SatioBlackPrototype-front.jpg/250px-SatioBlackPrototype-front.jpg> |
| 159 | Sony Ericsson Vivaz | Individual | <https://static.wikitide.net/lpcwikiwiki/thumb/a/a8/Vivaz_front.jpg/250px-Vivaz_front.jpg> |
| 160 | Sony Ericsson Vivaz pro | Individual | <https://pliki.telepolis.pl/images/katalog/Sony-Ericsson/Sony-Ericsson_Vivaz_pro/sonyericsson-vivaz-pro_1.jpg> |
| 161 | Nokia N87 | Unconfirmed | — |

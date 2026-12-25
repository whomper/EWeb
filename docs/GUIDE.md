# EWeb user guide

EWeb is a web browser for the Atari Falcon and TT, and, in its ST
edition (`EWEBST.PRG`), for the ST and STE. It fetches pages itself over
the internet, secure ones too, and shows them with its own fonts: text,
links, headings, lists, tables, pictures and forms, in colour or black
and white.

## What you need

- A Falcon030 (best with an accelerator such as the DFB1 and TT RAM) or
  a TT, with its own TOS (4 on a Falcon, 3 on a TT), EmuTOS or MagiC; a
  screen 640 pixels wide in any mode: monochrome, 4, 16 or 256 colours, or
  true colour (the Falcon's, or a graphics card's 15, 24 or 32 bits under
  NVDI or fVDI: at 24 and 32 bits pages are drawn in every colour; a
  graphics card is in testing).
  On an ST or STE (TOS 1.04 or newer) with 4 MB, use `EWEBST.PRG`, the
  ST edition: it has no secure connections of its own and reaches secure
  sites through the AERA Gateway's web service (the Gateway,
  in [Settings](#settings)). With a 68060 (a CT60 or CT63), start `EWEB.PRG` as everywhere:
  it hands over to `EWEB60.PRG` beside it, the same browser made for that
  processor (if that file is missing it says which to copy, and goes). The
  desk accessory `EWEB.ACC` stays the 68030's on a 68060 (it can't hand its
  session over): it needs the 68060's support package, which a CT60's TOS has,
  to do the 64-bit forms it uses, more slowly (EmuTOS has none: the accessory
  stops there); a Vampire's 68080
  (the V4SA) keeps `EWEB.PRG` as it is
- For `EWEB.PRG` about 3.5 MB of free memory (the program itself takes
  1.6 MB, and `TLS.OVL` 0.15 MB more at the first secure site of a Direct
  connection; a page up to about 11 times its size): a Falcon's own 4 MB is
  enough when the family's accessories aren't loaded; TT RAM is used when
  there is some. A page's scripts need an FPU and `EWEBJS.OVL` next to
  `EWEB.PRG` (0.9 MB more, taken the first time they run)
- **STinG** for the network, on a network card such as the NetUSBee
  (under FreeMiNT or MagiC-Net, their own MiNTnet works too). Without a
  network EWeb still opens pages on your disks.
  Set the Delay in `STING.CPX` to 10 on a Falcon or TT, 25 to 50 on an
  ST: STinG looks at the card that often, so it sets how fast pages
  come (on a Falcon with a NetUSBee, Delay 10 took downloads from 40 to
  75 KB/s). On a NetUSBee, keep STinG's TCP receive window at 5840
  (MSS 1460): the card holds about four full packets
- Under TOS, Atari's `FOLDR100.PRG` first in `AUTO`, renamed for more
  room (`FOLDR400.PRG`): TOS keeps an entry in a small internal pool for
  every folder a program or accessory has looked into, and halts with
  "OUT OF INTERNAL MEMORY" when it runs out

## Installing

The files are in the latest release on EWeb's GitHub page
(github.com/whomper/EWeb/releases), as two zips and no loose files:
`eweb-x.y.zip` for the Falcon, the TT and the ST, and
`eweb-x.y-firebee.zip` for the FireBee (the same names, its programs
made for the ColdFire). Unpack one into a folder of its own, on any
drive:

```
EWEB.PRG      the program (Falcon, TT)
EWEB.ACC      the same, as a desk accessory (a Falcon or TT with TT RAM)
EWEB60.PRG    the 68060's program, which EWEB.PRG starts on a CT60 (keep it beside EWEB.PRG)
EWEBST.PRG    the ST edition (ST, STE: secure sites through the gateway)
EWEB.FNT      its fonts (needed: EWeb draws pages with them)
EWEBJS.OVL    a page's scripts (with an FPU)
EWEBJS60.OVL  a page's scripts on a 68060
EWEBTW.OVL    pages made with Tailwind: their styles (read when one is shown)
EWEBBM.OVL    the bookmarks' tiles and their icons (read when they are shown)
EWEBLIB.OVL   the Document Library as a place in the save dialog (read while it is open)
TLS.OVL       secure sites in a Direct connection: the code (the family's)
TLS060.OVL    the same, for a 68060
EWEB.HYP      this guide, for EHypView or ST-Guide (the Help key opens it)
CACERT.PEM    secure sites: the root certificates
ROOTS.DAT     the same, read ahead of time
ICONS\        the icon for your desktop (EWEB.RSC, EWEBNV.RSC, EWEB.ICN, EWEBMK.ICN)
EWEB.INF      settings, in the boot drive's root (EWeb writes it)
SEED.DAT      secure sites: randomness kept for the next start
SIGS.DAT      secure sites: certificate checks remembered
COOKIES.TXT   cookies kept from one day to the next (EWeb writes it)
EWEB.KEY      the key their values are encrypted with (EWeb writes it)
PASSWORDS.DAT your saved passwords, sealed (EWeb writes it)
HISTORY.TXT   the pages you have opened (EWeb writes it)
BOOKMARK.HTM  your bookmarks (EWeb writes it)
BMICONS\      the icons of your bookmarks' sites (EWeb writes them)
CACHE\        the disk cache: EWEB00.PAK... and their lists, EWEB.IDX (EWeb writes them)
EWEB.LOG      the log, while Options > Write a log is ticked (EWeb writes it)
EWEB.M3U      the tracks last handed to EPlay (EWeb writes it)
CRASH.LOG     what happened, if EWeb ever crashes
```

EWeb keeps everything in the folder it is started from, but for its
settings, `EWEB.INF`, which are in the boot drive's root (where the
accessory finds them; one left next to EWEB.PRG is copied there). Start it from
the desktop with a double click; drop a page (an `.HTM` file) on it, or
on its window, to open that page. Other programs can hand it an address
or a file to show (VA_START), and a mail address (a `mailto:` link) goes
to EMail, when it is running. The Help key opens this guide in the
viewer your system's `STGUIDE=` names (MiNT's and MagiC's custom), else
in EHypView, ST-Guide or HypView.

## EWeb as a desk accessory

On a Falcon or a TT with TT RAM, EWeb can also be a desk accessory:
copy `EWEB.ACC` to the root of the boot drive and start EWEB.PRG once,
so that `EWEB.INF` there names EWeb's folder (`FOLDER=`). From then on
EWeb is in the Desk menu of every program, as E-Web: a link opened in EMail shows
in EWeb's window while EMail stays where it was. Closing the window
(^U) leaves the accessory in memory for the next time.

The accessory takes its memory when the Atari starts: as much of the TT
RAM as EWEB.PRG would use for pages and pictures (Settings > General:
the TT RAM left for others; `HEAPKB=` in `EWEB.INF` to name it in KB),
and a little ST RAM for the screen. It has no menu bar: the button with
three lines at the left of the toolbar opens the menus, About EWeb...
at their head. On a machine without TT RAM it takes nothing and says so
when it is opened; remove it from the boot drive there.

## Opening pages

Click in the address field at the top (or **File > Open address...**,
**^L**), type an address and press Return:

- a web address: `frogfind.com`, `en.wikipedia.org/wiki/Atari_Falcon`.
  EWeb adds `http://` when there is none; sites that want a secure
  connection send it on to `https://` themselves
- a file on your disks: `C:\PAGES\INDEX.HTM`; **File > Open file...** (**^O**)
  picks one with the file selector
- words to search for, such as `atari falcon`: they go to DuckDuckGo
  Lite, DuckDuckGo's page of text and links (another, such as FrogFind,
  the search engine made for vintage computers, can be set in
  [Settings](#settings); the ST edition's is FrogFind)

**Esc** in the address field puts back the address of the page shown,
as in any browser.

While a page loads, the status bar at the foot of the window says what
is happening and how much has come, and the thin line along its foot
fills from left to right, in a colour for each step (in 16 colours or
more; black in monochrome and 4 colours): blue while EWeb connects, cyan
as the page comes, magenta for its stylesheets, yellow while the page is
laid out, green as its pictures come. Through the Gateway the status
bar says where the time goes: "Sending to the Gateway...", then "The
Gateway is loading the page..." while it fetches it, then "Receiving
from the Gateway..." with the kilobytes as they come. **Esc**,
**Undo** or the Stop button stop it, and the page you were on stays:
while it comes, and while a long page is read and laid out too (the
window keeps redrawing meanwhile).

A page that takes a while to come shows its start while the rest comes,
when EWeb already has its stylesheets (a site you have been to), and a
long one while the whole is laid out. You can scroll it; links and fields
work once the whole page is there, and it stays where you scrolled to.
On an Atari without TT-RAM only a page small enough to fit in memory
beside its start does this, and EWEBST.PRG doesn't.

## Pages that go on by themselves

Some pages send you on to another after a while, or load themselves
again (a "refresh"): a page that has moved, a search engine's link
to a result, a news page that keeps itself up to date. EWeb does as
they ask once the page is shown (a page that loads itself again,
once its pictures are in too, and then shows its pictures as they
are now: a camera's, a weather map), and the status bar says what is
coming: "Going on to example.com in 5 s: Esc stays here." **Esc** or
the Stop button keep the page you are on, and while you type in the
address field the page waits for you. The page that sent you on isn't
kept in Back's list, so **Undo** goes to the page before it; Back and
Forward show a page without sending you on again. A page that sends
you on at once, again and again, is stopped after five times, and the
status bar says so until you go elsewhere.

## Pictures

A page is shown as soon as its text is laid out; its pictures come
after, those in the window first, then those below, and each is drawn
as it comes ("Pictures: 3 of 12" on the status bar). You can read and
scroll meanwhile; clicking a link or typing an address goes there at
once. **Esc** (or File > Stop) stops the pictures of the page shown.

Until a picture has come its place is framed, with what it shows written
in it where the page says. EWeb shows a WebP picture of up to about a
megapixel itself (one that big takes about 40 seconds on a fast Falcon;
the ST edition shows none). SVG drawings, as logos and icons often are,
EWeb draws itself at the size the page shows them, in both editions,
whether they come as a file or are written into the page; their
writing, clipping, masks and filters aren't drawn. Pictures EWeb can't
show (a bigger WebP, AVIF) aren't fetched at all; through the Gateway they
come as JPEG or PNG, and big ones come made smaller on the Gateway, a few dozen
kilobytes instead of a megabyte, or ready for your screen (see
[Secure sites](#secure-sites)). The Gateway also fetches a page's pictures a
few at a time as soon as the page is shown, so that each is ready when
EWeb asks for it, once the Gateway has a version that does (`update-pi.sh`
brings the latest). A picture whose size the page doesn't give
shows its description first, and the page is laid out again when its
size is known (at most every two seconds, so that it doesn't jump about
while you read).

EWeb shows JPEG, PNG (with transparency) and GIF (the first picture of
an animated one), decoded at the size the page shows them: a big photo
shown small takes much less time and memory than at its own size. On a
Falcon the DSP decodes a JPEG while the 68030 only hands it the bytes
and takes the pixels (a progressive JPEG's scans the 68030 reads, the
DSP the rest; Settings > General). In monochrome and in 4, 16 or 256
colours they are dithered to the screen's own colours (on a Falcon in 4,
16 and 256 colours by the DSP, eight times as quick); in true colour they
are as they are. An address of a picture
on its own (a `.jpg` link) shows the picture.

On a slow line, View > Show pictures turns them off: pages then show
what their pictures are instead, and come quicker.

## Forms

Fields, boxes, lists and buttons work as in any browser. Click in a
field to type into it (the pointer turns into a text cursor over one);
**Tab** goes to the next field and **Shift-Tab** back, **Esc** leaves it.
In a field:

- **Left**, **Right**: a letter back or on; **ClrHome** the start,
  **Shift-ClrHome** the end (of the line, in a box of several lines)
- **Up**, **Down**: the line above or below, in a box of several lines
- **Backspace**, **Delete**: the letter before or after
- **^C**, **^X**, **^V**: copy, cut or paste the field's text (not a
  password's)
- **Return** sends the form, as its first button would (in a box of
  several lines it starts a new line)

Hebrew can be typed with the Atari's Hebrew keyboard, and shows right to
left as it is typed. On an Atari with another keyboard, **F10** switches
EWeb's own Hebrew keyboard on and off (not in the ST edition), as in the other AERA programs: the letter keys type the Hebrew
letters of the Israeli layout, in a page's fields and in the address,
and the status line shows the badge "עב" at its right end while it is
on (dialogs show it at the right of their title). It is off when
EWeb starts.

Click a box (or its words) to tick it, a round button to choose it from
its group, a list to choose from it (a long list shows a screenful at a
time, with Earlier and Later), and a button to send the form. On a box,
a list or a button that has the keyboard (from Tab), **Space** does what
a click does.

A form goes in the page's own character set, as browsers send it; Back
after sending shows it as you filled it in. A click on a file field
opens the file selector: the file you choose is shown in the field and
sent with the form (up to 4 MB, 1 MB with `EWEBST.PRG`; a form sent with GET sends its name
only, as browsers do). Buttons that need JavaScript do nothing
unless you let that site's scripts run (see
[Pages made by scripts](#pages-made-by-scripts)).

## Cookies

Sites remember you (a login, a basket, a setting) with cookies. EWeb
keeps them as browsers do: those meant to last are kept in `COOKIES.TXT`
next to `EWEB.PRG` (their values encrypted with the key in `EWEB.KEY`),
written when you quit EWeb, so that you stay logged
in from one day to the next; the others last until you quit. A picture
or stylesheet from another site (an advert's, a tracker's) gets no
cookies and can't set any. The cookie jar holds 192 KB (Settings >
General makes it larger or smaller, `EWEB.PRG`); when it is full, the
cookies used least go first.

Options > Forget cookies forgets them all at once, the file too: you are
logged out of every site.

### Cookies from a Mac's Safari

A site you are logged in to on a Mac can have you logged in in EWeb too:
its cookies come from Safari in a file, which EWeb reads.

1. On the Mac, download the page
   https://github.com/whomper/EWeb/raw/main/tools/safari-cookies.html
   and open it in any browser there (Safari too). It says where Safari's
   cookie file is: Open Safari's cookie file..., ⇧⌘G, paste the path it
   shows, Return. Everything happens in the page: nothing is sent
   anywhere, and no cookie's value is shown.
2. Tick the sites (Select all, or a search and Select these N; the
   `login` mark shows a site's logins) and Save safari-cookies.txt: it
   goes to the Downloads folder. If the Mac says the page may not open
   Safari's file, quit Safari first, or allow it once in System Settings
   > Privacy & Security. In the Terminal instead, the same:
   `python3 safari-cookies.py atariage.com` (from
   https://github.com/whomper/EWeb/raw/v1.29/tools/safari-cookies.py,
   with the sites named; the first time, Full Disk Access for Terminal).
3. Copy `safari-cookies.txt` to the Atari (a floppy, the network, a card).
4. In EWeb, File > Import cookies... and choose the file. The status
   line shows how far it has come ("Importing cookies... 45%");
   Esc (or Undo, or Stop) stops it, and then no cookie is added. EWeb says how
   many cookies it took for how many sites (when the cookie jar was
   full, that the least used went: Settings > General > Cookie jar makes
   it larger), and offers to delete the file: Delete, as it holds your logins in clear text. The cookies are
   kept in `COOKIES.TXT`, encrypted, as EWeb's own are.

Some sites tie a login to the computer it was made on and will ask you
to log in again. Safari's cookies that last only until Safari quits
aren't in its file, so they don't come.

## Saved passwords

EWeb keeps the passwords you sign in with, as a Mac does, and fills
them in the next time, on pages through the Gateway's browser too (not
in the ST edition, `EWEBST.PRG`).

- **Saving.** When you send a form with a password, EWeb asks, once the
  next page is shown: **Save**, **Never** (never for this site) or **Not
  now**. A new password for a login it keeps is offered as an
  **Update**.
- **The master password.** The first time, EWeb asks for a master
  password, twice. It locks every saved login, and EWeb asks for it once
  a session, the first time it fills or saves one; it is never written
  anywhere, so if you forget it, the saved passwords can't be opened
  again. To start again, delete `passwords.dat` next to `EWEB.PRG` (its
  logins go with it): EWeb then asks for a new master password. Making
  its key takes about a second and a half ("Making the key for the
  master password..." on the status line); opening them after, the
  same ("Opening the saved passwords...", which **Esc** stops). A wrong
  master password is asked for again ("That wasn't it."), three times
  in all; when the two typed for a new one differ, EWeb says "The two
  weren't the same: no master password made." Choose a long one:
  on an Atari the key can't be made as slowly as on a modern computer,
  so a long master password is what keeps the file safe.
- **Filling.** A login saved on one page of a site is offered on every
  page of its domain: one saved at www.example.co.uk fills
  example.co.uk and forum.example.co.uk too (but a login saved on a
  secure page is never put into a page that isn't). On a page of a site
  with one saved login, EWeb fills the user name and the password at once; with several, it shows their user
  names in a list under the user name field: choose one. A login box a
  button opens on a page through the Gateway's browser is filled the same
  way. When nothing was filled (a login form a site's script made after
  the page came, or a field you changed), right-click the user name or
  password field and choose **Fill saved login...**: EWeb fills the site's saved login, or lets you choose one,
  and says so when it has none for the site.
- **Importing.** **File > Import passwords...** takes the file Chrome
  (Settings > Passwords > Export) or Safari and the Mac's Passwords app
  (File > Export) save, a `.csv`. EWeb says how many it took and offers
  to delete the file: **Delete**, as it holds every password in clear
  text.
- **Seeing and deleting them.** **View > Passwords** lists the sites and
  their user names (never the passwords), each with **Delete**, and the
  sites you said Never for, each with **Remove**.

They are kept in `passwords.dat` next to `EWEB.PRG`, each user name and
password sealed (ChaCha20-Poly1305) with a key made from the master
password; the sites' names are in the clear. Saved passwords need
`TLS.OVL` 1.27 or later beside `EWEB.PRG`, which every release from
1.42 carries.

## Bookmarks

**Bookmarks > Add bookmark** (**^D**) keeps the page shown, at the end
of the first folder; the Bookmarks menu lists as many as fit, and **Show
bookmarks** (**^B**) shows them all as tiles, as Safari's Favorites: each
site's icon over its name, a heading for each folder. Click a tile to open
it; its menu (the right button) has **Remove the bookmark** and
**Rename the bookmark...**. **Edit** at the top puts a trash can and a pen under every
tile, and a pen by every folder's name (**Done** ends it): the trash can
deletes the bookmark, a pen asks for a new name for the bookmark or the
folder (Esc empties the field, Undo leaves the name as it was).

Drag a tile to move it: drop it on another tile and it takes that one's
place; drop it on a folder, below its heading, and it goes to the end of
that folder. A click without a move opens the tile as before.

A site's icon is fetched behind the scenes once EWeb has been left alone
for a couple of seconds, one site at a time; whatever you do stops it at
once, and it goes on later. The requests go as pages do: straight to
each bookmarked site, or through the AERA Gateway when Settings > Gateway says so;
they carry no cookies. Until a site's icon has come, its tile shows
the site's first letter on a colour of its own. The icons are kept in
`BMICONS\` next to `EWEB.PRG` (a site with none is looked at again in a
month). The accessory, `EWEB.ACC`, shows the icons `EWEB.PRG` fetched,
and looks for missing ones only while its own window showing the
bookmarks is in front. The ST edition shows the bookmarks as a list, and so does EWeb
without `EWEBBM.OVL` next to it.

They are kept in `BOOKMARK.HTM` next to `EWEB.PRG`, at once, in the
bookmark file other browsers import and export: put one exported from
Safari, Firefox, Chrome or another browser there and EWeb lists its links
in their folders, or open EWeb's in another browser.

## History

**View > History** (**^Y**) shows the pages you have opened, the
newest first, under the day you last opened each, a hundred to a page.
A link to a page you have opened is drawn in its visited colour (purple,
unless the page chooses another; in 16 colours, dark blue beside the
bright blue of the others), so you can see where you have been; a link
to a place on a page counts once you have followed it.

The newest 1000 (fewer when their addresses are long) are kept in
`HISTORY.TXT` next to `EWEB.PRG`, written when you quit EWeb; an
address with a password in it is never kept. **Options > Forget history** forgets them, the file
too. A page whose scripts run never shows which of its links you have
visited: a script could read it, so they stay in the colour of a link
not yet followed.

## Saving pages and files

- **File > Save page as** (**^S**) saves the page shown as it came, in
  the folder chosen in the save dialog, with a name made from its address
  (`INDEX.HTM` for a site's front page). Its pictures and stylesheets
  stay on the server; open the file again with ^O. A page as big as the
  memory left on a stock Falcon is shown without its source kept, and
  Save page as is then greyed: save it as a link's file instead.
- **A link's file**: Alternate-click the link, or right-click it and
  choose Save the link's file. EWeb asks where to save it as soon as the
  site answers, then it goes straight to the disk as it comes, so it can
  be bigger than your memory. The download box shows the file's name, a
  bar of how much of it has come (when its site says its size) and the
  size so far ("12 KB of 3.4 MB"); Stop (as soon as it is pressed), Esc or
  Undo stops it (nothing is left behind). Sites wait about a minute for you to choose;
  if one gives up, EWeb asks it for the file once more. A link the page
  marks as a download (its site's own) is saved this way when you click
  it. Under MiNT with BGEM.NG, a file that finishes while another
  program's window is in front says so in a notification; its Show
  brings EWeb's window to the front.
- **A file EWeb doesn't show** (a ZIP, a program, a PDF), opened as a
  page, and one its site says to save rather than show (a text file it
  sends as an attachment): EWeb asks where to save it and saves it as it
  comes, in the download box, and the page you were on stays. (A file
  sent back by a form is saved once it has all come, without the box.)

**To the Library.** Where Settings > Gateway names a Gateway that serves a Library (the
Document Repository, AERA-Gateway 1.70 or newer, started with `--library`), the drive pop-up of
the save dialog has a Library under a line, for **Save page as**, a link's file and a file EWeb
doesn't show. Choose it, open its folders as the disk's, and Save: the file comes to the Library
under its name (a name already there is stored as a new version; the earlier one stays in the
Library's Trash). EWEBLIB.OVL, beside EWEB.PRG, is read only while the dialog is open and for the
store, and given back after, so a download needs the memory it did without. Without the Gateway,
the file or enough memory (300 KB stay free), the dialog has no Library, as before. Not in the
ST edition.

EWeb asks where to save in the family's save dialog, the same in every
AERA program: the folders and the files of the file's type (Web pages,
or the type its name has; All files shows the rest), the last folders
saved in, and the name in Save as. Return or Save saves; Return on a
folder chosen opens it. The name offered is the one the site or the link
gives the file when there is one (so `download.php?id=12` comes as
`GAME.ZIP`), else one made from its address, made to fit the Atari's
disks (eight letters and three, in capitals, only the characters TOS
takes, `.tar.gz` as `.TGZ`). If there is a file of that name already,
the dialog asks before replacing it. A packed archive (`.gz`, `.tgz`)
is saved as it came, not unpacked. Settings > General > Use the system
file selector asks with the system's own file selector instead (the ST
edition always does).

## The cache

Pages, stylesheets and pictures are kept on the disk, in the `CACHE`
folder next to `EWEB.PRG`, for as long as their sites say they stay
the same: a page you open again comes from the disk, often with no
waiting for the network at all, and a site's pictures and stylesheets
come once. When a site says to ask, EWeb asks whether the page changed
and keeps its copy if it didn't. Back and Forward show pages as they
were; Reload (^R) asks the site again.

Pictures are kept as they were shown, ready for the screen: a page of
pictures that took seconds to decode the first time shows them at once
the next time, even after a restart.

When a site can't be reached, a page EWeb kept is shown, and the line
under the page says it may be out of date; a site that says its pages
must always be checked gets an error instead. Sending a form forgets
what was kept for the page it went to.

The cache takes 32 MB (2 MB without TT RAM, as on a stock Falcon or an
ST); Settings > General > Disk cache changes it, up to 512 MB, 0 for
none. A bigger cache keeps more, and its list, written when you quit,
grows with it. When it is full, what came first makes room for what comes.
Options > Empty the cache forgets it all.

The cache is written to the disk only when you quit (Settings >
General > Write it to the disk only at quit, ticked): what comes
while you browse is held in memory, so the disk stays quiet, and
quitting writes it all at once, which takes longer after a long
session. Untick it to have EWeb write a little at a time whenever it
is idle; quitting then writes only what came last. Either way, a
picture EWeb has decoded is kept as the screen shows it, not as the
file it came in.

In memory, EWeb keeps the pages you have seen, for Back and Forward,
and the pictures it has decoded. With TT RAM it uses all of it but a
share it leaves for other programs: Settings > General > TT RAM left
for others, half of it as EWeb starts (0 to 90 per cent; the line is
there only with TT RAM). Of the rest, half keeps pages and a quarter
pictures; when they fill it, the oldest go. Without TT RAM, as on a
stock Falcon or an ST, EWeb keeps a little and leaves the rest.

When you quit, a small box, Closing EWeb, says what EWeb is saving
(the settings, the cookies, the history, the cache's pages and pictures
and its list) with a bar of how far it has gone, moving as the cache is
written; it closes by itself.

## The window

Along the top, the toolbar: at the left a row of buttons, each a
picture:

- **Back** and **Forward**
- **Reload** the page shown
- **Home**, the home page
- **Search**, the search engine's own page (Settings > General)
- **Stop** a page while it loads

They lie flat until the mouse is over one, which then wakes: it lights
up, stands out in a frame and says its name on the status bar (one that
can't be used is greyed); left resting on it a moment, a tip gives its
name and key (in BubbleGEM's bubble where BubbleGEM runs); held down, it
sinks, and works when you let go over it. Beside them is the address of the page shown,
which you can type into.

At the right end is the AERA A. While a page or its pictures come, a star
goes round it over a field of faint stars; when it stands still, EWeb
is waiting for you.

Under that is the page, with the window's slider on the right. The
status bar at the foot of the window shows the address of the link under
the mouse, a button's name, what a load is doing, or, for a secure page,
how it is secured. The window's title is the page's.

Click a link to follow it (the pointer turns into a hand over one).
Right-click a link for its commands (open it, open it in a new window,
save its file, copy its address), the page for Back, Forward, Reload,
Copy (Copy the text, with nothing selected) and Select all, or the address for Copy, Cut, Paste and Select all.
The Insert key opens the same menus from the keyboard: the address's at
its cursor while you type in it, else the page's, at the text you chose
(or at the page's top left).

The window's arrows scroll the box under the mouse when a box on the
page has a scroll bar of its own, else the page.

The window can be moved, sized, fulled and iconified as any other; EWeb
lays the page out again for the new width.

## More windows

**^N** (Window > New window) opens another window with the home page, a
little below and to the right of the one in front; **Control-click** a
link, or choose Open it in a new window from its menu, to read it in one.
A link the page means for a new window (its target) opens one too, and
a link naming a window EWeb opened for it earlier loads in that window.
Where a site's scripts run, a page may open a window when you click on
it or type into it, as browsers let it; at other times, as it loads or
later on its own, it can't (no pop-ups).
Each window has its own page, Back and Forward, and address; the
settings, bookmarks, history, cookies and cache are the same in all of
them.

The keys and the menus work on the window in front. One page loads at a
time: while it does, the other windows can be moved, topped and
redrawn but wait for it. Pictures come for the window in front first,
then for the others; a page's timers and its refresh wait while its
window is behind. The **Window** menu has the windows' commands, New
window, Close window and Next window, and under its line EWeb's windows,
the oldest first, by their pages' titles (30 characters at most), with
a tick on the one in front: choose one to bring it to the front. **^W**
(Window > Next window) brings forward the window that has been behind
the others longest, so ^W again and again goes round them all. **^U**
(Window > Close window) closes the window in front, and closing the
last one quits EWeb. (The ST edition has no Window menu: New window,
Close window and Next window are in its File menu, and ^W goes through
the windows in turn.)

How many windows there may be depends on the memory: eight beside TT
RAM, four with 6 MB of ST RAM free, else two (a 4 MB Falcon, a 1040 ST).

## Moving around a page

- the sliders and the window's arrows (the one along the foot moves a
  page wider than the window sideways)
- **Up** and **Down**: a few lines; with **Shift**, a page
- **Left** and **Right**: a page wider than the window a little
  sideways; with **Shift**, a window's width
- **Space**: a page down; **Shift-Space**: a page up
- **ClrHome**: the top; **Shift-ClrHome**: the end
- a box on the page with a grey bar of its own down its right side or
  along its foot (a code block, a list in a frame) holds more than it
  shows: click the bar above or below its darker part to move the box
  on a boxful, or drag that part
- a link to a place on the same page (`#...`) scrolls there, opening
  the folded part it is in (below)
- a heading with a small triangle pointing right is a part the page
  has folded away (FAQ pages and documentation have them): click it to
  open the part (the triangle points down), and again to fold it; the
  window stays where it is

## Back, Forward and Home

**Undo** (or **^Z**) goes back, **Shift-Undo** (or **Shift-^Z**)
forward, to where you were on each page. EWeb keeps the last 50 pages.
The last few stay in memory as they were laid out (in TT RAM when there
is some), so Back and Forward show them at once, without fetching or
reading them again; **^R** fetches the page again.

**Home** opens your home page: EWeb's own, or the page you chose with
Options > Use this page as home.

## Frames

Some pages are made of frames: the window split into parts, each a page
of its own (a menu down the left and the text beside it), or a smaller
page in a box of its own on a page (an iframe: a map, a player, a part
of another site). EWeb shows each frame's page in its place, fetched
just after the page itself: the frames of a split window first, the
boxes after the page's pictures. A frame that holds more than it shows
has a grey bar of its own, to click or drag; on a split window, point
at a frame and **Up**, **Down**, **Space** and **ClrHome** move it.

A link in a frame opens where the page says: in its own frame, in the
frame it names (a menu's links in the text beside it), or in the whole
window. **Undo** goes back a step in a frame as well as from page to
page, and the address shown stays the page's. Scripts in frames don't
run, so a player or an advert in a box may stay empty.

## The home page

EWeb's own home page greets you with the date, and has a search box (its
words go to your search engine, Settings > General), the pages you opened
last and your first bookmarks, a row of sites for each kind (search,
news, reading, Atari, the early web, AERA) that read well on an Atari,
and a tip. Bookmarks and History at its foot list all of them.

## Text size

**View > Larger text** (**^+**) makes the text larger, **Smaller text**
(**^-**) smaller, by a tenth each time, and **Actual size** (**^0**)
puts it back as it was. Only the text changes: the pictures keep
their size and stay as they were decoded, so nothing is fetched or
decoded again (a page's pixel is 0.8 of the screen's, so that pages
made for wider screens fit the Falcon's 640).

View > Desktop width lays the pages of the site you are on out as on a
desktop's wide screen (1024 pixels of the page), for a site that
otherwise gives a narrow window its narrow layout: its menu folded, one
column, buttons it leaves out. The page is then wider than the window
and scrolls sideways; the text keeps its size. The tick is kept for the
site, so its pages come that way from then on; untick it for the
narrow layout again (not in the ST edition).

Pages made for Arial or Helvetica are shown in narrow letters of
Arial's widths (DejaVu Sans Condensed), so that they lay out as they
were made. Settings > General > Narrow letters for pages made for Arial
turns them off: those pages are then in DejaVu Sans, wider (not in the
ST edition).

## A page's source

**View > Page source** shows the page as it came from the server, its
HTML before any script ran. EWeb writes it to `source.htm` in the
`cache` folder next to `EWEB.PRG` and asks the desktop to open it in
the editor it names for that kind of file (a desktop that speaks the AV
protocol, such as Thing, Jinnee or Teradesk). Where there is no such
desktop, or it can't open the file, EWeb shows the source itself in a
new window, as plain lines, straight from the page it already has: it
reads nothing again and fetches nothing. Its address is `view-source:`
and the page's, and **Edit > Find...** works there. The file is written
over each time. The ST edition has no such menu item.

## Encodings

Most pages say which encoding their text is in (UTF-8, Windows-1255
for Hebrew, Windows-1252 for Western European languages, and so on),
and EWeb reads them so. A page that doesn't say is read as UTF-8 when
its text is UTF-8; otherwise by its address, as browsers do: Windows-1255
when it ends in .il (an Israeli site), Windows-1251 for a Russian,
Ukrainian, Belarusian, Bulgarian, Serbian or Macedonian site (.ru, .ua,
.by, .bg, .rs, .mk and the like), ISO-8859-7 for a Greek or Cypriot one
(.gr, .cy), else Windows-1252. Text files
(.TXT on your disks, or text from a server) are read the same way, and
shown as their lines.

When a page's letters still come out wrong (Latin letters where there
should be Hebrew, or two odd signs in place of each accented letter),
**View > Encoding...** lists the
encodings EWeb has; choose the right one and the page is read again in
it, from what came (nothing is fetched again). The choice stays with
that page, when you reload it and when you come back to it, until you
open another; **Auto** goes back to what the page says. The list:

- Unicode (UTF-8)
- Western (Windows-1252, ISO-8859-1) and Western (ISO-8859-15)
- Hebrew (Windows-1255), Hebrew, logical (ISO-8859-8-I) and Hebrew,
  visual (ISO-8859-8)
- Central European (Windows-1250, ISO-8859-2), Turkish (Windows-1254,
  ISO-8859-9)
- Cyrillic (Windows-1251, ISO-8859-5) and Greek (Windows-1253,
  ISO-8859-7)
- Baltic (Windows-1257, ISO-8859-13, ISO-8859-4), Nordic (ISO-8859-10)
  and South European (ISO-8859-3)

EWeb's fonts have the Latin letters (with Vietnamese, Romanian and the
accents written over a letter), Hebrew, Greek, Cyrillic and the common
symbols (arrows, mathematics, currencies, check marks, card suits); a
character they haven't got, such as Arabic, Armenian, Georgian or an
emoji, is shown as ?. A page in
visual Hebrew (ISO-8859-8, its letters stored in the order they are
shown) is shown as it is stored, left to right, as browsers show it;
if its Hebrew comes out reversed, the page is logical Hebrew: choose
Hebrew, logical (ISO-8859-8-I). Hebrew mixed with English and numbers
is ordered as browsers order it (the Unicode bidirectional algorithm),
with what a page says of each part's direction: `dir` on any element
(`dir=auto` from its text), `<bdi>`, `<bdo>`, CSS `direction` and
`unicode-bidi`, and the direction marks in the text.

What you type into a page's forms, and the words in its links, go to
the site in the page's encoding (or the one its form asks for), as
sites made for those pages expect.

## Translating pages

With the Gateway's translation service installed (`aera-gateway install
translate` on the Gateway, its address in Settings > Gateway), View >
Translate translates every page you open, on the Gateway: nothing of the
text leaves your home network. EWeb (not the ST edition) shows the page as
it comes at once, then its words are sent a little at a time, those on the
screen first; the page is shown again with them as they come back, and the
rest follows while you read. The status line says when the Gateway is at
work; Esc stops it, and what came stays.

Settings > Translate has the same switch, the language pages are translated
into (Translate into: the languages the Gateway has, asked for when you press
the button) and Languages..., which shows the languages the Gateway offers with
their sizes: tick the ones you want and OK; the Gateway installs them while you
go on, and the status line says how far it is.

Through the Gateway (no Direct connection) with AERA-Gateway 1.33 or later, the
Gateway translates each page before it sends it; with an older one, or a page
from the cache, EWeb sends the words as above.

The translation is kept in memory only, never on the disk: Back and Reload
translate again. Turn Translate off and the page shown is as it came.
Program code, `<pre>` text and what a page marks not to translate stay as
they are.

To translate only some words, select them, right-click them and choose
**Translate...**. Only those words go to the Gateway, whether View > Translate
is on or off, and the translation shows in a box of its own; the page stays as
it is. Return or OK closes the box, and Esc stops a translation that takes too
long.

## Finding words

**Edit > Find...** (**^F**) asks for words and marks the first of them
in yellow from the top of the window down, bringing it into view (into
a box that scrolls, too); the status bar says which it is, "2 of 5".
**^G** finds the next, **Shift-^G** the one before, going round at the
page's end. Capitals and small letters are the same (é and É too), a
space finds any space or the end of a line, and Hebrew is found as it
is read. Text the page hides isn't found.

## Selecting and copying

Drag over the page's text to select it, from one place to another (on a
link too: a drag selects, a click follows it); the window scrolls when
the mouse goes above or below it. A double click selects a word,
**Shift**-click takes the selection on to there, and **Edit > Select
all** (**^A**) selects all of the page's text. A click elsewhere on the
page lets it go. The selection stays the same text when the page is laid
out again (a picture comes, the window is sized), and Hebrew is
selected as it is read.

**^C** copies the selection to the GEM clipboard (to paste into another
program), or, with nothing selected, all of the page's text; the address
when the address field has the keyboard. Words found by **^F** are
selected too: **^C** copies them, and **^G** goes on from the selection.
In the address field **^X**, **^V** and **^A** cut, paste and choose all
of it.

## Keys

| Key | What it does |
|---|---|
| ^L | type an address (Return goes there) |
| ^O | open a page on your disks |
| ^S | save the page shown |
| ^D | add the page shown to the bookmarks |
| ^B | show the bookmarks |
| ^Y | show the history |
| ^F | find words on the page |
| ^G, Shift-^G | find the next, the one before |
| Alternate-click | save a link's file |
| Control-click | open a link in a new window |
| ^N | a new window, with the home page |
| Undo, ^Z | back |
| Shift-Undo, Shift-^Z | forward |
| ^R | reload |
| Esc | stop a page loading, or its pictures; stay on a page that would go on; in the address, the page's address back; in a dialog's field, empty it |
| Up, Down | scroll; with Shift, a page |
| Left, Right | scroll a wide page sideways; with Shift, a window's width |
| Space, Shift-Space | a page down, up |
| ClrHome, Shift-ClrHome | the top, the end |
| ^+ ^- ^0 | larger, smaller, as it was |
| ^C | copy the selection (else the page's text), the address, or a field's text |
| ^X, ^V | cut, paste (in the address or a field) |
| ^A | all the page's text; in the address, the whole of it, to type over |
| Tab, Shift-Tab | the page's next field (or the one before), then the address |
| Return | in a field: send its form |
| ^, | the Settings |
| F10 | the Hebrew keyboard, on and off (the Falcon's EWEB.PRG) |
| Insert | the context menu, from the keyboard (the Falcon's EWEB.PRG) |
| Help | this guide |
| ^W | EWeb's next window to the front |
| ^U | close the window in front (the last one: quit) |
| ^Q | quit |

Help > Keys shows the main keys in a box of their own.

## What EWeb shows

EWeb shows pages as their stylesheets lay them out: headings,
paragraphs, lists, tables, links, bold and italic, colours and
backgrounds, borders, pictures, boxes and pictures floated beside the
text, pictures in the background of a page or a box, positioned
boxes (one over another as the page asks), tables (cells over several rows and columns, borders that
collapse into single lines), boxes in a line of text
(buttons, menus and cards: CSS's inline-block), flexible boxes and
grids (CSS flexbox and grid), forms, frames (see [Frames](#frames)),
Hebrew right to left (with its
numbers, English words and brackets the right way round). A line ends
at a space, or inside a word where it may: after a hyphen or a slash, at
a dash, between Chinese or Japanese characters, and at a soft hyphen,
which then shows as a hyphen at the line's end. Translucent
colours and see-through boxes (CSS's opacity) are mixed with what is
under them, as near as your screen's colours allow: with 16 colours or
fewer a faint tint may not show, and but for true colour a see-through
picture is drawn as a fine pattern. What a page hides with no opacity
at all isn't drawn, though its links still work (unless the page lets
clicks through it to what is under it). What a page would fade in with
an animation, or as you scroll to it (AOS, Webflow, pictures loaded as
you scroll), is shown, but other text a page's script would show may
stay hidden while scripts are off. Colour gradients (CSS's linear,
radial and conic ones) are drawn, smooth in true colour and in a fine
pattern of the screen's colours otherwise. The ST edition, short of
memory, draws those that run straight down or across in the screen's
own colours (in greys on a monochrome screen, in a few bands with 4 or
16 colours) and any other in its colours' average. A gradient painted
through text, a shadow or an outline, which EWeb doesn't draw, shows
the text in their colour. Of a background in several layers EWeb draws
the top one. Icons from Font Awesome 4.7, the icon font many sites use
(a phpBB forum's buttons, menus and topic lists), are in EWeb's fonts and
drawn in the text's colour and size (the ST edition shows only the
commonest, as characters its fonts have). Older pages that centre their tables and boxes with
`<center>` or `align` show them centred (or at the right) as they were
meant, with pictures beside or within the text where `align` puts them.
It doesn't yet show:

- AVIF pictures, and WebP ones of more than about a megapixel (EWeb
  asks servers for JPEG, PNG and GIF, which most send then; of a
  picture offered in several forms and sizes it takes a JPEG, PNG or
  GIF one at the size the screen needs), animated WebP, and the
  writing in an SVG drawing
- what a page's JavaScript makes, unless you let that site's scripts
  run (see [Pages made by scripts](#pages-made-by-scripts)); without
  them EWeb shows the page's `<noscript>` parts, as browsers do with
  scripts off

Sites made for small screens and for text, such as FrogFind, 68k.news,
Wikipedia and many blogs, read well.

A page's styles for printing, and those a site keeps for screens wider
or narrower than the window, are left out (EWeb doesn't fetch them).
When you make the window wider or narrower, a page made for several
sizes takes the styles it has for the new one, fetching them then if
they hadn't come yet (the mouse is busy meanwhile); what you typed into
its fields stays.

## Pages made by scripts

**On the Falcon itself:** `EWEB.PRG` runs a little JavaScript, on a
Falcon or TT with an FPU (a 68881 or 68882, as on the DFB1). Settings >
Scripts says where, by three buttons under "Run pages' scripts":

- **Chosen sites**, the sites you choose (as it starts): open one of a site's
  pages and pick Options > Run this site's scripts (ticked while they
  run); the page comes again with its scripts. Pick it again to turn
  them off.
- **Every site**:
  Options > Run this site's scripts, unticked, leaves a site out. A site
  whose scripts are too much for EWeb (below) is left out until you quit
  EWeb, so its pages aren't made twice; picking the menu item tries it
  again.
- **Off**: on no site; Options > Run this site's scripts then says
  "Pages' scripts are off on every site: Settings > Scripts turns them
  on."

When a page whose site isn't chosen looks empty without its scripts, or
says it needs JavaScript, the status line at the foot of the window says
"This page needs its scripts: click here to run this site's scripts."
A click on it does what Options > Run this site's scripts does.

Scripts cost a Falcon time: a page with scripts shows once they have
come and run, and EWeb starts its JavaScript for each such page (about
a second on a 50 MHz 68030). On every site, pages that need no scripts
but bring them anyway are slower than with scripts off. EWeb remembers
the setting and the sites in `EWEB.INF`.

It is made for the small scripts pages use for menus, tabs, form checks,
a message or a question (`alert` and `confirm` are EWeb's alerts,
`prompt` a small dialog): clicks, typing in a form, timers, the page
changed and laid out again, `fetch`, and the site's cookies (except
those it marks as not for scripts, HttpOnly). Each page may bring 200 KB of script
and run for 5 seconds as it opens (2 seconds for each click or timer
after); a page whose scripts take more is shown as if they were off,
with its `<noscript>` parts, and the status line says so. Big sites
built of scripts (web apps, frameworks) are too much for a 68030: for
those, use the Gateway's browser (below). On a 68060 they run from
`EWEBJS60.OVL`, and the FireBee's package has its own `EWEB.PRG` and
`EWEBJS.OVL`, built for the ColdFire. The ST edition runs no scripts and
has no such menu item; on a Falcon without an FPU, picking it says
"JavaScript needs an FPU (a 68881 or 68882)", and pages are shown as
with scripts off.

With the Gateway set up for it (`aera-gateway` with its browser, on
the Gateway) and in use (its address in Settings > Gateway, and on a Falcon or
TT the Direct connection off), two things in the View menu use the Gateway's own web
browser:

- **Through the Gateway's browser:** each page is opened by the browser on
  the Gateway, its scripts run there, and EWeb shows the page as it then
  stands: a snapshot. Links and forms work as on any page: a form you fill
  in (a login, a search) is sent by the Gateway's browser itself, from the
  site's page, and EWeb's cookies for the site go with each page. The
  status bar says "a snapshot from the Gateway's browser". A button or menu
  that the site's scripts work, such as a forum's Quick links, a tab or a
  "More" button, is pressed in the Gateway's browser when you click it in
  EWeb, and only what it changed comes back into the page (AERA-Gateway
  1.80 or later; with 1.98 or later only the part that changed, not the
  whole page, so a press is quicker). A login made
  through it stays in the Gateway's browser until you
  sign out of the site or the Gateway's browser profile is cleared. Turn
  it off for pages that don't need it: they come quicker straight from
  their servers.
- **Live view:** the Gateway's browser's screen as a picture, with the page
  shown in EWeb opened there. The Gateway lays the page out as wide as EWeb's
  window, and the picture is three of its screens tall: scroll through it
  in EWeb as through any page; Page down in the row of buttons brings the
  next three. The Gateway sends it ready for your screen, so the Atari has
  nothing to decode (AERA-Gateway 1.17 or later). A click on the picture is a click there;
  type into the field under it and press Type (or Type and Enter), or use
  the buttons for keys, scrolling and Back. When a field in the Gateway's
  browser has the keyboard, what you type goes straight to it, and the
  status line shows "Typing into the Gateway's browser:" and the
  letters; **Esc** ends it for that page ("Typing into the Gateway's
  browser ended."). For what a snapshot can't
  do: a login made by scripts, a cookie question, a puzzle. "As a page"
  brings what the Gateway's browser shows back as a page in EWeb.

## Secure sites

With a Direct connection (Options > Direct connection, on unless you
turn it off) EWeb opens `https://` pages itself, on a Falcon, a TT or any Atari with a 68020 or better: the
68030 (and a Falcon's DSP) do the TLS handshake, checked against the root certificates in `CACERT.PEM` (and
`ROOTS.DAT`, the same read ahead of time). The first visit to a site
takes a few seconds; later ones are quicker, as EWeb remembers what it
checked (`SIGS.DAT`).

Without a Direct connection, and always in the ST edition, pages come through
the Gateway: the AERA Gateway's web service in your
home (set up as below), whose address you type in Settings > Gateway. The Gateway makes the secure connection (TLS 1.3 too) and
hands the page over your home network. It also makes each picture as the
page can show it: one wider than the page comes made smaller, and WebP,
AVIF and the like come as JPEG or PNG (the Gateway needs `python3-pil`, which
`aera-gateway install web` adds). A photo of a megabyte comes as a few
dozen kilobytes, and the Falcon decodes far less. When the Gateway
can, it makes each picture ready for your screen too, in its own colours
and at the size the page shows it, exactly as EWeb would have made it:
EWeb takes them so whenever the gateway is on (a photo in a moment
instead of seconds on a Falcon, half a minute on an ST). After you change
the screen's colours, pictures come again from the Gateway. `PENS=0` in
`EWEB.INF` turns it off (the Atari then decodes the Gateway's JPEGs), `PENS=-1`
takes them only when that is quicker than the Falcon's DSP. With neither, EWeb
says so when you open a secure page, and the page shown stays.

The status bar says how a secure page came.

### Setting up the Gateway

How to set up the AERA Gateway, and what it runs on, is on
[its page](https://github.com/whomper/AERA-Gateway). For **Through the Gateway's
browser** and **Live view** (see [Pages made by scripts](#pages-made-by-scripts)),
set it up with `--browser`. To check it, open `http://GATEWAY_IP:8280/` in EWeb
before EWeb goes through it (or with a Direct connection): it says webgate is
running.

Then in EWeb: **Settings > Gateway**, the Gateway's address (`GATEWAY_IP`), port `8280`; on a Falcon or TT, untick Direct connection there too,
or pages still come straight from their servers.

## Settings

Options > Settings (^,) has five pages: General, Look, Gateway, Scripts
and Translate (General, Look and Gateway in the ST edition). Under
MiNT or MagiC, it and EWeb's other dialogs open in windows of their
own, which you can move by their title bars and close with their
closers, as other programs' there; its alerts are the system's own.
In a dialog, **Esc** empties the field the cursor is in, as GEM's
dialogs do, and **Undo** (or Cancel) closes it with nothing changed.
A number typed out of its range is refused with an alert that says what
to type, on its page. Dialogs and alerts have the 3D look wherever the
system has one (TOS 4, MagiC, XaAES, EmuTOS 1.4 on a Falcon).

**General**

- *Words typed in the address go to:* the address words typed in the
  address bar (not an address) are sent to, `%s` standing for the
  words; left empty, they go nowhere. DuckDuckGo Lite as it comes;
  FrogFind (`http://frogfind.com/?q=%s`) is made for vintage computers.
- *Disk cache:* its size in MB, 0 for none, 512 at most (32 as it comes
  with TT RAM, else 2). *Write it to the disk only at quit* holds what
  comes in memory and writes it once, when EWeb quits; off, it is
  written a little at a time while EWeb is idle.
- *Pictures on the DSP* (`EWEB.PRG`): a Falcon's DSP decodes JPEGs and
  dithers pictures to the screen's colours, about eight times as quick
  as the 68030 alone.
- *Use the system file selector* (`EWEB.PRG`): files are saved through the system's
  file selector, not the family's save dialog.
- *Cookie jar* (`EWEB.PRG`): the room for the cookies that last, in KB,
  64 to 1024 (192 as it comes); when it is full, the least used go first.
- *TT RAM left for others* (only where there is TT RAM): the per cent of
  the TT RAM EWeb leaves for other programs, 0 to 90 (50 as it comes);
  the rest keeps pages for Back and Forward, and pictures.

**Look**

- *Show pages' pictures:* off, only what each picture is (its words) is
  shown, for a slow line (as View > Show pictures).
- *Text size:* per cent, 50 to 200 (as View > Larger text and Smaller
  text).
- *EWeb's own colours in 256 colours:* while EWeb runs, a colour cube
  and greys with the pale tints pages and pictures need (the system's
  first 16 stay, and its own come back when EWeb quits); off, the
  system's colours as they are.
- *Narrow letters for pages made for Arial* (`EWEB.PRG`): those pages in
  DejaVu Sans Condensed, Arial's widths; off, in DejaVu Sans.

**Gateway**

- *Direct connection:* secure pages made on the Atari itself (as
  Options > Direct connection), with TLS on a 68020 or better. It needs
  `CACERT.PEM` next to `EWEB.PRG`, and a Falcon or a TT; the ST edition
  has no TLS of its own, so its secure pages always come through the
  Gateway.
- *Check certificates on the DSP:* the DSP does the secure connections'
  arithmetic (a Falcon's).
- *Through the Gateway:* the Gateway's *Address* and *Port* (8280). Pages
  come through the Gateway when the Direct connection is off, and the
  Gateway makes the secure connection itself (TLS 1.3 too). On the
  Gateway it is installed with `aera-gateway install web`.

`Write a log` is in the Options menu (`EWEB.LOG` beside the program: each
connection, a secure one's handshake step by step, and where EWeb waited
longest).

**Scripts** (`EWEB.PRG`)

- *Run pages' scripts (JavaScript):* Off, Chosen sites (the sites you
  choose with Options > Run this site's scripts, which also leaves one
  out) or Every site. On every site, a site whose scripts are too much
  for EWeb is left out until EWeb quits. On an Atari with no FPU (68881,
  68882) the choices are greyed: its pages are shown without scripts
  (see [Pages made by scripts](#pages-made-by-scripts)).

**Translate** (`EWEB.PRG`)

- *Translate pages* (as View > Translate), *Translate into* a language,
  and *Languages...* to choose which are offered. Pages are translated
  on the Gateway (the Gateway page's address), where its translation is
  installed with `aera-gateway install translate`; they are kept in its
  memory only.

The search address, the gateway's address and the answer to a page's
question (a script's `prompt`) can be longer than their fields (255, 63
and 255 characters): the field moves along with the cursor (Shift+left
and right: to the start and the end; ^C and ^X copy or cut the whole
text, ^V puts the clipboard's text in at the cursor).

EWeb keeps its settings in `EWEB.INF`, in the boot drive's root (with
`FOLDER=` naming EWeb's folder, which the accessory reads too), with a note
above each and an empty line after it. A setting you change is saved
there at once; where the window was, when you quit:

- `HOME=` the start page (empty: EWeb's own)
- `SEARCH=` where words typed in the address go, `%s` for the words
  (DuckDuckGo Lite, as it starts: `https://lite.duckduckgo.com/lite/?q=%s`;
  FrogFind: `http://frogfind.com/?q=%s`)
- `ZOOM=` the size of the text, per cent (50 to 200)
- `FALCON=` 1 for a Direct connection (secure pages on this Atari), 0 for the
  Gateway
- `DSP=` 1 to let the DSP do the secure connections' arithmetic
- `PICTURES=` 1 to show pictures, 0 for what they are instead (View >
  Show pictures)
- `PICDSP=` 1 to let a Falcon's DSP decode JPEGs and dither pictures
  to the screen's colours (each about eight times as quick on a stock
  Falcon), 0 for the 68030 alone
- `NARROW=` 1 to show pages made for Arial in narrow letters of its
  widths (DejaVu Sans Condensed), 0 for DejaVu Sans (Settings > General)
- `SYSFSEL=` 1 to save files through the system's file selector, 0 (as
  it starts) through the family's save dialog (Settings > General)
- `PALETTE=` in 256 colours, 1 for EWeb's own colours while it runs
  (a colour cube and greys, with the pale tints pages' backgrounds and
  pictures need; the system's first 16 stay, and its own come back when
  EWeb quits), 0 for the system's as they are (another program's
  pictures beside EWeb's keep their colours)
- `LOG=` 1 for `EWEB.LOG` next to `EWEB.PRG`: each connection, a secure
  one's handshake step by step, and where EWeb waited longest (never an
  address's query, a cookie or what was typed in a form); written once a
  page and its pictures have come. 0 (as it starts) for none; Options >
  Write a log turns it on and off
- `PENS=` through the Gateway, pictures made ready for your screen on
  the Gateway: 1 always, -1 only when that is quicker than the DSP, 0 never
  (the Atari decodes them)
- `GATE=` the Gateway's address: without a Direct connection every page comes
  through the Gateway, which makes the secure connection itself (TLS 1.3 too)
- `GATEPORT=` its port (8280)
- `SNAPSHOT=` 1 for pages through the Gateway's browser (View > Through the
  Gateway's browser), 0 for pages as their servers send them
- `TRANSLATE=` 1 translates pages on the Gateway (View > Translate), 0 (as it
  starts) shows them as they come
- `TRANSLATETO=` the language they are translated into (`en`; Settings >
  Translate)
- `TRANSLATEPORT=` the port of the Gateway's translation service, in the
  file only when it isn't 8480
- `COOKIEKB=` the cookie jar's size, KB, 64 to 1024 (192 as it comes;
  Settings > General)
- `TTLEAVE=` the per cent of the TT RAM left for other programs, 0 to 90
  (50 as it comes; Settings > General)
- `WIDE=` the sites laid out as on a desktop's wide screen (View >
  Desktop width), their names with spaces between
- `FOLDER=` EWeb's folder, with `EWEB.PRG` and its files (EWEB.PRG writes
  it; the accessory finds its files there)
- `RESUME=` the page EWeb was on when it ended for EPlay or EVideo, and
  its place: opened again when you come back
- `HEAPKB=` the accessory's memory in TT RAM, KB (EWeb doesn't write it;
  without it, the TT RAM but the share `TTLEAVE=` leaves)
- `TRACKERS=` 0 (as it starts) leaves out what a page asks of known
  trackers (Google Tag Manager, Google Analytics): their scripts,
  pictures and frames aren't fetched; 1 fetches them too. A page you
  open yourself is always fetched
- `RUNSCRIPTS=` pages' scripts: 0 on no site, 1 on the sites in
  `SCRIPTS=`, 2 on every site but those in `NOSCRIPTS=` (Settings >
  Scripts)
- `SCRIPTS=` the sites whose scripts run, their names with spaces
  between (`file` for pages on your disks)
- `NOSCRIPTS=` on every site, the sites whose scripts don't run
- `CACHE=` the disk cache's size, MB, 0 for none (Settings > General);
  not in the file until you change it, and till then 32 with TT RAM,
  else 2
- `CACHEQUIT=` 1: the cache written to the disk only when EWeb quits;
  0: a little at a time while EWeb is idle (Settings > General)
- `WINDOW=` where the window was

## When something goes wrong

- **"EWeb can't open this page"** with the reason: the address is wrong,
  the site is down, or the network isn't there (is STinG loaded?).
  ^R tries again
- **TOS says there isn't enough memory for EWEBST.PRG**: the ST edition
  needs 4 MB
- **"Google wants JavaScript that EWeb doesn't run"**: Google's search
  shows its results only to browsers that first run a check of its own,
  which EWeb's little JavaScript doesn't pass. The page has a link that
  searches for the same words with the search engine in Settings
  (DuckDuckGo Lite unless you chose another), which needs no JavaScript; words
  typed in the address go there too
- **"... is protected by Cloudflare"** (or **by Imperva**, as
  immobilienscout24.de): the site lets in only big browsers such as Chrome
  and Safari, after a check EWeb can't pass. Through the Gateway, tick
  **View > Through the Gateway's browser**: the AERA Gateway's browser
  (set up with `--browser`) then opens the site's pages for
  EWeb, and a form you fill in there (a login) is sent by it too. When the check wants a click, the page's
  **Live view** link shows the Gateway's browser's screen to tick it, then ^R
  loads the page. "Cloudflare stopped a form EWeb sent" means your
  Gateway is older and sends forms the plain way: update it, or log in through **View > Live
  view**, on the Gateway's browser's own screen. The page also links to the
  Internet Archive's copy, if it has one
- **A YouTube video's page** shows a page of EWeb's own with its title, its
  picture and what it says of itself: YouTube's own page is made by scripts
  far too big for EWeb. **Play in EVideo** hands the video to EVideo, which
  plays it on the Atari through the Gateway's video service (set in
  EVideo's Settings > Gateway). A running EVideo gets it at once; else EWeb
  starts `EVIDEO.PRG` as it starts EPlay (below): beside EWeb under MiNT or
  MagiC, in EWeb's place on plain TOS, and EWeb comes back at the page when
  you quit EVideo. With the Gateway, **Watch it in live view** shows the
  Gateway's browser playing it (not in the ST edition)
- **A Google Drive file's link** shows a page of EWeb's own with the
  file's name, its size and **Download**: Drive's own page is made by a script far
  too big for EWeb. A file shared with anyone downloads at once; a very
  big one first asks whether to download it without Google's virus check
- **A shared folder's link** (Google Drive, Dropbox, Box, iCloud Drive)
  shows a page of EWeb's own, as dark as the home page: each file with its
  type, name, size, the date it last changed and **Download**, each folder
  with **Open** (Drive gives a single file's size but not its date, Dropbox
  neither). Dropbox shows
  a folder's list only to its own scripts, so the page has **Download all**,
  every file in one ZIP file. A Box folder lists every file, page after
  page, without **Download all**. iCloud Drive gives the file only to its
  own scripts, so EWeb shows its name and says so (not in the ST edition)
- **A Bandcamp album's or track's page** shows a page of EWeb's own with
  the cover, the title, the artist and the tracks, each with **Play**, and
  **Play the album**: Bandcamp's own page is made by scripts far too big
  for EWeb. Play hands the tracks, from the one chosen on, to EPlay, which
  streams them as Bandcamp's own player does (128 kbit/s MP3). A running
  EPlay gets them at once; else EWeb starts it when the system finds
  `EPLAY.PRG` (where it looks for programs, or in EWeb's folder): beside
  EWeb under MiNT or MagiC, and on plain TOS, which runs one program at a
  time, in EWeb's place: EWeb ends and EPlay starts with the tracks (the
  accessory asks for EPlay to be started first). The list of tracks is
  `eweb.m3u` in EWeb's folder (not in the ST edition)
- **A page with audio on it** (a podcast's episodes, links to MP3 files, a
  player): a line at its top says how many tracks EPlay can play, with
  **Play in EPlay** for all of them from the first; a page that is an album
  (named so in its own data) shows as a page of EWeb's own, as a Bandcamp
  album does. A link to an MP3, WAV or AIFF file, or an .m3u playlist, has
  **Play in EPlay** in its menu (the right button). Audio in other forms
  (Ogg, FLAC, AAC and the like) isn't counted in. A page on the disk with
  links to audio files on the disk works the same way: EPlay gets their
  paths (not in the ST edition)
- **"EWeb's fonts are missing"**: put `EWEB.FNT` next to `EWEB.PRG`
- **A secure site fails**: check that `TLS.OVL`, `CACERT.PEM` and
  `ROOTS.DAT` are next to `EWEB.PRG`, and the Atari's clock is right;
  if it still fails, tick Options > Write a log, open the page again and
  send `EWEB.LOG` (next to `EWEB.PRG`) with the bug report
- **EWeb crashed**: next time it starts, it offers to show `CRASH.LOG`;
  please send it with a bug report on EWeb's GitHub page
  (github.com/whomper/EWeb/issues)

## About EWeb

EWeb is made by AERA | Erez Yaary, free software under the GNU GPL,
version 2 or later: github.com/whomper/EWeb. Its fonts are drawn from
DejaVu, and its icons from Font Awesome 4.7 (SIL OFL 1.1); its character set tables are NetSurf's libparserutils (MIT), its
GIF decoder NetSurf's libnsgif (MIT), its JPEG decoder libjpeg-turbo (the
IJG's and BSD licences; ChaN's TJpgDec in the ST edition), its secure
connections BearSSL (MIT), and its scripts QuickJS with musl's maths
(MIT). It belongs to the AERA family of Atari programs (ECal, EContact,
EMail, EFTP, EHypView, ClaudeST, EUpdate, EPlay, EVideo, EPDF) and looks
and works as they do. EWeb > About EWeb... says how EWeb reaches the web and whether it is
online, the screen mode, and the memory free.

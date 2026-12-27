' Prisma DS on a Roku: shows the screen of the game that the console sends (the top one
' or, with a button, the touch one) over the home network. The rules of the conversation are in PrismaTv.h
' (projects/ds/prisma-ds.patch). Plays no sound: that stays on the console.
'
' Left or right change the screen, OK the size, * shows the numbers, Back leaves.

sub Main()
    app = {
        port: CreateObject("roMessagePort")
        spanish: Left(CreateObject("roDeviceInfo").GetCurrentLocale(), 2) = "es"
        clock: CreateObject("roTimespan")
        size: 0
        numbers: false
        picture: invalid
        dirty: true
        dots: 0
        note: ""
        notice: ""     ' what is said over the picture: "pause", "home", "closed" or nothing
        since: 0
        last: invalid  ' the last picture of a game that closed
        ended: -100000
    }
    app.clock.Mark()
    app.screen = CreateObject("roScreen", true, 1280, 720)
    app.screen.SetMessagePort(app.port)
    app.screen.SetAlphaEnable(true)
    fonts = CreateObject("roFontRegistry")
    app.big = fonts.GetDefaultFont(44, true, false)
    app.small = fonts.GetDefaultFont(26, false, false)
    app.manager = CreateObject("roAppManager")
    app.ring = CreateObject("roBitmap", "pkg:/images/ring.png")
    app.home = CreateObject("roBitmap", "pkg:/images/home.png")
    app.off = CreateObject("roBitmap", "pkg:/images/off.png")

    ' One place for what arrives: receive() writes over it and never makes it grow.
    app.data = CreateObject("roByteArray")
    app.data[262143] = 0
    Forget(app)
    OpenAsk(app)

    awake = 0
    asked = -5000
    drawn = -5000
    while true
        wait_ms = 100
        if app.tcp <> invalid then wait_ms = 5
        if app.line.Count() > 0 ' until the moment of the next one
            wait_ms = int(app.line[0].due - app.clock.TotalMilliseconds()) - 3
            if wait_ms > 5 then wait_ms = 5
            if wait_ms < 1 then wait_ms = 1
        end if
        message = wait(wait_ms, app.port)
        while message <> invalid
            if type(message) = "roUniversalControlEvent"
                key = message.GetInt()
                if key = 0 then return
                if key = 6 then app.size = (app.size + 1) mod 3
                if (key = 4 or key = 5) and app.tcp <> invalid then app.tcp.SendStr("S")
                if key = 10 then app.numbers = not app.numbers
                if key < 100 then app.dirty = true
            end if
            message = app.port.GetMessage()
        end while
        now = app.clock.TotalMilliseconds()

        if app.tcp = invalid
            Listen(app)
            if app.tcp = invalid and now - asked > 1000
                asked = now
                Ask(app)
            end if
        else
            Read(app, now)
            if app.linked and app.known
                ' The console says something several times a second: silence is that
                ' the game stopped where it was, with HOME. The connection stays.
                if now - app.heard > 1300 and app.notice <> "home"
                    app.called = -1
                    Say(app, "home", now)
                end if
                if app.notice = "home" then StillThere(app, now)
            else if app.linked and now - app.heard > 3000
                app.note = app.note + "   R" + app.tcp.GetCountRcvBuf().ToStr() + "/" + app.have.ToStr() + "   E" + app.tcp.Status().ToStr()
                Forget(app)
            end if
        end if

        if app.line.Count() > 0 then ShowNext(app)
        if app.tcp <> invalid and now - app.second >= 1000 then EachSecond(app, now)

        if app.notice = "closed" and now - app.ended > 5000
            app.last = invalid
            Say(app, "", now)
        end if
        if app.notice <> ""
            if now - drawn >= 40
                drawn = now
                DrawNotice(app, now)
            end if
        else if app.picture <> invalid
            if app.dirty
                DrawPicture(app)
                app.dirty = false
            end if
        else if now - drawn > 500 or app.dirty
            drawn = now
            app.dirty = false
            DrawWaiting(app)
        end if

        ' No screen saver in the middle of a game; yes after minutes of a pause.
        if now - awake > 30000 and (app.notice = "" or now - app.since < 300000)
            awake = now
            app.manager.UpdateLastKeyPressTime()
        end if
    end while
end sub

' No console: back to looking for one.
sub Forget(app as object)
    if app.DoesExist("picture") and app.picture <> invalid
        app.last = app.picture ' it stays behind some words for a moment
        app.ended = app.clock.TotalMilliseconds()
        Say(app, "closed", app.ended)
    else if app.notice <> "closed"
        app.notice = ""
    end if
    if app.DoesExist("tcp") and app.tcp <> invalid then app.tcp.Close()
    app.tcp = invalid
    app.linked = false
    app.have = 0
    app.need = 8
    app.skipped = 0
    app.known = false ' this console says how the game is
    app.mood = 0
    app.called = 0
    app.asked = 0
    app.exact = false
    app.picture = invalid
    ' The even pace (see the page, projects/ds/page): each picture has its moment,
    ' that of the ones that came quickest plus what covers the usual delays.
    app.line = []
    app.number = 0
    app.lead = 20.0
    app.quick = [] ' of each half second: the least and the most a picture took
    app.half = -1
    app.last_o = 0.0
    app.last_shown = 0
    app.gap = 0
    app.came = 0
    app.lost = 0
    app.late = 0
    app.worst = 0
    app.dirty = true
    app.heard = 0
    app.file = 0
    app.count = 0
    app.second = 0
    app.rate = 0
    app.weight = 0
    app.effort = 0
end sub

sub OpenAsk(app as object)
    app.udp = CreateObject("roDatagramSocket")
    app.udp.SetMessagePort(app.port)
    here = CreateObject("roSocketAddress")
    here.SetPort(8792)
    app.udp.SetAddress(here)
    app.udp.SetBroadcast(true)
    app.udp.NotifyReadable(true)
    everyone = CreateObject("roSocketAddress")
    everyone.SetAddress("255.255.255.255:8791")
    app.udp.SetSendToAddress(everyone)
end sub

sub Ask(app as object)
    app.udp.SendStr("PRISMA-DS?")
    app.dots = (app.dots + 1) mod 4
end sub

sub Listen(app as object)
    ' Everything that has arrived; only the last one counts.
    from = invalid
    while app.udp.IsReadable()
        text = app.udp.ReceiveStr(64)
        if Len(text) = 0 then exit while
        if Left(text, 10) = "PRISMA-DS1" then from = app.udp.GetReceivedFromAddress()
    end while
    if from = invalid then return
    there = CreateObject("roSocketAddress")
    there.SetAddress(from.GetHostName() + ":8790")
    if not there.IsAddressValid() then return
    app.note = there.GetHostName()
    tcp = CreateObject("roStreamSocket")
    tcp.SetSendToAddress(there)
    ' On a real Roku a connection that is given its port first never says that
    ' it is ready. The console has just answered: this takes an instant.
    tcp.Connect()
    if not tcp.IsConnected()
        app.note = app.note + "   E" + tcp.Status().ToStr()
        tcp.Close()
        return
    end if
    tcp.SetNoDelay(true)
    tcp.SetMessagePort(app.port)
    tcp.NotifyReadable(true)
    tcp.SetRcvBuf(262144)
    app.tcp = tcp
    app.linked = true
    app.heard = app.clock.TotalMilliseconds()
    sent = tcp.SendStr("PNNNNNN") ' P: PNG too. N, a few ahead: the network does not deliver them evenly
    app.note = app.note + "   S" + sent.ToStr()
    info = CreateObject("roDeviceInfo")
    Tell(app, "roku " + info.GetModel() + " " + info.GetConnectionType())
end sub

' Takes what has arrived. A complete picture is drawn at once.
sub Read(app as object, now as integer)
    while app.linked and (app.tcp.IsReadable() or app.tcp.GetCountRcvBuf() > 0)
        got = app.tcp.Receive(app.data, app.have, app.need - app.have)
        if got <= 0
            if got = 0 or not app.tcp.eOK() then Forget(app) ' the console closed it
            return
        end if
        app.heard = now
        app.have = app.have + got
        if app.have = app.need
            if app.need = 8
                d = app.data
                length = d[4] + d[5] * 256 + d[6] * 65536
                if d[0] <> 80 or d[1] <> 68 or length > 262000
                    Forget(app)
                    return
                end if
                if length = 0
                    app.have = 0
                    app.tcp.SendStr("K")
                    if d[7] >= 16
                        app.known = true
                        app.mood = d[7] - 16
                    end if
                    if app.mood = 1
                        Say(app, "pause", now)
                    else if app.mood = 0 and app.known
                        app.last = invalid
                        Say(app, "", now)
                    end if
                else
                    app.need = 8 + length
                    app.tcp.SendStr("N") ' the next one can start
                end if
            else
                length = app.need - 8
                app.have = 0
                app.need = 8
                ' With four more here already, this one is old.
                if app.tcp.GetCountRcvBuf() < length * 4 or app.skipped > 1
                    app.skipped = 0
                    Show(app, length)
                    return ' the remote control, too, gets its turn
                end if
                app.skipped = app.skipped + 1
                app.lost = app.lost + 1
            end if
        end if
    end while
end sub

sub Show(app as object, length as integer)
    start = app.clock.TotalMilliseconds()
    ' A Roku only opens pictures from a file; tmp: is memory.
    app.file = (app.file + 1) mod 6
    ending = ".jpg"
    if app.data[2] = 2 then ending = ".png" ' without any loss
    app.exact = app.data[2] = 2
    name = "tmp:/picture" + app.file.ToStr() + ending
    if not app.data.WriteFile(name, 8, length) then return
    bitmap = CreateObject("roBitmap", name)
    if bitmap = invalid then return
    now = app.clock.TotalMilliseconds()
    app.effort = now - start
    if app.effort > app.worst then app.worst = app.effort
    app.weight = length
    app.came = app.came + 1

    jump = app.data[7] - (app.number mod 256)
    if jump < 0 then jump = jump + 256
    app.number = app.number + jump
    o = start - app.number * 16.7151
    if Abs(o - app.last_o) > 250 then app.quick = [] ' it was paused, or another game
    app.last_o = o
    half = int(start / 500)
    if app.quick.Count() = 0 or half <> app.half
        app.half = half
        app.quick.Push({least: o, most: o})
        if app.quick.Count() > 5 then app.quick.Shift()
    end if
    q = app.quick[app.quick.Count() - 1]
    if o < q.least then q.least = o
    if o > q.most then q.most = o
    base = o
    most = o
    for each q in app.quick
        if q.least < base then base = q.least
        if q.most > most then most = q.most
    end for
    want = most - base + 4
    if want < 8 then want = 8
    if want > 55 then want = 55
    if want > app.lead then app.lead = app.lead + (want - app.lead) * 0.3 else app.lead = app.lead + (want - app.lead) * 0.01
    app.line.Push({picture: bitmap, due: base + app.number * 16.7151 + app.lead})
    ShowNext(app)
end sub

' The one whose moment has come, if any.
sub ShowNext(app as object)
    now = app.clock.TotalMilliseconds()
    pick = invalid
    while app.line.Count() > 0
        if app.line[0].due > now + 4 and app.line.Count() < 6 then exit while
        if pick <> invalid then app.lost = app.lost + 1
        pick = app.line.Shift()
    end while
    if pick = invalid then return
    if now - pick.due > 17 then app.late = app.late + 1
    app.picture = pick.picture
    app.last = invalid
    if app.mood = 0 then Say(app, "", now)
    if app.notice <> "" then return
    DrawPicture(app)
    app.dirty = false
    app.count = app.count + 1
    if app.last_shown > 0 and now - app.last_shown < 2000 and now - app.last_shown > app.gap then app.gap = now - app.last_shown
    app.last_shown = now
end sub

' Once a second: how it goes, for the numbers on the screen and the console's record.
sub EachSecond(app as object, now as integer)
    if app.picture <> invalid and app.notice <> "home" ' there nobody reads it
        app.rate = app.count
        Tell(app, app.count.ToStr() + " shown of " + app.came.ToStr() + ", gap " + app.gap.ToStr() + " ms, wait " + int(app.lead).ToStr() + " ms, lost " + app.lost.ToStr() + ", late " + app.late.ToStr() + ", open " + app.worst.ToStr() + " ms")
    end if
    app.second = now
    app.count = 0
    app.came = 0
    app.gap = 0
    app.lost = 0
    app.late = 0
    app.worst = 0
end sub

' In small letters: an older console would take some capitals for orders.
sub Tell(app as object, text as string)
    if app.tcp <> invalid then app.tcp.SendStr("R" + LCase(text) + Chr(10))
end sub

sub DrawPicture(app as object)
    PaintPicture(app, app.picture)
    if app.numbers
        text = app.rate.ToStr() + " fps   " + int(app.weight / 1024).ToStr() + " KB   " + app.effort.ToStr() + " ms   +" + int(app.lead).ToStr()
        if app.exact then text = text + "   PNG"
        app.screen.DrawRect(24, 24, 520, 48, &h000000B0)
        app.screen.DrawText(text, 40, 34, &hFFFFFFFF, app.small)
    end if
    app.screen.SwapBuffers()
end sub

sub PaintPicture(app as object, picture as object)
    across = 3.75 ' 960 x 720: the shape of the DS, all the height
    down = 3.75
    smooth = 1
    if app.size = 1
        across = 5.0 ' the whole TV
    else if app.size = 2
        across = 3.0 ' each pixel three by three
        down = 3.0
        smooth = 0
    end if
    region = CreateObject("roRegion", picture, 0, 0, 256, 192)
    region.SetScaleMode(smooth)
    app.screen.Clear(&h000000FF)
    app.screen.DrawScaledObject(int((1280 - 256 * across) / 2), int((720 - 192 * down) / 2), across, down, region)
end sub

sub Say(app as object, notice as string, now as integer)
    if app.notice = notice then return
    app.notice = notice
    app.since = now
    app.dirty = true
end sub

' At HOME, with the connection quiet. If the console calls for TVs and this
' connection goes on without a word, it was lost (the console slept): a new one.
sub StillThere(app as object, now as integer)
    while app.udp.IsReadable()
        text = app.udp.ReceiveStr(64)
        if Len(text) = 0 then exit while
        if Left(text, 10) = "PRISMA-DS1" and app.called = 0 then app.called = now
    end while
    if app.called = -1 then app.called = 0 ' those from before HOME do not count
    if now - app.asked > 1000 ' closed from HOME: then this has nobody to go to
        app.asked = now
        app.tcp.SendStr("K")
        if not app.tcp.IsConnected() or not (app.tcp.eOK() or app.tcp.eSuccess() or app.tcp.eWouldBlock())
            Forget(app)
            return
        end if
    end if
    if (app.called > 0 and now - app.called > 1500) or now - app.heard > 900000
        app.picture = invalid
        Forget(app)
    end if
end sub

' The picture, dark, and over it what happens, moving.
sub DrawNotice(app as object, now as integer)
    under = app.picture
    if under = invalid then under = app.last
    if under <> invalid then PaintPicture(app, under) else app.screen.Clear(&h0E0B1FFF)
    age = now - app.since
    dark = age / 400
    if dark > 1 then dark = 1
    app.screen.DrawRect(0, 0, 1280, 720, &h0E0B1F00 + int(200 * dark))

    middle = 290
    if app.notice <> "closed" ' two waves that open and go out
        for wave = 0 to 1
            part = ((age + wave * 1400) mod 2800) / 2800
            shown = 1 - part
            if part < 0.25 then shown = part * 3
            size = 0.5 + part * 0.75
            half = int(128 * size)
            app.screen.DrawScaledObject(640 - half, middle - half, size, size, app.ring, &hFFFFFF00 + int(190 * shown))
        end for
    end if
    title = ""
    words = ""
    if app.notice = "pause"
        for bar = 0 to 1
            tall = int(84 + 16 * Sin(age / 225 - bar * 1.6))
            app.screen.DrawRect(604 + bar * 44, middle - int(tall / 2), 28, tall, &hC9A6FFFF)
        end for
        title = "Game paused"
        words = "Its menu is open on the console."
        if app.spanish
            title = "Juego en pausa"
            words = "El menú está abierto en la consola."
        end if
    else if app.notice = "home"
        app.screen.DrawObject(560, middle - 80 + int(6 * Sin(age / 480)), app.home)
        title = "The console is at HOME"
        words = "Go back to the game and it goes on right here."
        if app.spanish
            title = "La consola está en HOME"
            words = "Vuelve al juego y seguirá aquí mismo."
        end if
    else
        app.screen.DrawObject(560, middle - 80, app.off)
        title = "Game closed"
        words = "Open another one and the TV will show it."
        if app.spanish
            title = "Juego cerrado"
            words = "Abre otro y la TV lo mostrará."
        end if
    end if
    app.screen.DrawText(title, int((1280 - app.big.GetOneLineWidth(title, 1280)) / 2), 440, &hFFFFFFFF, app.big)
    app.screen.DrawText(words, int((1280 - app.small.GetOneLineWidth(words, 1280)) / 2), 510, &hD3CDECFF, app.small)
    app.screen.SwapBuffers()
end sub

sub DrawWaiting(app as object)
    title = "Looking for the console"
    first = "Open a Nintendo DS game with Prisma HOME."
    second = "The console and the TV have to be on the same network."
    if app.spanish
        title = "Buscando la consola"
        first = "Abre un juego de Nintendo DS en Prisma HOME."
        second = "La consola y la TV deben estar en la misma red."
    end if
    if app.tcp <> invalid
        title = "Connecting"
        if app.spanish then title = "Conectando"
    end if
    app.screen.Clear(&h0E0B1FFF)
    left_edge = int((1280 - app.big.GetOneLineWidth(title + "...", 1280)) / 2)
    app.screen.DrawText(title + String(app.dots, "."), left_edge, 290, &hFFFFFFFF, app.big)
    y = 370
    for each line in [first, second]
        app.screen.DrawText(line, int((1280 - app.small.GetOneLineWidth(line, 1280)) / 2), y, &hB9B2D9FF, app.small)
        y = y + 42
    end for
    ' What happened the last time, small: it tells where to look if it fails.
    if app.note <> "" then app.screen.DrawText(app.note, 40, 670, &h6F6890FF, app.small)
    app.screen.SwapBuffers()
end sub

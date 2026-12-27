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
    }
    app.clock.Mark()
    app.screen = CreateObject("roScreen", true, 1280, 720)
    app.screen.SetMessagePort(app.port)
    app.screen.SetAlphaEnable(true)
    fonts = CreateObject("roFontRegistry")
    app.big = fonts.GetDefaultFont(44, true, false)
    app.small = fonts.GetDefaultFont(26, false, false)
    app.manager = CreateObject("roAppManager")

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
            if app.linked and now - app.heard > 3000
                app.note = app.note + "   R" + app.tcp.GetCountRcvBuf().ToStr() + "/" + app.have.ToStr() + "   E" + app.tcp.Status().ToStr()
                Forget(app)
            end if
        end if

        if app.picture <> invalid
            if app.dirty
                DrawPicture(app)
                app.dirty = false
            end if
        else if now - drawn > 500 or app.dirty
            drawn = now
            app.dirty = false
            DrawWaiting(app)
        end if

        if now - awake > 30000 ' no screen saver in the middle of a game
            awake = now
            app.manager.UpdateLastKeyPressTime()
        end if
    end while
end sub

' No console: back to looking for one.
sub Forget(app as object)
    if app.DoesExist("tcp") and app.tcp <> invalid then app.tcp.Close()
    app.tcp = invalid
    app.linked = false
    app.have = 0
    app.need = 8
    app.skipped = 0
    app.exact = false
    app.picture = invalid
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
    sent = tcp.SendStr("PNNNN") ' P: PNG too. N, a few ahead: the network does not deliver them evenly
    app.note = app.note + "   S" + sent.ToStr()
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
                else
                    app.need = 8 + length
                    app.tcp.SendStr("N") ' the next one can start
                end if
            else
                length = app.need - 8
                app.have = 0
                app.need = 8
                ' If the next one is already here whole, this one is old.
                if app.tcp.GetCountRcvBuf() < length * 1.5 or app.skipped > 1
                    app.skipped = 0
                    Show(app, length)
                    return ' the remote control, too, gets its turn
                end if
                app.skipped = app.skipped + 1
            end if
        end if
    end while
end sub

sub Show(app as object, length as integer)
    start = app.clock.TotalMilliseconds()
    ' A Roku only opens pictures from a file; tmp: is memory.
    app.file = (app.file + 1) mod 3
    ending = ".jpg"
    if app.data[2] = 2 then ending = ".png" ' without any loss
    app.exact = app.data[2] = 2
    name = "tmp:/picture" + app.file.ToStr() + ending
    if not app.data.WriteFile(name, 8, length) then return
    bitmap = CreateObject("roBitmap", name)
    if bitmap = invalid then return
    app.picture = bitmap
    DrawPicture(app)
    app.dirty = false
    now = app.clock.TotalMilliseconds()
    app.effort = now - start
    app.weight = length
    app.count = app.count + 1
    if now - app.second >= 1000
        app.rate = int(app.count * 1000 / (now - app.second) + 0.5)
        app.count = 0
        app.second = now
    end if
end sub

sub DrawPicture(app as object)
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
    region = CreateObject("roRegion", app.picture, 0, 0, 256, 192)
    region.SetScaleMode(smooth)
    app.screen.Clear(&h000000FF)
    app.screen.DrawScaledObject(int((1280 - 256 * across) / 2), int((720 - 192 * down) / 2), across, down, region)
    if app.numbers
        text = app.rate.ToStr() + " fps   " + int(app.weight / 1024).ToStr() + " KB   " + app.effort.ToStr() + " ms"
        if app.exact then text = text + "   PNG"
        app.screen.DrawRect(24, 24, 440, 48, &h000000B0)
        app.screen.DrawText(text, 40, 34, &hFFFFFFFF, app.small)
    end if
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

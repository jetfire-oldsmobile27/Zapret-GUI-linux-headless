const QSet<QString> kYoutubeDomains{
    QStringLiteral("googlevideo.com"), QStringLiteral("jnn-pa.googleapis.com"), QStringLiteral("wide-youtube.l.google.com"),
    QStringLiteral("youtu.be"), QStringLiteral("youtube-nocookie.com"), QStringLiteral("youtube-ui.l.google.com"),
    QStringLiteral("youtube.com"), QStringLiteral("youtubeembeddedplayer.googleapis.com"), QStringLiteral("youtubei.googleapis.com"),
    QStringLiteral("yt-video-upload.l.google.com"), QStringLiteral("yt3.ggpht.com"), QStringLiteral("yt4.ggpht.com"),
    QStringLiteral("ytimg.com"), QStringLiteral("ytimg.l.google.com"),
};

const QSet<QString> kDiscordDomains{
    QStringLiteral("dis.gd"), QStringLiteral("discord-activities.com"), QStringLiteral("discord-attachments-uploads-prd.storage.googleapis.com"),
    QStringLiteral("discord.app"), QStringLiteral("discord.co"), QStringLiteral("discord.com"),
    QStringLiteral("discord.design"), QStringLiteral("discord.dev"), QStringLiteral("discord.gg"),
    QStringLiteral("discord.gift"), QStringLiteral("discord.gifts"), QStringLiteral("discord.media"),
    QStringLiteral("discord.new"), QStringLiteral("discord.status"), QStringLiteral("discord.store"),
    QStringLiteral("discordactivities.com"), QStringLiteral("discordapp.com"), QStringLiteral("discordapp.net"),
    QStringLiteral("discordcdn.com"), QStringLiteral("discordmerch.com"), QStringLiteral("discordpartygames.com"),
    QStringLiteral("discordsays.com"), QStringLiteral("discordsez.com"), QStringLiteral("discordstatus.com"),
    QStringLiteral("dl.discordapp.net"), QStringLiteral("stable.dl2.discordapp.net"), QStringLiteral("updates.discord.com"),
};

const QSet<QString> kDiscordCoverDomains{
    QStringLiteral("cloudflare-ech.com"), QStringLiteral("cloudfront.net"), QStringLiteral("encryptedsni.com"),
};

const QSet<QString> kDiscordUpdateDomains{
    QStringLiteral("discord-attachments-uploads-prd.storage.googleapis.com"), QStringLiteral("dl.discordapp.net"), QStringLiteral("stable.dl2.discordapp.net"),
    QStringLiteral("updates.discord.com"),
};

const QSet<QString> kTelegramDomains{
    QStringLiteral("api.telegram.org"), QStringLiteral("cdn.telesco.pe"), QStringLiteral("cdn1.telesco.pe"),
    QStringLiteral("cdn2.telesco.pe"), QStringLiteral("cdn3.telesco.pe"), QStringLiteral("cdn4.telesco.pe"),
    QStringLiteral("cdn5.telesco.pe"), QStringLiteral("core.telegram.org"), QStringLiteral("kws2-1.web.telegram.org"),
    QStringLiteral("kws2.web.telegram.org"), QStringLiteral("kws4-1.web.telegram.org"), QStringLiteral("kws4.web.telegram.org"),
    QStringLiteral("my.telegram.org"), QStringLiteral("oauth.telegram.org"), QStringLiteral("t.me"),
    QStringLiteral("td.telegram.org"), QStringLiteral("telegram.dog"), QStringLiteral("telegram.me"),
    QStringLiteral("telegram.org"), QStringLiteral("telegram.space"), QStringLiteral("telesco.pe"),
    QStringLiteral("tg.dev"), QStringLiteral("venus-1.web.telegram.org"), QStringLiteral("venus.web.telegram.org"),
    QStringLiteral("vesta-1.web.telegram.org"), QStringLiteral("vesta.web.telegram.org"), QStringLiteral("web.telegram.org"),
    QStringLiteral("webk.telegram.org"), QStringLiteral("zws2-1.web.telegram.org"), QStringLiteral("zws2.web.telegram.org"),
    QStringLiteral("zws4-1.web.telegram.org"), QStringLiteral("zws4.web.telegram.org"),
};

const QString kTelegramWebIp{QStringLiteral("149.154.167.220")};
const QString kDiscordMediaIp{QStringLiteral("104.25.158.178")};

const QSet<QString> kXboxDomains{
    QStringLiteral("assets1.xboxlive.com"), QStringLiteral("assets2.xboxlive.com"),
    QStringLiteral("dlassets.xboxlive.com"), QStringLiteral("images-eds-ssl.xboxlive.com"),
    QStringLiteral("store-images.s-microsoft.com"), QStringLiteral("xbox-mbr.xboxlive.com"),
    QStringLiteral("xbox.azureedge.net"), QStringLiteral("xbox.co"),
    QStringLiteral("xbox.com"), QStringLiteral("xbox.net"),
    QStringLiteral("xboxab.com"), QStringLiteral("xboxedge.azureedge.net"),
    QStringLiteral("xboxlive.azureedge.net"), QStringLiteral("xboxlive.com"),
    QStringLiteral("xboxservices.com"),
};

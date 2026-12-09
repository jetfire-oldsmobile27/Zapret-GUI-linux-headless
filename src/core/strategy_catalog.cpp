// Ported data from the pre-rewrite adaptive catalog.
#include "core/strategy_catalog.hpp"

namespace zapret::catalog {

namespace {

const QVector<Strategy> kTcpStrategies{
    Strategy{
        .id_ = QStringLiteral("ipid-hostfakesplit-google"),
        .name_ = QStringLiteral("IP-ID zero + Host fake split"),
        .family_ = QStringLiteral("ipid-hostfake"),
        .protocol_ = Protocol::Https,
        .options_ = {QStringLiteral("--ip-id=zero"), QStringLiteral("--dpi-desync=hostfakesplit"), QStringLiteral("--dpi-desync-fooling=ts"), QStringLiteral("--dpi-desync-hostfakesplit-mod=host=www.google.com")},
        .tier_ = 1,
        .risk_ = 1,
        .description_ = QStringLiteral("CDN/updater-профиль с обнулением IPv4 ID и подменой Host."),
    },
    Strategy{
        .id_ = QStringLiteral("ipid-fakedsplit-zero"),
        .name_ = QStringLiteral("IP-ID zero + fake-data split"),
        .family_ = QStringLiteral("ipid-fakedsplit"),
        .protocol_ = Protocol::Https,
        .options_ = {QStringLiteral("--ip-id=zero"), QStringLiteral("--dpi-desync=fake,fakedsplit"), QStringLiteral("--dpi-desync-repeats=6"), QStringLiteral("--dpi-desync-fooling=ts"), QStringLiteral("--dpi-desync-fakedsplit-pattern=0x00"), QStringLiteral("--dpi-desync-fake-tls={fake_tls}")},
        .tier_ = 1,
        .risk_ = 1,
        .description_ = QStringLiteral("Google/CDN-вариант fake-data split с нулевым IPv4 ID."),
    },
    Strategy{
        .id_ = QStringLiteral("ipid-overlap-681"),
        .name_ = QStringLiteral("IP-ID zero + TLS overlap 681"),
        .family_ = QStringLiteral("ipid-overlap"),
        .protocol_ = Protocol::Https,
        .options_ = {QStringLiteral("--ip-id=zero"), QStringLiteral("--dpi-desync=fake,multisplit"), QStringLiteral("--dpi-desync-split-seqovl=681"), QStringLiteral("--dpi-desync-split-pos=1"), QStringLiteral("--dpi-desync-fooling=ts"), QStringLiteral("--dpi-desync-repeats=8"), QStringLiteral("--dpi-desync-split-seqovl-pattern={fake_tls}"), QStringLiteral("--dpi-desync-fake-tls={fake_tls}")},
        .tier_ = 1,
        .risk_ = 1,
        .description_ = QStringLiteral("Google/CDN-вариант overlap 681 с нулевым IPv4 ID."),
    },
    Strategy{
        .id_ = QStringLiteral("ts-overlap-664"),
        .name_ = QStringLiteral("TLS overlap 664 + TCP timestamp"),
        .family_ = QStringLiteral("timestamp-overlap"),
        .protocol_ = Protocol::Https,
        .options_ = {QStringLiteral("--dpi-desync=fake,multisplit"), QStringLiteral("--dpi-desync-split-seqovl=664"), QStringLiteral("--dpi-desync-split-pos=1"), QStringLiteral("--dpi-desync-fooling=ts"), QStringLiteral("--dpi-desync-repeats=8"), QStringLiteral("--dpi-desync-split-seqovl-pattern={fake_tls_max}"), QStringLiteral("--dpi-desync-fake-tls={fake_stun}"), QStringLiteral("--dpi-desync-fake-tls={fake_tls_max}"), QStringLiteral("--dpi-desync-fake-http={fake_tls_max}")},
        .tier_ = 1,
        .risk_ = 1,
        .description_ = QStringLiteral("Семейство overlap с 664-байтным ClientHello и timestamp fooling."),
    },
    Strategy{
        .id_ = QStringLiteral("ts-overlap-664-stun2"),
        .name_ = QStringLiteral("TLS overlap 664 + STUN2"),
        .family_ = QStringLiteral("timestamp-overlap"),
        .protocol_ = Protocol::Https,
        .options_ = {QStringLiteral("--dpi-desync=fake,multisplit"), QStringLiteral("--dpi-desync-split-seqovl=664"), QStringLiteral("--dpi-desync-split-pos=1"), QStringLiteral("--dpi-desync-fooling=ts"), QStringLiteral("--dpi-desync-repeats=8"), QStringLiteral("--dpi-desync-split-seqovl-pattern={fake_tls_max}"), QStringLiteral("--dpi-desync-fake-tls={fake_stun2}"), QStringLiteral("--dpi-desync-fake-tls={fake_tls_max}"), QStringLiteral("--dpi-desync-fake-http={fake_tls_max}")},
        .tier_ = 1,
        .risk_ = 1,
        .description_ = QStringLiteral("Точный general-вариант ALT11: overlap 664 с новым STUN2 и max.ru ClientHello."),
    },
    Strategy{
        .id_ = QStringLiteral("ts-fake-4pda"),
        .name_ = QStringLiteral("Fake 4PDA + TCP timestamp"),
        .family_ = QStringLiteral("timestamp-fake"),
        .protocol_ = Protocol::Https,
        .options_ = {QStringLiteral("--dpi-desync=fake"), QStringLiteral("--dpi-desync-repeats=6"), QStringLiteral("--dpi-desync-fooling=ts"), QStringLiteral("--dpi-desync-fake-tls={fake_stun}"), QStringLiteral("--dpi-desync-fake-tls={fake_tls_4pda}")},
        .tier_ = 1,
        .risk_ = 1,
        .description_ = QStringLiteral("Timestamp fake с альтернативным коротким ClientHello."),
    },
    Strategy{
        .id_ = QStringLiteral("badseq-fakedsplit-rnd"),
        .name_ = QStringLiteral("Fake-data split + badseq TLS mods"),
        .family_ = QStringLiteral("badseq-fakedsplit"),
        .protocol_ = Protocol::Https,
        .options_ = {QStringLiteral("--dpi-desync=fake,fakedsplit"), QStringLiteral("--dpi-desync-split-pos=1"), QStringLiteral("--dpi-desync-fooling=badseq"), QStringLiteral("--dpi-desync-badseq-increment=2"), QStringLiteral("--dpi-desync-repeats=8"), QStringLiteral("--dpi-desync-fake-tls-mod=rnd,dupsid,sni=www.google.com")},
        .tier_ = 1,
        .risk_ = 2,
        .description_ = QStringLiteral("Fake-data split с badseq и синтетическими TLS-модификациями."),
    },
    Strategy{
        .id_ = QStringLiteral("badseq-fake-google"),
        .name_ = QStringLiteral("Google fake + badseq"),
        .family_ = QStringLiteral("badseq-fake"),
        .protocol_ = Protocol::Https,
        .options_ = {QStringLiteral("--dpi-desync=fake"), QStringLiteral("--dpi-desync-repeats=6"), QStringLiteral("--dpi-desync-fooling=badseq"), QStringLiteral("--dpi-desync-badseq-increment=2"), QStringLiteral("--dpi-desync-fake-tls={fake_tls}")},
        .tier_ = 1,
        .risk_ = 2,
        .description_ = QStringLiteral("Простой TLS fake с badseq increment 2."),
    },
    Strategy{
        .id_ = QStringLiteral("split-overlap-568-4pda"),
        .name_ = QStringLiteral("Multi-split overlap 568"),
        .family_ = QStringLiteral("split-overlap"),
        .protocol_ = Protocol::Https,
        .options_ = {QStringLiteral("--dpi-desync=multisplit"), QStringLiteral("--dpi-desync-split-seqovl=568"), QStringLiteral("--dpi-desync-split-pos=1"), QStringLiteral("--dpi-desync-split-seqovl-pattern={fake_tls_4pda}")},
        .tier_ = 1,
        .risk_ = 1,
        .description_ = QStringLiteral("Чистый multisplit с альтернативным overlap-паттерном."),
    },
    Strategy{
        .id_ = QStringLiteral("ts-fake"),
        .name_ = QStringLiteral("Fake + TCP timestamp"),
        .family_ = QStringLiteral("timestamp-fake"),
        .protocol_ = Protocol::Https,
        .options_ = {QStringLiteral("--dpi-desync=fake"), QStringLiteral("--dpi-desync-repeats=6"), QStringLiteral("--dpi-desync-fooling=ts"), QStringLiteral("--dpi-desync-fake-tls={fake_stun}"), QStringLiteral("--dpi-desync-fake-tls={fake_tls}"), QStringLiteral("--dpi-desync-fake-tls-mod=none")},
        .tier_ = 1,
        .risk_ = 1,
        .description_ = QStringLiteral("Fake TLS с repeats и TCP timestamp fooling."),
    },
    Strategy{
        .id_ = QStringLiteral("ts-fakedsplit-zero"),
        .name_ = QStringLiteral("Fake-data split + TCP timestamp"),
        .family_ = QStringLiteral("timestamp-fakedsplit"),
        .protocol_ = Protocol::Https,
        .options_ = {QStringLiteral("--dpi-desync=fake,fakedsplit"), QStringLiteral("--dpi-desync-repeats=6"), QStringLiteral("--dpi-desync-fooling=ts"), QStringLiteral("--dpi-desync-fakedsplit-pattern=0x00"), QStringLiteral("--dpi-desync-fake-tls={fake_stun}"), QStringLiteral("--dpi-desync-fake-tls={fake_tls}")},
        .tier_ = 1,
        .risk_ = 1,
        .description_ = QStringLiteral("Fake-data split с нулевым шаблоном и TCP timestamp fooling."),
    },
    Strategy{
        .id_ = QStringLiteral("ts-overlap-681"),
        .name_ = QStringLiteral("TLS overlap 681 + TCP timestamp"),
        .family_ = QStringLiteral("timestamp-overlap"),
        .protocol_ = Protocol::Https,
        .options_ = {QStringLiteral("--dpi-desync=fake,multisplit"), QStringLiteral("--dpi-desync-split-seqovl=681"), QStringLiteral("--dpi-desync-split-pos=1"), QStringLiteral("--dpi-desync-fooling=ts"), QStringLiteral("--dpi-desync-repeats=8"), QStringLiteral("--dpi-desync-split-seqovl-pattern={fake_tls}"), QStringLiteral("--dpi-desync-fake-tls={fake_stun}"), QStringLiteral("--dpi-desync-fake-tls={fake_tls}")},
        .tier_ = 1,
        .risk_ = 1,
        .description_ = QStringLiteral("Перекрытие полного Google ClientHello с TCP timestamp fooling."),
    },
    Strategy{
        .id_ = QStringLiteral("ts-overlap-681-google-r8"),
        .name_ = QStringLiteral("TLS overlap 681 Google x8"),
        .family_ = QStringLiteral("timestamp-overlap"),
        .protocol_ = Protocol::Https,
        .options_ = {QStringLiteral("--dpi-desync=fake,multisplit"), QStringLiteral("--dpi-desync-split-seqovl=681"), QStringLiteral("--dpi-desync-split-pos=1"), QStringLiteral("--dpi-desync-fooling=ts"), QStringLiteral("--dpi-desync-repeats=8"), QStringLiteral("--dpi-desync-split-seqovl-pattern={fake_tls}"), QStringLiteral("--dpi-desync-fake-tls={fake_tls}")},
        .tier_ = 1,
        .risk_ = 1,
        .description_ = QStringLiteral("Точный Discord media-вариант ALT11/ALT12 без дополнительного STUN payload."),
    },
    Strategy{
        .id_ = QStringLiteral("ts-overlap-681-google-r7"),
        .name_ = QStringLiteral("TLS overlap 681 Google x7"),
        .family_ = QStringLiteral("timestamp-overlap"),
        .protocol_ = Protocol::Https,
        .options_ = {QStringLiteral("--dpi-desync=fake,multisplit"), QStringLiteral("--dpi-desync-split-seqovl=681"), QStringLiteral("--dpi-desync-split-pos=1"), QStringLiteral("--dpi-desync-fooling=ts"), QStringLiteral("--dpi-desync-repeats=7"), QStringLiteral("--dpi-desync-split-seqovl-pattern={fake_tls}"), QStringLiteral("--dpi-desync-fake-tls={fake_tls}")},
        .tier_ = 1,
        .risk_ = 1,
        .description_ = QStringLiteral("Точный Discord media-вариант ALT13 с repeats 7."),
    },
    Strategy{
        .id_ = QStringLiteral("ts-hostfakesplit-mail-sochi"),
        .name_ = QStringLiteral("Mail.ru host fake split + Sochi"),
        .family_ = QStringLiteral("timestamp-hostfake"),
        .protocol_ = Protocol::Https,
        .options_ = {QStringLiteral("--dpi-desync=fake,hostfakesplit"), QStringLiteral("--dpi-desync-fooling=ts"), QStringLiteral("--dpi-desync-hostfakesplit-mod=host=mail.ru,altorder=1"), QStringLiteral("--dpi-desync-repeats=5"), QStringLiteral("--dpi-desync-fake-tls={fake_tls_sochi}"), QStringLiteral("--dpi-desync-fake-tls={fake_stun2}"), QStringLiteral("--dpi-desync-fake-http={fake_tls_sochi}")},
        .tier_ = 1,
        .risk_ = 1,
        .description_ = QStringLiteral("Новый general-профиль ALT13: altorder hostfakesplit и Sochi/STUN2 payloads."),
    },
    Strategy{
        .id_ = QStringLiteral("ts-hostfakesplit-google"),
        .name_ = QStringLiteral("Host fake split + TCP timestamp"),
        .family_ = QStringLiteral("timestamp-hostfake"),
        .protocol_ = Protocol::Https,
        .options_ = {QStringLiteral("--dpi-desync=hostfakesplit"), QStringLiteral("--dpi-desync-fooling=ts"), QStringLiteral("--dpi-desync-hostfakesplit-mod=host=www.google.com")},
        .tier_ = 1,
        .risk_ = 1,
        .description_ = QStringLiteral("Подмена Host внутри fake split; полезна для CDN и updater-трафика."),
    },
    Strategy{
        .id_ = QStringLiteral("split-midsld"),
        .name_ = QStringLiteral("Multi-split по SLD"),
        .family_ = QStringLiteral("split"),
        .protocol_ = Protocol::Https,
        .options_ = {QStringLiteral("--dpi-desync=multisplit"), QStringLiteral("--dpi-desync-split-pos=1,midsld")},
        .tier_ = 1,
        .risk_ = 1,
        .description_ = QStringLiteral(""),
    },
    Strategy{
        .id_ = QStringLiteral("disorder-midsld"),
        .name_ = QStringLiteral("Multi-disorder по SLD"),
        .family_ = QStringLiteral("disorder"),
        .protocol_ = Protocol::Https,
        .options_ = {QStringLiteral("--dpi-desync=multidisorder"), QStringLiteral("--dpi-desync-split-pos=1,midsld")},
        .tier_ = 1,
        .risk_ = 1,
        .description_ = QStringLiteral(""),
    },
    Strategy{
        .id_ = QStringLiteral("split-overlap-fast"),
        .name_ = QStringLiteral("Multi-split с TLS overlap"),
        .family_ = QStringLiteral("split-overlap"),
        .protocol_ = Protocol::Https,
        .options_ = {QStringLiteral("--dpi-desync=multisplit"), QStringLiteral("--dpi-desync-split-pos=1"), QStringLiteral("--dpi-desync-split-seqovl=517"), QStringLiteral("--dpi-desync-split-seqovl-pattern={fake_tls}")},
        .tier_ = 1,
        .risk_ = 1,
        .description_ = QStringLiteral("Overlap-профиль на официальном TLS fake из zapret-win-bundle."),
    },
    Strategy{
        .id_ = QStringLiteral("fake-split-overlap-fast"),
        .name_ = QStringLiteral("Fake + split + TLS overlap"),
        .family_ = QStringLiteral("fake-split-overlap"),
        .protocol_ = Protocol::Https,
        .options_ = {QStringLiteral("--dpi-desync=fake,multisplit"), QStringLiteral("--dpi-desync-split-pos=1"), QStringLiteral("--dpi-desync-split-seqovl=517"), QStringLiteral("--dpi-desync-split-seqovl-pattern={fake_tls}"), QStringLiteral("--dpi-desync-fooling=badseq,md5sig"), QStringLiteral("--dpi-desync-repeats=6"), QStringLiteral("--dpi-desync-fake-tls={fake_tls}")},
        .tier_ = 1,
        .risk_ = 2,
        .description_ = QStringLiteral(""),
    },
    Strategy{
        .id_ = QStringLiteral("fake-tlsmods-fast"),
        .name_ = QStringLiteral("Fake TLS mod + md5sig"),
        .family_ = QStringLiteral("fake"),
        .protocol_ = Protocol::Https,
        .options_ = {QStringLiteral("--dpi-desync=fake"), QStringLiteral("--dpi-desync-fooling=md5sig"), QStringLiteral("--dpi-desync-repeats=6"), QStringLiteral("--dpi-desync-fake-tls={fake_tls}"), QStringLiteral("--dpi-desync-fake-tls-mod=rnd,rndsni,dupsid")},
        .tier_ = 1,
        .risk_ = 2,
        .description_ = QStringLiteral(""),
    },
    Strategy{
        .id_ = QStringLiteral("fake-badseq"),
        .name_ = QStringLiteral("Fake + badseq"),
        .family_ = QStringLiteral("fake"),
        .protocol_ = Protocol::Https,
        .options_ = {QStringLiteral("--dpi-desync=fake"), QStringLiteral("--dpi-desync-fooling=badseq"), QStringLiteral("--dpi-desync-repeats=2"), QStringLiteral("--dpi-desync-fake-tls={fake_tls}")},
        .tier_ = 1,
        .risk_ = 2,
        .description_ = QStringLiteral(""),
    },
    Strategy{
        .id_ = QStringLiteral("fake-md5sig"),
        .name_ = QStringLiteral("Fake + md5sig"),
        .family_ = QStringLiteral("fake"),
        .protocol_ = Protocol::Https,
        .options_ = {QStringLiteral("--dpi-desync=fake"), QStringLiteral("--dpi-desync-fooling=md5sig"), QStringLiteral("--dpi-desync-repeats=2"), QStringLiteral("--dpi-desync-fake-tls={fake_tls}")},
        .tier_ = 1,
        .risk_ = 2,
        .description_ = QStringLiteral(""),
    },
    Strategy{
        .id_ = QStringLiteral("fake-disorder"),
        .name_ = QStringLiteral("Fake + multi-disorder"),
        .family_ = QStringLiteral("fake-disorder"),
        .protocol_ = Protocol::Https,
        .options_ = {QStringLiteral("--dpi-desync=fake,multidisorder"), QStringLiteral("--dpi-desync-split-pos=1,midsld"), QStringLiteral("--dpi-desync-fooling=badseq"), QStringLiteral("--dpi-desync-repeats=2"), QStringLiteral("--dpi-desync-fake-tls={fake_tls}")},
        .tier_ = 1,
        .risk_ = 2,
        .description_ = QStringLiteral(""),
    },
    Strategy{
        .id_ = QStringLiteral("fake-split"),
        .name_ = QStringLiteral("Fake + multi-split"),
        .family_ = QStringLiteral("fake-split"),
        .protocol_ = Protocol::Https,
        .options_ = {QStringLiteral("--dpi-desync=fake,multisplit"), QStringLiteral("--dpi-desync-split-pos=1,midsld"), QStringLiteral("--dpi-desync-fooling=md5sig"), QStringLiteral("--dpi-desync-repeats=2"), QStringLiteral("--dpi-desync-fake-tls={fake_tls}")},
        .tier_ = 1,
        .risk_ = 2,
        .description_ = QStringLiteral(""),
    },
    Strategy{
        .id_ = QStringLiteral("fakedsplit"),
        .name_ = QStringLiteral("Fake-data split"),
        .family_ = QStringLiteral("fakedsplit"),
        .protocol_ = Protocol::Https,
        .options_ = {QStringLiteral("--dpi-desync=fakedsplit"), QStringLiteral("--dpi-desync-split-pos=midsld"), QStringLiteral("--dpi-desync-fooling=badseq"), QStringLiteral("--dpi-desync-fakedsplit-pattern={fake_tls}")},
        .tier_ = 1,
        .risk_ = 2,
        .description_ = QStringLiteral(""),
    },
    Strategy{
        .id_ = QStringLiteral("hostfakesplit"),
        .name_ = QStringLiteral("Host fake split"),
        .family_ = QStringLiteral("hostfakesplit"),
        .protocol_ = Protocol::Https,
        .options_ = {QStringLiteral("--dpi-desync=hostfakesplit"), QStringLiteral("--dpi-desync-hostfakesplit-midhost=midsld")},
        .tier_ = 1,
        .risk_ = 2,
        .description_ = QStringLiteral(""),
    },
    Strategy{
        .id_ = QStringLiteral("fake-autottl"),
        .name_ = QStringLiteral("Fake + AutoTTL"),
        .family_ = QStringLiteral("autottl"),
        .protocol_ = Protocol::Https,
        .options_ = {QStringLiteral("--dpi-desync=fake"), QStringLiteral("--dpi-desync-autottl=-2"), QStringLiteral("--dpi-desync-fooling=badseq"), QStringLiteral("--dpi-desync-repeats=4"), QStringLiteral("--dpi-desync-fake-tls={fake_tls}")},
        .tier_ = 2,
        .risk_ = 3,
        .description_ = QStringLiteral(""),
    },
    Strategy{
        .id_ = QStringLiteral("fake-badsum"),
        .name_ = QStringLiteral("Fake + badsum"),
        .family_ = QStringLiteral("fake"),
        .protocol_ = Protocol::Https,
        .options_ = {QStringLiteral("--dpi-desync=fake"), QStringLiteral("--dpi-desync-fooling=badsum"), QStringLiteral("--dpi-desync-repeats=2"), QStringLiteral("--dpi-desync-fake-tls={fake_tls}")},
        .tier_ = 2,
        .risk_ = 2,
        .description_ = QStringLiteral(""),
    },
    Strategy{
        .id_ = QStringLiteral("fake-datanoack"),
        .name_ = QStringLiteral("Fake + datanoack"),
        .family_ = QStringLiteral("fake"),
        .protocol_ = Protocol::Https,
        .options_ = {QStringLiteral("--dpi-desync=fake"), QStringLiteral("--dpi-desync-fooling=datanoack"), QStringLiteral("--dpi-desync-repeats=2"), QStringLiteral("--dpi-desync-fake-tls={fake_tls}")},
        .tier_ = 2,
        .risk_ = 2,
        .description_ = QStringLiteral(""),
    },
    Strategy{
        .id_ = QStringLiteral("fakeddisorder"),
        .name_ = QStringLiteral("Fake-data disorder"),
        .family_ = QStringLiteral("fakeddisorder"),
        .protocol_ = Protocol::Https,
        .options_ = {QStringLiteral("--dpi-desync=fakeddisorder"), QStringLiteral("--dpi-desync-split-pos=midsld"), QStringLiteral("--dpi-desync-fooling=badseq"), QStringLiteral("--dpi-desync-fakedsplit-pattern={fake_tls}")},
        .tier_ = 2,
        .risk_ = 3,
        .description_ = QStringLiteral(""),
    },
    Strategy{
        .id_ = QStringLiteral("syndata-split"),
        .name_ = QStringLiteral("SYN-data + split"),
        .family_ = QStringLiteral("syndata"),
        .protocol_ = Protocol::Https,
        .options_ = {QStringLiteral("--dpi-desync=syndata,multisplit"), QStringLiteral("--dpi-desync-split-pos=midsld"), QStringLiteral("--dpi-desync-fake-syndata={fake_tls}")},
        .tier_ = 2,
        .risk_ = 3,
        .description_ = QStringLiteral(""),
    },
    Strategy{
        .id_ = QStringLiteral("split-overlap"),
        .name_ = QStringLiteral("Split с перекрытием"),
        .family_ = QStringLiteral("split-overlap"),
        .protocol_ = Protocol::Https,
        .options_ = {QStringLiteral("--dpi-desync=multisplit"), QStringLiteral("--dpi-desync-split-pos=10,midsld"), QStringLiteral("--dpi-desync-split-seqovl=1")},
        .tier_ = 2,
        .risk_ = 2,
        .description_ = QStringLiteral(""),
    },
    Strategy{
        .id_ = QStringLiteral("fake-ttl-3"),
        .name_ = QStringLiteral("Fake с TTL 3"),
        .family_ = QStringLiteral("ttl"),
        .protocol_ = Protocol::Https,
        .options_ = {QStringLiteral("--dpi-desync=fake"), QStringLiteral("--dpi-desync-ttl=3"), QStringLiteral("--dpi-desync-repeats=4"), QStringLiteral("--dpi-desync-fake-tls={fake_tls}")},
        .tier_ = 2,
        .risk_ = 3,
        .description_ = QStringLiteral(""),
    },
    Strategy{
        .id_ = QStringLiteral("wssize"),
        .name_ = QStringLiteral("Server window size"),
        .family_ = QStringLiteral("wssize"),
        .protocol_ = Protocol::Https,
        .options_ = {QStringLiteral("--wssize=1:6")},
        .tier_ = 3,
        .risk_ = 4,
        .description_ = QStringLiteral(""),
    },
    Strategy{
        .id_ = QStringLiteral("ipfrag2"),
        .name_ = QStringLiteral("TCP fragmentation"),
        .family_ = QStringLiteral("fragment"),
        .protocol_ = Protocol::Https,
        .options_ = {QStringLiteral("--dpi-desync=ipfrag2"), QStringLiteral("--dpi-desync-ipfrag-pos-tcp=32")},
        .tier_ = 3,
        .risk_ = 4,
        .description_ = QStringLiteral(""),
    },
    Strategy{
        .id_ = QStringLiteral("fake-ts"),
        .name_ = QStringLiteral("Fake + TCP timestamp"),
        .family_ = QStringLiteral("fake"),
        .protocol_ = Protocol::Https,
        .options_ = {QStringLiteral("--dpi-desync=fake"), QStringLiteral("--dpi-desync-fooling=ts"), QStringLiteral("--dpi-desync-repeats=2"), QStringLiteral("--dpi-desync-fake-tls={fake_tls}")},
        .tier_ = 3,
        .risk_ = 4,
        .description_ = QStringLiteral("Работает только при включенных TCP timestamps в Windows."),
    },
    Strategy{
        .id_ = QStringLiteral("fake-hopbyhop"),
        .name_ = QStringLiteral("Fake + IPv6 hop-by-hop"),
        .family_ = QStringLiteral("ipv6"),
        .protocol_ = Protocol::Https,
        .options_ = {QStringLiteral("--filter-l3=ipv6"), QStringLiteral("--dpi-desync=fake"), QStringLiteral("--dpi-desync-fooling=hopbyhop"), QStringLiteral("--dpi-desync-repeats=2"), QStringLiteral("--dpi-desync-fake-tls={fake_tls}")},
        .tier_ = 3,
        .risk_ = 4,
        .description_ = QStringLiteral(""),
    },
    Strategy{
        .id_ = QStringLiteral("fake-tlsmods"),
        .name_ = QStringLiteral("Fake с TLS-модификациями"),
        .family_ = QStringLiteral("fake"),
        .protocol_ = Protocol::Https,
        .options_ = {QStringLiteral("--dpi-desync=fake"), QStringLiteral("--dpi-desync-fooling=md5sig"), QStringLiteral("--dpi-desync-repeats=6"), QStringLiteral("--dpi-desync-fake-tls={fake_tls}"), QStringLiteral("--dpi-desync-fake-tls-mod=rnd,rndsni,dupsid")},
        .tier_ = 3,
        .risk_ = 3,
        .description_ = QStringLiteral(""),
    },
    Strategy{
        .id_ = QStringLiteral("fakeknown-badseq"),
        .name_ = QStringLiteral("Known fake + badseq"),
        .family_ = QStringLiteral("fakeknown"),
        .protocol_ = Protocol::Https,
        .options_ = {QStringLiteral("--dpi-desync=fakeknown"), QStringLiteral("--dpi-desync-fooling=badseq"), QStringLiteral("--dpi-desync-repeats=2"), QStringLiteral("--dpi-desync-fake-tls={fake_tls}")},
        .tier_ = 3,
        .risk_ = 3,
        .description_ = QStringLiteral(""),
    },
    Strategy{
        .id_ = QStringLiteral("rst"),
        .name_ = QStringLiteral("RST против пассивного DPI"),
        .family_ = QStringLiteral("reset"),
        .protocol_ = Protocol::Https,
        .options_ = {QStringLiteral("--dpi-desync=rst")},
        .tier_ = 3,
        .risk_ = 4,
        .description_ = QStringLiteral(""),
    },
    Strategy{
        .id_ = QStringLiteral("rstack"),
        .name_ = QStringLiteral("RST+ACK против пассивного DPI"),
        .family_ = QStringLiteral("reset"),
        .protocol_ = Protocol::Https,
        .options_ = {QStringLiteral("--dpi-desync=rstack")},
        .tier_ = 3,
        .risk_ = 4,
        .description_ = QStringLiteral(""),
    },
    Strategy{
        .id_ = QStringLiteral("synack-split"),
        .name_ = QStringLiteral("Разделение TCP handshake"),
        .family_ = QStringLiteral("handshake"),
        .protocol_ = Protocol::Https,
        .options_ = {QStringLiteral("--synack-split=syn")},
        .tier_ = 3,
        .risk_ = 4,
        .description_ = QStringLiteral(""),
    },
    Strategy{
        .id_ = QStringLiteral("fake-orig-ttl"),
        .name_ = QStringLiteral("Fake + подавление первого ACK"),
        .family_ = QStringLiteral("orig-ttl"),
        .protocol_ = Protocol::Https,
        .options_ = {QStringLiteral("--dpi-desync=fake"), QStringLiteral("--dpi-desync-fooling=badseq"), QStringLiteral("--orig-ttl=1"), QStringLiteral("--orig-mod-start=s1"), QStringLiteral("--orig-mod-cutoff=d1"), QStringLiteral("--dpi-desync-fake-tls={fake_tls}")},
        .tier_ = 3,
        .risk_ = 4,
        .description_ = QStringLiteral(""),
    },
    Strategy{
        .id_ = QStringLiteral("fake-dup-md5"),
        .name_ = QStringLiteral("Fake + дубликат md5sig"),
        .family_ = QStringLiteral("duplicate"),
        .protocol_ = Protocol::Https,
        .options_ = {QStringLiteral("--dpi-desync=fake"), QStringLiteral("--dpi-desync-fooling=md5sig"), QStringLiteral("--dup=1"), QStringLiteral("--dup-cutoff=n2"), QStringLiteral("--dup-fooling=md5sig"), QStringLiteral("--dpi-desync-fake-tls={fake_tls}")},
        .tier_ = 3,
        .risk_ = 4,
        .description_ = QStringLiteral(""),
    },
};

const QVector<Strategy> kQuicStrategies{
    Strategy{
        .id_ = QStringLiteral("quic-fake-2"),
        .name_ = QStringLiteral("QUIC fake x2"),
        .family_ = QStringLiteral("quic-fake"),
        .protocol_ = Protocol::Quic,
        .options_ = {QStringLiteral("--dpi-desync=fake"), QStringLiteral("--dpi-desync-repeats=2"), QStringLiteral("--dpi-desync-fake-quic={fake_quic}")},
        .tier_ = 1,
        .risk_ = 1,
        .description_ = QStringLiteral(""),
    },
    Strategy{
        .id_ = QStringLiteral("quic-fake-6"),
        .name_ = QStringLiteral("QUIC fake x6"),
        .family_ = QStringLiteral("quic-fake"),
        .protocol_ = Protocol::Quic,
        .options_ = {QStringLiteral("--dpi-desync=fake"), QStringLiteral("--dpi-desync-repeats=6"), QStringLiteral("--dpi-desync-fake-quic={fake_quic}")},
        .tier_ = 1,
        .risk_ = 2,
        .description_ = QStringLiteral(""),
    },
    Strategy{
        .id_ = QStringLiteral("quic-fake-11"),
        .name_ = QStringLiteral("QUIC fake x11"),
        .family_ = QStringLiteral("quic-fake"),
        .protocol_ = Protocol::Quic,
        .options_ = {QStringLiteral("--dpi-desync=fake"), QStringLiteral("--dpi-desync-repeats=11"), QStringLiteral("--dpi-desync-fake-quic={fake_quic}")},
        .tier_ = 2,
        .risk_ = 2,
        .description_ = QStringLiteral(""),
    },
    Strategy{
        .id_ = QStringLiteral("quic-ipfrag-8"),
        .name_ = QStringLiteral("QUIC fragment 8"),
        .family_ = QStringLiteral("quic-fragment"),
        .protocol_ = Protocol::Quic,
        .options_ = {QStringLiteral("--dpi-desync=ipfrag2"), QStringLiteral("--dpi-desync-ipfrag-pos-udp=8")},
        .tier_ = 2,
        .risk_ = 3,
        .description_ = QStringLiteral(""),
    },
    Strategy{
        .id_ = QStringLiteral("quic-ipfrag-24"),
        .name_ = QStringLiteral("QUIC fragment 24"),
        .family_ = QStringLiteral("quic-fragment"),
        .protocol_ = Protocol::Quic,
        .options_ = {QStringLiteral("--dpi-desync=ipfrag2"), QStringLiteral("--dpi-desync-ipfrag-pos-udp=24")},
        .tier_ = 3,
        .risk_ = 3,
        .description_ = QStringLiteral(""),
    },
    Strategy{
        .id_ = QStringLiteral("quic-fake-ipfrag"),
        .name_ = QStringLiteral("QUIC fake + fragment"),
        .family_ = QStringLiteral("quic-combined"),
        .protocol_ = Protocol::Quic,
        .options_ = {QStringLiteral("--dpi-desync=fake,ipfrag2"), QStringLiteral("--dpi-desync-repeats=6"), QStringLiteral("--dpi-desync-ipfrag-pos-udp=24"), QStringLiteral("--dpi-desync-fake-quic={fake_quic}")},
        .tier_ = 3,
        .risk_ = 4,
        .description_ = QStringLiteral(""),
    },
    Strategy{
        .id_ = QStringLiteral("quic-udplen"),
        .name_ = QStringLiteral("QUIC UDP length"),
        .family_ = QStringLiteral("quic-udplen"),
        .protocol_ = Protocol::Quic,
        .options_ = {QStringLiteral("--dpi-desync=udplen"), QStringLiteral("--dpi-desync-udplen-increment=2")},
        .tier_ = 3,
        .risk_ = 4,
        .description_ = QStringLiteral(""),
    },
    Strategy{
        .id_ = QStringLiteral("quic-fake-default"),
        .name_ = QStringLiteral("QUIC built-in fake"),
        .family_ = QStringLiteral("quic-fake"),
        .protocol_ = Protocol::Quic,
        .options_ = {QStringLiteral("--dpi-desync=fake"), QStringLiteral("--dpi-desync-repeats=6")},
        .tier_ = 3,
        .risk_ = 3,
        .description_ = QStringLiteral(""),
    },
};

const QHash<QString, QStringList> kFastTcpByService{
    {QStringLiteral("discord_app"), {QStringLiteral("ts-fakedsplit-zero"), QStringLiteral("ts-fake"), QStringLiteral("ts-overlap-681-google-r8"), QStringLiteral("ts-overlap-681-google-r7"), QStringLiteral("ts-hostfakesplit-mail-sochi"), QStringLiteral("ts-overlap-664-stun2"), QStringLiteral("ts-overlap-664"), QStringLiteral("ts-overlap-681"), QStringLiteral("ts-fake-4pda"), QStringLiteral("ts-hostfakesplit-google"), QStringLiteral("badseq-fakedsplit-rnd"), QStringLiteral("badseq-fake-google"), QStringLiteral("split-overlap-568-4pda"), QStringLiteral("disorder-midsld"), QStringLiteral("fake-tlsmods-fast"), QStringLiteral("fake-autottl")}},
    {QStringLiteral("discord_update"), {QStringLiteral("ipid-hostfakesplit-google"), QStringLiteral("ipid-overlap-681"), QStringLiteral("ipid-fakedsplit-zero"), QStringLiteral("ts-hostfakesplit-google"), QStringLiteral("ts-overlap-681"), QStringLiteral("ts-fake"), QStringLiteral("ts-fakedsplit-zero"), QStringLiteral("disorder-midsld"), QStringLiteral("fake-badseq"), QStringLiteral("fake-md5sig"), QStringLiteral("fake-autottl")}},
    {QStringLiteral("youtube"), {QStringLiteral("disorder-midsld"), QStringLiteral("split-midsld"), QStringLiteral("ts-hostfakesplit-google"), QStringLiteral("ts-fake"), QStringLiteral("ts-fakedsplit-zero"), QStringLiteral("ts-overlap-664"), QStringLiteral("ts-overlap-681")}},
    {QStringLiteral("telegram"), {QStringLiteral("disorder-midsld"), QStringLiteral("ts-hostfakesplit-mail-sochi"), QStringLiteral("ts-overlap-664-stun2"), QStringLiteral("ts-fake"), QStringLiteral("ts-fakedsplit-zero"), QStringLiteral("ts-overlap-681"), QStringLiteral("split-midsld")}},
    {QStringLiteral("xbox"), {QStringLiteral("ts-hostfakesplit-mail-sochi"), QStringLiteral("ts-overlap-664-stun2"), QStringLiteral("ts-fake"), QStringLiteral("ts-fakedsplit-zero"), QStringLiteral("disorder-midsld"), QStringLiteral("split-midsld"), QStringLiteral("badseq-fakedsplit-rnd"), QStringLiteral("fake-tlsmods-fast")}},
    {QStringLiteral("custom"), {QStringLiteral("ts-hostfakesplit-mail-sochi"), QStringLiteral("ts-overlap-664-stun2"), QStringLiteral("ts-fake"), QStringLiteral("ts-fakedsplit-zero"), QStringLiteral("ts-overlap-664"), QStringLiteral("ts-overlap-681"), QStringLiteral("ts-fake-4pda"), QStringLiteral("disorder-midsld"), QStringLiteral("split-midsld"), QStringLiteral("badseq-fakedsplit-rnd"), QStringLiteral("badseq-fake-google"), QStringLiteral("fake-tlsmods-fast")}},
};

}  // namespace

const QVector<Strategy>& tcpStrategies() { return kTcpStrategies; }
const QVector<Strategy>& quicStrategies() { return kQuicStrategies; }

const QHash<QString, QStringList>& fastTcpByService() { return kFastTcpByService; }

std::optional<Strategy> tcpStrategyById(const QString& id) {
    for (const Strategy& strategy : kTcpStrategies) {
        if (strategy.id_ == id) {
            return strategy;
        }
    }
    return std::nullopt;
}

QVector<Strategy> strategiesFor(Protocol protocol, const QString& service) {
    if (protocol == Protocol::Quic) {
        const QStringList fast_ids{QStringLiteral("quic-fake-2"), QStringLiteral("quic-fake-6"), QStringLiteral("quic-fake-11")};
        QVector<Strategy> preferred;
        QVector<Strategy> rest;
        for (const Strategy& strategy : kQuicStrategies) {
            (fast_ids.contains(strategy.id_) ? preferred : rest).append(strategy);
        }
        return preferred + rest;
    }
    const QStringList fast_ids = kFastTcpByService.value(service, kFastTcpByService.value(QStringLiteral("custom")));
    QVector<Strategy> preferred;
    QVector<Strategy> rest;
    for (const QString& id : fast_ids) {
        if (const auto strategy = tcpStrategyById(id)) {
            preferred.append(*strategy);
        }
    }
    for (const Strategy& strategy : kTcpStrategies) {
        if (!fast_ids.contains(strategy.id_)) {
            rest.append(strategy);
        }
    }
    return preferred + rest;
}

}  // namespace zapret::catalog

namespace zapret::catalog {

QVector<Strategy> refinementsFor(const Strategy& strategy)
{
    QVector<Strategy> refinements;
    if (strategy.protocol_ == Protocol::Quic) {
        for (const Strategy& item : quicStrategies()) {
            if (item.family_ == strategy.family_ && item.id_ != strategy.id_) {
                refinements.append(item);
            }
        }
        return refinements;
    }

    const QStringList split_families{
        QStringLiteral("split"), QStringLiteral("disorder"), QStringLiteral("fake-split"),
        QStringLiteral("fake-disorder"),
    };
    const QStringList repeat_families{
        QStringLiteral("fake"), QStringLiteral("fake-split"), QStringLiteral("fake-disorder"),
        QStringLiteral("autottl"), QStringLiteral("ttl"),
    };

    if (split_families.contains(strategy.family_)) {
        const QVector<QPair<QString, QString>> variants{
            {QStringLiteral("sni"), QStringLiteral("sniext+1,midsld")},
            {QStringLiteral("wide"), QStringLiteral("1,sniext+4,midsld")},
        };
        for (const auto& [suffix, position] : variants) {
            Strategy copy = strategy;
            copy.id_ = strategy.id_ + QLatin1Char('-') + suffix;
            copy.name_ = strategy.name_ + QStringLiteral(" (") + suffix + QLatin1Char(')');
            for (QString& option : copy.options_) {
                if (option.startsWith(QStringLiteral("--dpi-desync-split-pos="))) {
                    option = QStringLiteral("--dpi-desync-split-pos=") + position;
                }
            }
            refinements.append(copy);
        }
    }
    if (repeat_families.contains(strategy.family_)) {
        for (const int repeats : {1, 6}) {
            Strategy copy = strategy;
            copy.id_ = strategy.id_ + QStringLiteral("-r") + QString::number(repeats);
            copy.name_ = strategy.name_ + QStringLiteral(" x") + QString::number(repeats);
            for (QString& option : copy.options_) {
                if (option.startsWith(QStringLiteral("--dpi-desync-repeats="))) {
                    option = QStringLiteral("--dpi-desync-repeats=") + QString::number(repeats);
                }
            }
            refinements.append(copy);
        }
    }
    if (refinements.size() > 4) {
        refinements.resize(4);
    }
    return refinements;
}

}  // namespace zapret::catalog

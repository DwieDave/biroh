//! Interop peer for pkg/iroh, on 127.0.0.1 only.
//!
//!   iroh-interop identity                         fixed-key values, one "name value" per line
//!   iroh-interop serve [--relay [--tls] | --at URL [--ca PEM]] [--udp] [--classic]   accept and echo until stdin closes
//!   iroh-interop load --relay URL [--ca PEM] [--token T] --pairs N --window N --size B --seconds S [--every MS]
//!   iroh-interop idle --relay URL [--ca PEM] [--token T] --clients N --seconds S
//!   iroh-interop connect ID (--addr A | --relay URL [--ca PEM]) [--classic] [--early] [--more]   send one line, print the echo
//!   iroh-interop seen --relay URL --ca PEM --port N   where the relay's host sees iroh, which asks it by QUIC at that port
//!   iroh-interop lookup                           iroh's lookup server, for HTTP and DNS, until stdin closes
//!   iroh-interop take [--shaped] [--pauses] [--at URL]       what `iroh_speed take` does, on 127.0.0.1:45002, or [::1] behind line.c
//!   iroh-interop tell | hear --at URL ...        the two ends for moved.py, as `iroh_speed` has them
//!   iroh-interop keys [--port N] [--long | --longer] [--at URL]   what `iroh_speed keys` does, towards 127.0.0.1:N, 45002 by itself
//!                                                 With --at both only go over the relay there.
//!
//! --relay runs iroh's own relay inside; --at uses one that is there. With --udp the peer takes packets directly, too. --ca names the only root to trust.
//!
//! --pkarr URL and --dns ADDR name the lookup servers of `serve` and `connect`. Then `connect` goes by the id alone, and prints "about TEXT" if
//! the peer publishes one. `serve --about TEXT` does.
//!
//! To "open N" and "export LABEL CONTEXT LEN" on a stream `serve` has an answer of its own, see `asked`.
//!
//! `serve` sends one-way streams and datagrams back as such, and connect --more asks for that. Each says what became of its stream.
//!
//! --early connects a second time with the first connection's ticket and sends another line before the handshake is over. It
//! prints "early taken", "early refused", or "early none" when there was no ticket that allows it, and then the echo.
//!
//! With --observe, `serve` and `connect` tell the other end which address its packets come from, by QUIC address discovery.
//!
//! Key exchange is X25519MLKEM768 only, which our endpoints prefer; with --classic it is X25519 only, as in an iroh without it.
use iroh::address_lookup::{AddrFilter, DnsAddressLookup, PkarrPublisher, PkarrResolver};
use iroh::endpoint::{Connection, QuicTransportConfig, ZeroRttStatus, presets};
use iroh::dns::DnsResolver;
use iroh::{Endpoint, EndpointAddr, EndpointId, RelayMap, RelayMode, RelayUrl, SecretKey};
use iroh_relay::server::{CertConfig, QuicConfig, RelayConfig, RelayUrls, Server, ServerConfig, TlsConfig};
use iroh_relay::client::{Client, ClientBuilder};
use iroh_relay::protos::relay::{ClientToRelayMsg, RelayToClientMsg};
use iroh_relay::tls::CaTlsConfig;
use iroh_relay::RelayQuicConfig;
use iroh::Watcher;
use futures_util::{SinkExt, StreamExt};
use rustls::crypto::aws_lc_rs;
use rustls::pki_types::pem::PemObject;
use rustls::pki_types::{CertificateDer, PrivateKeyDer};
use sha2::{Digest, Sha256};
use std::net::{Ipv4Addr, Ipv6Addr, SocketAddr};
use std::sync::Arc;
use std::sync::atomic::{AtomicU64, Ordering};
use std::time::{Duration, Instant};
use tokio::io::AsyncReadExt;

type Res<T> = Result<T, Box<dyn std::error::Error + Send + Sync>>;
const ALPN: &[u8] = b"interop/1";
const SPEED: &[u8] = b"speed";

/// What `iroh_dns_server` calls its own by default.
const ORIGIN: &str = "irohdns.example.";

fn value(name: &str) -> Option<String> {
    let args: Vec<String> = std::env::args().skip(1).collect();
    args.iter().position(|a| a == name).and_then(|i| args.get(i + 1)).cloned()
}

fn hex(bytes: &[u8]) -> String {
    bytes.iter().map(|b| format!("{b:02x}")).collect()
}

fn identity() {
    for seed in [0x00u8, 0x19, 0x33, 0x42, 0x77] {
        let key = SecretKey::from_bytes(&[seed; 32]);
        let id = key.public();
        println!("{seed:02x}.id {id}");
        println!("{seed:02x}.short {}", id.fmt_short());
        println!("{seed:02x}.z32 {}", id.to_z32());
        println!("{seed:02x}.debug {id:?}");
        println!("{seed:02x}.sig.empty {}", hex(&key.sign(b"").to_bytes()));
        println!("{seed:02x}.sig.hello {}", hex(&key.sign(b"hello world").to_bytes()));
    }
    // Which encodings are points: y = 0..63, then y = p..p+18 (not canonical), '1' where iroh takes it.
    let takes = |bytes: [u8; 32]| if EndpointId::from_bytes(&bytes).is_ok() { '1' } else { '0' };
    let small = |y: u8, sign: u8| {
        let mut b = [0u8; 32];
        (b[0], b[31]) = (y, sign);
        takes(b)
    };
    let big = |low: u8, top: u8| {
        let mut b = [0xffu8; 32];
        (b[0], b[31]) = (low, top);
        takes(b)
    };
    println!("points.small {}", (0..64).map(|y| small(y, 0)).collect::<String>());
    println!("points.small.sign {}", (0..64).map(|y| small(y, 0x80)).collect::<String>());
    println!("points.big {}", (0xed..=0xff).map(|y| big(y, 0x7f)).collect::<String>());
    println!("points.big.sign {}", (0xed..=0xff).map(|y| big(y, 0xff)).collect::<String>());
    // Text forms: what parses, and the error when it does not.
    let hex_id = SecretKey::from_bytes(&[0x42; 32]).public().to_string();
    let b32 = data_encoding::BASE32_NOPAD.encode(SecretKey::from_bytes(&[0x42; 32]).public().as_bytes());
    let mut loose = b32.clone();
    loose.pop();
    loose.push('B');
    println!("b32 {b32}");
    for (name, text) in [
        ("hex", hex_id.clone()),
        ("hex.upper", hex_id.to_uppercase()),
        ("hex.short", hex_id[..62].to_string()),
        ("b32", b32.clone()),
        ("b32.lower", b32.to_lowercase()),
        ("b32.padded", format!("{b32}====")),
        ("b32.trailing", loose),
        ("b32.short", b32[..48].to_string()),
        ("empty", String::new()),
        ("not.a.point", format!("02{}", "00".repeat(31))),
    ] {
        match text.parse::<EndpointId>() {
            Ok(id) => println!("parse.{name} {}", id.to_string() == hex_id),
            Err(e) => println!("parse.{name} {e}"),
        }
    }
}

/// A fresh CA, and a relay certificate for 127.0.0.1 from it. Post-quantum key exchange only.
fn relay_tls() -> Res<(CertificateDer<'static>, rustls::ServerConfig)> {
    let ca_key = rcgen::KeyPair::generate()?;
    let mut params = rcgen::CertificateParams::new(Vec::<String>::new())?;
    params.is_ca = rcgen::IsCa::Ca(rcgen::BasicConstraints::Unconstrained);
    params.distinguished_name.push(rcgen::DnType::CommonName, "interop relay CA");
    let ca = params.self_signed(&ca_key)?.der().clone();
    let key = rcgen::KeyPair::generate()?;
    let leaf = rcgen::CertificateParams::new(vec!["127.0.0.1".to_string()])?
        .signed_by(&key, &rcgen::Issuer::new(params, ca_key))?
        .der()
        .clone();
    let mut provider = aws_lc_rs::default_provider();
    provider.kx_groups = vec![aws_lc_rs::kx_group::X25519MLKEM768];
    let config = rustls::ServerConfig::builder_with_provider(Arc::new(provider))
        .with_protocol_versions(&[&rustls::version::TLS13])?
        .with_no_client_auth()
        .with_single_cert(vec![leaf, ca.clone()], PrivateKeyDer::Pkcs8(key.serialize_der().into()))?;
    Ok((ca, config))
}

async fn endpoint(key: SecretKey, relay: Option<RelayUrl>, ca: Option<CertificateDer<'static>>, classic: bool, at: SocketAddr, both: bool) -> Res<Endpoint> {
    let mut provider = aws_lc_rs::default_provider();
    provider.kx_groups = vec![if classic { aws_lc_rs::kx_group::X25519 } else { aws_lc_rs::kx_group::X25519MLKEM768 }];
    let mut builder = Endpoint::builder(presets::Minimal)
        .crypto_provider(Arc::new(provider))
        .secret_key(key)
        .alpns(vec![ALPN.to_vec(), SPEED.to_vec()])
        .clear_address_lookup()
        .clear_ip_transports();
    if let Some(url) = value("--pkarr") {
        let filter = if relay.is_some() { AddrFilter::relay_only() } else { AddrFilter::unfiltered() };
        builder = builder
            .address_lookup(PkarrPublisher::builder(url.parse()?).addr_filter(filter))
            .address_lookup(PkarrResolver::builder(url.parse()?));
    }
    if let Some(addr) = value("--dns") {
        builder = builder.address_lookup(DnsAddressLookup::builder(ORIGIN.into()).dns_resolver(DnsResolver::with_nameserver(addr.parse()?)));
    }
    // Before it is bound: else its first record goes out without the text, and whoever asks early gets none.
    if let Some(about) = value("--about") {
        builder = builder.user_data_for_address_lookup(about.parse()?);
    }
    if let Some(ca) = ca {
        builder = builder.ca_tls_config(CaTlsConfig::custom_roots([ca]));
    }
    if std::env::args().any(|a| a == "--observe") {
        builder = builder.transport_config(QuicTransportConfig::builder().send_observed_address_reports(true).build());
    }
    Ok(match relay {
        // Relay only unless told: no IP transport, so nothing can quietly go direct.
        Some(url) => {
            let map = RelayMap::from_iter([iroh::RelayConfig::from(url)]);
            if both {
                builder = builder.bind_addr(at)?;
            }
            let ep = builder.relay_mode(RelayMode::Custom(map)).bind().await?;
            ep.online().await;
            ep
        }
        None => builder.relay_mode(RelayMode::Disabled).bind_addr(at)?.bind().await?,
    })
}

async fn serve(at: Option<RelayUrl>, mut ca: Option<CertificateDer<'static>>, with_relay: bool, tls: bool, classic: bool, both: bool) -> Res<()> {
    let (_server, url) = if at.is_some() {
        (None, at)
    } else if with_relay {
        let listener = std::net::TcpListener::bind((Ipv4Addr::LOCALHOST, 0))?;
        listener.set_nonblocking(true)?;
        let scheme = if tls { "https" } else { "http" };
        let url: RelayUrl = format!("{scheme}://{}", listener.local_addr()?).parse()?;
        let mut relay = if tls {
            let (root, server_config) = relay_tls()?;
            println!("pin {}", hex(&Sha256::digest(&root)));
            ca = Some(root);
            let mut relay = RelayConfig::new((Ipv4Addr::LOCALHOST, 0));
            relay.tls = Some(TlsConfig::from_https_listener(listener, CertConfig::Manual { server_config })?);
            relay
        } else {
            RelayConfig::from_http_listener(listener)?
        };
        relay.relay_urls = Some(RelayUrls::new([url.clone()])?);
        let mut config = ServerConfig::default();
        config.relay = Some(relay);
        if tls {
            config.quic = Some(QuicConfig::new((Ipv4Addr::LOCALHOST, 0)));
        }
        let server = Server::spawn(config).await?;
        if let Some(addr) = server.quic_addr() {
            println!("quic {}", addr.port());
        }
        (Some(server), Some(url))
    } else {
        (None, None)
    };
    let ep = endpoint(SecretKey::from_bytes(&[0x42; 32]), url.clone(), ca, classic, (Ipv4Addr::LOCALHOST, 0).into(), both).await?;
    println!("id {}", ep.id());
    if let Some(url) = &url {
        println!("relay {url}");
    }
    if both || url.is_none() {
        println!("addr {}", ep.bound_sockets()[0]);
    }
    println!("ready");
    let accepting = ep.clone();
    tokio::spawn(async move {
        while let Some(incoming) = accepting.accept().await {
            tokio::spawn(async move {
                match incoming.await {
                    Ok(conn) => {
                        println!("accepted {} {}", conn.remote_id(), String::from_utf8_lossy(conn.alpn()));
                        let c = conn.clone();
                        tokio::spawn(async move {
                            while let Ok(mut rx) = c.accept_uni().await {
                                let Ok(data) = rx.read_to_end(1 << 20).await else { break };
                                if one_way(&c, &data).await.is_err() { break }
                            }
                        });
                        let c = conn.clone();
                        tokio::spawn(async move {
                            while let Ok(message) = c.read_datagram().await {
                                println!("message {}", message.len());
                                // As much of it as we could send ourselves: that need not be as much.
                                let most = c.max_datagram_size().unwrap_or(0).min(message.len());
                                let _ = c.send_datagram(message.slice(..most));
                            }
                        });
                        while let Ok((mut tx, mut rx)) = conn.accept_bi().await {
                            let Ok(data) = rx.read_to_end(1 << 20).await else { break };
                            // Not all of it: nobody may be reading, and a full pipe would stop the echo.
                            println!("stream {} {}", data.len(), String::from_utf8_lossy(&data[..data.len().min(64)]));
                            let answer = asked(&conn, &data).await.unwrap_or(data);
                            let _ = tx.write_all(&answer).await;
                            let _ = tx.finish();
                        }
                        println!("closed {}", conn.closed().await);
                    }
                    Err(err) => println!("refused {err:?}"),
                }
            });
        }
    });
    let mut sink = Vec::new();
    tokio::io::stdin().read_to_end(&mut sink).await?;
    ep.close().await;
    Ok(())
}

async fn connect(id: EndpointId, addr: Option<SocketAddr>, relay: Option<RelayUrl>, ca: Option<CertificateDer<'static>>, classic: bool, early: bool, both: bool) -> Res<()> {
    let ep = endpoint(SecretKey::from_bytes(&[0x19; 32]), relay.clone(), ca, classic, (Ipv4Addr::LOCALHOST, 0).into(), both).await?;
    println!("id {}", ep.id());
    let mut to = EndpointAddr::new(id);
    if let Some(addr) = addr {
        to = to.with_ip_addr(addr);
    }
    if let Some(url) = relay.filter(|_| value("--pkarr").is_none() && value("--dns").is_none()) {
        to = to.with_relay_url(url);
    }
    let conn = ep.connect(to.clone(), ALPN).await?;
    println!("connected {}", conn.remote_id());
    if value("--pkarr").is_some() || value("--dns").is_some() {
        // What it publishes beside its address.
        let mut found = std::pin::pin!(ep.address_lookup()?.resolve(id));
        while let Some(Ok(item)) = found.next().await {
            if let Some(about) = item.ok().and_then(|i| i.user_data()) {
                println!("about {about}");
                break;
            }
        }
    }
    echo(&conn, b"hello from rust").await?;
    if std::env::args().any(|a| a == "--more") {
        one_way(&conn, b"news from rust").await?;
        println!("back {}", String::from_utf8_lossy(&conn.accept_uni().await?.read_to_end(1 << 20).await?));
        // As long as one can be.
        let message = vec![7u8; conn.max_datagram_size().ok_or("no datagrams")?];
        conn.send_datagram(message.clone().into())?;
        let back = conn.read_datagram().await?;
        println!("message {} {}", message.len(), !back.is_empty() && message.starts_with(&back));
    }
    if both {
        // Meanwhile it says back what it hears, over whatever path there is.
        let c = conn.clone();
        tokio::spawn(async move {
            while let Ok((mut tx, mut rx)) = c.accept_bi().await {
                let Ok(data) = rx.read_to_end(1 << 20).await else { break };
                let _ = tx.write_all(&data).await;
                let _ = tx.finish();
            }
        });
        while !conn.paths().iter().any(|p| p.is_selected() && p.is_ip()) {
            tokio::time::sleep(Duration::from_millis(20)).await;
        }
        println!("direct");
        echo(&conn, b"hello without the relay").await?;
    }
    conn.close(0u32.into(), b"done");
    if early {
        let line = b"early from rust";
        let conn = match ep.connect_with_opts(to, ALPN, Default::default()).await?.into_0rtt() {
            Ok(conn) => {
                let (mut tx, mut rx) = conn.open_bi().await?;
                // A quick refusal ends the stream under our hands. What came of it is asked for next.
                let _ = tx.write_all(line).await;
                let _ = tx.finish();
                match conn.handshake_completed().await? {
                    ZeroRttStatus::Accepted(conn) => {
                        println!("early taken");
                        println!("echo {}", String::from_utf8_lossy(&rx.read_to_end(1 << 20).await?));
                        conn
                    }
                    ZeroRttStatus::Rejected(conn) => {
                        println!("early refused");
                        echo(&conn, line).await?;
                        conn
                    }
                }
            }
            Err(connecting) => {
                let conn = connecting.await?;
                println!("early none");
                echo(&conn, line).await?;
                conn
            }
        };
        conn.close(0u32.into(), b"done");
    }
    ep.close().await;
    Ok(())
}

/// What `serve` answers to "open N", once it has N streams open at the same time with a byte in each, and to "export LABEL
/// CONTEXT LEN", with that key in hex. Nothing for any other text, which it sends back.
async fn asked(conn: &Connection, data: &[u8]) -> Option<Vec<u8>> {
    let words: Vec<&str> = std::str::from_utf8(data).ok()?.split(' ').collect();
    match words[..] {
        ["open", n] => {
            let mut held = Vec::new();
            for _ in 0..n.parse::<usize>().ok()? {
                let (mut tx, rx) = conn.open_bi().await.ok()?;
                tx.write_all(b"x").await.ok()?;
                held.push((tx, rx));
            }
            Some(format!("opened {}", held.len()).into_bytes())
        }
        ["export", label, context, len] => {
            let mut key = vec![0; len.parse().ok()?];
            conn.export_keying_material(&mut key, label.as_bytes(), context.as_bytes()).ok()?;
            Some(hex(&key).into_bytes())
        }
        _ => None,
    }
}

/// Sends `data` on a stream of its own, and waits until the other side has it or refuses it.
async fn one_way(conn: &Connection, data: &[u8]) -> Res<()> {
    let mut tx = conn.open_uni().await?;
    tx.write_all(data).await?;
    tx.finish()?;
    println!("delivered {:?}", tx.stopped().await?);
    Ok(())
}

async fn echo(conn: &Connection, line: &[u8]) -> Res<()> {
    let (mut tx, mut rx) = conn.open_bi().await?;
    tx.write_all(line).await?;
    tx.finish()?;
    println!("echo {}", String::from_utf8_lossy(&rx.read_to_end(1 << 20).await?));
    Ok(())
}

async fn seen(relay: RelayUrl, ca: CertificateDer<'static>, port: u16) -> Res<()> {
    let map = RelayMap::from_iter([iroh::RelayConfig::new(relay, Some(RelayQuicConfig::new(port)))]);
    let ep = Endpoint::builder(presets::Minimal)
        .clear_address_lookup()
        .clear_ip_transports()
        .bind_addr((Ipv4Addr::LOCALHOST, 0))?
        .ca_tls_config(CaTlsConfig::custom_roots([ca]))
        .relay_mode(RelayMode::Custom(map))
        .bind()
        .await?;
    println!("addr {}", ep.bound_sockets()[0]);
    let mut reports = ep.net_report();
    loop {
        if let Some(at) = reports.initialized().await.global_v4 {
            println!("seen {at}");
            break;
        }
        reports.updated().await?;
    }
    ep.close().await;
    Ok(())
}

/// Nothing but 127.0.0.1: no DHT, no metrics.
#[cfg(feature = "lookup")]
async fn lookup() -> Res<()> {
    use iroh_dns_server::{Server, config};
    let here = Some(Ipv4Addr::LOCALHOST.into());
    let dir = std::env::temp_dir().join(format!("iroh-interop-{}", std::process::id()));
    let mut c = config::Config::default();
    let http = c.http.as_mut().ok_or("no http")?;
    (http.port, http.bind_addr) = (0, here);
    (c.dns.port, c.dns.bind_addr) = (0, here);
    (c.https, c.mainline, c.metrics) = (None, None, Some(config::MetricsConfig::disabled()));
    (c.data_dir, c.pkarr_put_rate_limit) = (Some(dir.clone()), config::RateLimitConfig::Disabled);
    let server = Server::bind(c).await;
    // It is open, and whoever stops us does not ask us to tidy up.
    let _ = std::fs::remove_dir_all(dir);
    let server = server?;
    println!("pkarr http://{}/pkarr", server.http_addr().ok_or("no http")?);
    println!("dns {}", server.dns_addr());
    tokio::io::stdin().read_to_end(&mut Vec::new()).await?;
    Ok(())
}

/// Reads all that comes until the other side goes, and sends key presses back.
/// Nanoseconds since 1970, which both ends and `moved.py` count alike.
fn wall() -> u64 {
    std::time::SystemTime::now().duration_since(std::time::UNIX_EPOCH).map_or(0, |d| d.as_nanos() as u64)
}

/// As `tell` in moved.blood.
async fn tell(url: RelayUrl, port: u16, far: u16, until: u64) -> Res<()> {
    let ep = endpoint(SecretKey::from_bytes(&[1; 32]), Some(url), None, false, (Ipv4Addr::LOCALHOST, port).into(), true).await?;
    // Where the end that moves reaches this one. iroh tries only addresses that the other end names, and nobody here could tell it this one.
    ep.add_external_addr((Ipv6Addr::LOCALHOST, far).into()).await;
    let conn = ep.accept().await.ok_or("closed")?.await?;
    let mut due = tokio::time::interval(Duration::from_millis(5));
    let mut n = 0u64;
    while wall() < until {
        due.tick().await;
        let message = [n.to_le_bytes(), wall().to_le_bytes()].concat();
        conn.send_datagram(message.into())?;
        n += 1;
    }
    tokio::time::sleep(Duration::from_millis(500)).await;
    ep.close().await;
    Ok(())
}

/// As `hear` in moved.blood.
async fn hear(url: RelayUrl, far: u16, change: u64, until: u64, told: bool) -> Res<()> {
    let ep = endpoint(SecretKey::from_bytes(&[2; 32]), Some(url.clone()), None, false, (Ipv6Addr::LOCALHOST, 0).into(), true).await?;
    let one = SecretKey::from_bytes(&[1; 32]).public();
    let to = EndpointAddr::new(one).with_relay_url(url).with_ip_addr((Ipv6Addr::LOCALHOST, far).into());
    let conn = ep.connect(to, SPEED).await?;
    if told {
        let ep = ep.clone();
        tokio::spawn(async move {
            tokio::time::sleep(Duration::from_nanos(change.saturating_sub(wall()))).await;
            ep.network_change().await;
        });
    }
    let mut said = String::new();
    while let Ok(Ok(m)) = tokio::time::timeout(Duration::from_nanos(until.saturating_sub(wall())), conn.read_datagram()).await {
        let part = |k: usize| m.get(k..k + 8).and_then(|b| b.try_into().ok()).map_or(0, u64::from_le_bytes);
        said += &format!("{} {} {}\n", part(0), part(8), wall());
    }
    print!("{said}");
    // Here it once took over 15 s, and there is nothing left to measure.
    let _ = tokio::time::timeout(Duration::from_secs(3), ep.close()).await;
    Ok(())
}

async fn take(shaped: bool, pauses: bool, relay: Option<RelayUrl>, ca: Option<CertificateDer<'static>>) -> Res<()> {
    // Behind line.c on IPv6 only: iroh would find the way past it otherwise.
    let at = if shaped { (Ipv6Addr::LOCALHOST, 45_002).into() } else { (Ipv4Addr::LOCALHOST, 45_002).into() };
    let ep = endpoint(SecretKey::from_bytes(&[2; 32]), relay, ca, false, at, false).await?;
    let conn = ep.accept().await.ok_or("closed")?.await?;
    while let Ok((mut tx, mut rx)) = conn.accept_bi().await {
        tokio::spawn(async move {
            let mut buf = vec![0; 65_536];
            // As `iroh_speed` counts: a stream's first 2 seconds apart.
            let (mut heard, mut start, mut since, mut paused) = (0, None, None, false);
            while let Ok(Some(n)) = rx.read(&mut buf).await {
                if n == 1 {
                    if tx.write_all(&buf[..1]).await.is_err() {
                        break;
                    }
                    continue;
                }
                let age = start.get_or_insert_with(Instant::now).elapsed();
                heard += n;
                if since.is_none() && age >= Duration::from_secs(2) {
                    since = Some((heard, Instant::now()));
                }
                if pauses && !paused && age >= Duration::from_secs(4) {
                    paused = true;
                    tokio::time::sleep(Duration::from_secs(3)).await;
                }
            }
            if let Some((early, at)) = since {
                println!("{heard} bytes, {} kB/s after the first 2 s", (heard - early) as u128 / at.elapsed().as_millis());
            }
        });
    }
    // For the last words of the streams.
    tokio::time::sleep(Duration::from_millis(200)).await;
    Ok(())
}

/// How long one byte takes there and back every 5 ms, for 2 seconds alone and for `beside` beside a stream that never ends.
async fn keys(port: u16, beside: u64, relay: Option<RelayUrl>, ca: Option<CertificateDer<'static>>) -> Res<()> {
    let to = EndpointAddr::new(SecretKey::from_bytes(&[2; 32]).public());
    let to = match &relay {
        Some(url) => to.with_relay_url(url.clone()),
        None => to.with_ip_addr((Ipv4Addr::LOCALHOST, port).into()),
    };
    let ep = endpoint(SecretKey::from_bytes(&[1; 32]), relay, ca, false, (Ipv4Addr::LOCALHOST, 45_001).into(), false).await?;
    let conn = ep.connect(to, SPEED).await?;
    let (mut tx, mut rx) = conn.open_bi().await?;
    let sent = Arc::new(AtomicU64::new(0));
    for (what, seconds) in [("alone", 2), ("beside a stream", beside)] {
        if seconds == beside {
            let (mut bulk, back) = conn.open_bi().await?;
            let sent = sent.clone();
            tokio::spawn(async move {
                let _back = back;
                let block = vec![0; 65_536];
                while let Ok(n) = bulk.write(&block).await {
                    sent.fetch_add(n as u64, Ordering::Relaxed);
                }
            });
        }
        let start = Instant::now();
        let mut took = Vec::new();
        let mut late = String::new();
        while start.elapsed() < Duration::from_secs(seconds) {
            let pressed = Instant::now();
            tx.write_all(b"k").await?;
            rx.read_exact(&mut [0]).await?;
            let t = pressed.elapsed().as_micros();
            took.push(t);
            if t > 105_000 { late += &format!(" {}:{}", (pressed - start).as_millis(), t / 1000); }
            tokio::time::sleep(Duration::from_millis(5)).await;
        }
        took.sort();
        let speed = sent.load(Ordering::Relaxed) as u128 / start.elapsed().as_micros();
        println!("{} key presses {what} ({speed} MB/s): half within {} us, 99 % within {} us, the slowest {} us", took.len(), took[took.len() / 2], took[took.len() * 99 / 100], took[took.len() - 1]);
        println!("over 105 ms, pressed at ms:took ms:{late}");
    }
    conn.close(0u32.into(), b"done");
    ep.close().await;
    Ok(())
}

/// What the measured relay is reached by.
struct Target {
    url: RelayUrl,
    ca: Option<CertificateDer<'static>>,
    token: Option<String>,
}

async fn relay_client(to: &Target, key: SecretKey) -> Res<Client> {
    let roots = to.ca.clone().map_or_else(CaTlsConfig::default, |ca| CaTlsConfig::custom_roots([ca]));
    let mut builder = ClientBuilder::new(to.url.clone(), key, DnsResolver::new())
        .tls_client_config(roots.client_config(Arc::new(aws_lc_rs::default_provider()))?);
    if let Some(token) = &to.token {
        builder = builder.auth_token(token.clone());
    }
    Ok(builder.connect().await?)
}

/// Sends every packet back to where it came from.
async fn echo_packets(mut client: Client) -> Res<()> {
    while let Some(message) = client.next().await {
        match message? {
            RelayToClientMsg::Datagrams { remote_endpoint_id, datagrams } => {
                client.send(ClientToRelayMsg::Datagrams { dst_endpoint_id: remote_endpoint_id, datagrams }).await?
            }
            RelayToClientMsg::Ping(data) => client.send(ClientToRelayMsg::Pong(data)).await?,
            _ => (),
        }
    }
    Ok(())
}

/// Keeps `window` packets of `size` bytes under way to `to` and back. Round trip times in
/// microseconds, and how many never came back.
async fn round_trips(mut client: Client, to: EndpointId, window: usize, size: usize, until: Instant, every: Duration) -> Res<(Vec<u32>, usize)> {
    let start = Instant::now();
    let packet = |now: Instant| {
        let mut data = vec![0u8; size.max(8)];
        data[..8].copy_from_slice(&((now - start).as_nanos() as u64).to_le_bytes());
        ClientToRelayMsg::Datagrams { dst_endpoint_id: to, datagrams: data.into() }
    };
    let (mut times, mut lost) = (Vec::new(), 0);
    for _ in 0..window {
        client.send(packet(Instant::now())).await?;
    }
    while Instant::now() < until {
        match tokio::time::timeout(Duration::from_millis(500), client.next()).await {
            Ok(Some(message)) => match message? {
                RelayToClientMsg::Datagrams { datagrams, .. } => {
                    let sent = u64::from_le_bytes(datagrams.contents[..8].try_into()?);
                    times.push((((Instant::now() - start).as_nanos() as u64 - sent) / 1000) as u32);
                    if !every.is_zero() {
                        tokio::time::sleep(every).await;
                    }
                    client.send(packet(Instant::now())).await?;
                }
                RelayToClientMsg::Ping(data) => client.send(ClientToRelayMsg::Pong(data)).await?,
                _ => (),
            },
            Ok(None) => return Err("the relay hung up".into()),
            Err(_) => {
                lost += window;
                for _ in 0..window {
                    client.send(packet(Instant::now())).await?;
                }
            }
        }
    }
    Ok((times, lost))
}

/// With `every` each pair rests that long between its packets, as somebody who types does.
async fn load(to: Target, pairs: usize, window: usize, size: usize, seconds: u64, every: Duration) -> Res<()> {
    let mut ready = Vec::new();
    for _ in 0..pairs {
        let echo_key = SecretKey::generate();
        let id = echo_key.public();
        tokio::spawn(echo_packets(relay_client(&to, echo_key).await?));
        ready.push((relay_client(&to, SecretKey::generate()).await?, id));
    }
    let start = Instant::now();
    let until = start + Duration::from_secs(seconds);
    let running: Vec<_> = ready.into_iter().map(|(c, id)| tokio::spawn(round_trips(c, id, window, size, until, every))).collect();
    let (mut times, mut lost) = (Vec::new(), 0);
    for task in running {
        let (t, l) = task.await??;
        times.extend(t);
        lost += l;
    }
    let took = start.elapsed().as_secs_f64();
    times.sort_unstable();
    if times.is_empty() {
        return Err("nothing came back".into());
    }
    let at = |q: f64| times[((times.len() - 1) as f64 * q) as usize];
    let packets = times.len() as f64 * 2.0 / took;
    println!("packets_s {packets:.0} mbit_s {:.0} p50_us {} p99_us {} lost {lost}", packets * size as f64 * 8.0 / 1e6, at(0.5), at(0.99));
    Ok(())
}

async fn idle(to: Target, clients: usize, seconds: u64) -> Res<()> {
    let start = Instant::now();
    let mut held = Vec::new();
    for _ in 0..clients {
        held.push(relay_client(&to, SecretKey::generate()).await?);
    }
    println!("connected {clients} in_ms {}", start.elapsed().as_millis());
    tokio::time::sleep(Duration::from_secs(seconds)).await;
    Ok(())
}

#[tokio::main]
async fn main() -> Res<()> {
    let args: Vec<String> = std::env::args().skip(1).collect();
    let flag = |name: &str| args.iter().any(|a| a == name);
    let ca = value("--ca").map(CertificateDer::from_pem_file).transpose()?;
    let at = value("--at").map(|u| u.parse()).transpose()?;
    match args.first().map(String::as_str) {
        Some("identity") => identity(),
        Some("serve") => serve(at, ca, flag("--relay"), flag("--tls"), flag("--classic"), flag("--udp")).await?,
        Some("connect") => {
            let id = args.get(1).ok_or("connect needs an id")?.parse()?;
            let addr = value("--addr").map(|a| a.parse()).transpose()?;
            let relay = value("--relay").map(|r| r.parse()).transpose()?;
            connect(id, addr, relay, ca, flag("--classic"), flag("--early"), flag("--udp")).await?
        }
        Some("seen") => {
            let relay = value("--relay").ok_or("--relay is missing")?.parse()?;
            seen(relay, ca.ok_or("--ca is missing")?, value("--port").ok_or("--port is missing")?.parse()?).await?
        }
        #[cfg(feature = "lookup")]
        Some("lookup") => lookup().await?,
        Some(what @ ("tell" | "hear")) => {
            let number = |name: &str| -> Res<u64> { Ok(value(name).ok_or(format!("{name} is missing"))?.parse()?) };
            let (url, port, until) = (at.ok_or("--at is missing")?, number("--port")? as u16, number("--until")?);
            if what == "tell" { tell(url, port, number("--far")? as u16, until).await? } else { hear(url, port, number("--change")?, until, !flag("--quiet")).await? }
        }
        Some("take") => take(flag("--shaped"), flag("--pauses"), at, ca).await?,
        Some("keys") => keys(value("--port").map_or(Ok(45_002), |p| p.parse())?, if flag("--longer") { 40 } else if flag("--long") { 12 } else { 5 }, at, ca).await?,
        Some(what @ ("load" | "idle")) => {
            let number = |name: &str| -> Res<usize> { Ok(value(name).ok_or(format!("{name} is missing"))?.parse()?) };
            let url = value("--relay").ok_or("--relay is missing")?.parse()?;
            let (to, seconds) = (Target { url, ca, token: value("--token") }, number("--seconds")? as u64);
            if what == "load" {
                let every = value("--every").map(|ms| ms.parse()).transpose()?.unwrap_or(0);
                load(to, number("--pairs")?, number("--window")?, number("--size")?, seconds, Duration::from_millis(every)).await?
            } else {
                idle(to, number("--clients")?, seconds).await?
            }
        }
        _ => return Err("usage: iroh-interop identity | serve | connect | seen | lookup | take | keys | load | idle".into()),
    }
    Ok(())
}

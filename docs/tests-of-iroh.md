# iroh's tests and ours

Every test of iroh 1.7.0, what it proves, and what proves the same here. iroh's behaviour is the specification, so a line without an answer is work to do.

The last column says one of these:

- **A test of ours**, by file and name. Files without a folder are in `pkg/iroh/live`. A name is cut short where that is enough to find it.
- **New**: the test was written for this table.
- **Different**: both behave otherwise, and how. **Different on purpose** says why, too, and stays so.
- **Not ours**: it proves something that biroh doesn't have or need, and why.

iroh's documentation has examples that run as tests, too. Those marked `no_run` or `ignore` prove only that they compile and are left out.

## Endpoint

### `iroh/src/endpoint.rs`

| iroh's test | It proves | Here |
|---|---|---|
| `test_connect_self` | An endpoint can't dial itself. | New: `iroh_endpoint_tests`, "nobody dials itself, and a protocol has a name that fits" |
| `test_connect_empty_alpn` | A dial needs a protocol. | The same test |
| `endpoint_connect_close` | A one-way stream over the relay. Then one side closes with a code and a reason: the other hears both, and every later call on both sides says that it is over. | New: `iroh_endpoint_tests`, "after a goodbye through the relay both sides know whose it was" |
| `endpoint_relay_connect_loop` | Five callers in a row reach one endpoint through the relay. | New: `iroh_endpoint_tests`, "five callers one after another reach the same endpoint" |
| `endpoint_send_relay` | A question and its answer through the relay. | `status_tests`, "an endpoint says how its relays and its connections are doing" |
| `endpoint_two_direct_only` | A connection without any relay, and who is on it. | `wait_tests`, "one-way streams, a message, and what the other side has or refuses, over the network" |
| `endpoint_two_relay_only_becomes_direct` | A connection that knows only the relay goes direct, and counts as one connection and one direct one. | `direct_tests`, "a relayed connection goes direct, and back to the relay"; the counting is new: `iroh_endpoint_tests`, "a connection that left the relay counts as one, and as direct" |
| `endpoint_two_relay_only_no_ip` | Without a UDP socket everything stays on the relay. | New: `iroh_endpoint_tests`, "endpoints without a socket have no address but the relay's, and stay there" |
| `endpoint_two_direct_add_relay` | A connection that began directly gets the relay as a second path. | `dial_tests`, "a connection that began directly goes on over the relay when the direct path is cut" |
| `endpoint_relay_map_change` | After a change of relay the address names the new one, and a dial works there. | New: `iroh_endpoint_tests`, "endpoints that change to another relay are reached there", with `set_relay`. Adding and removing single relays: `home_tests`, "relays come and go while a stream runs, down to the last one and back" |
| `removed_relay_stops_being_home_relay` | A relay that is taken off the list is no longer in the address. | `home_tests`, "relays come and go while a stream runs, down to the last one and back"; `pkg/iroh/memory_tests`, "relays come and go, and the first that is left is ours" |
| `endpoint_bidi_send_recv` | Two endpoints dial each other at once by id, and both connections work. | New: `iroh_endpoint_tests`, "two endpoints that dial each other at the same moment by their ids get both connections" |
| `endpoint_unreachable_relay_direct_connect_succeeds` | A dead relay doesn't hold up a direct dial. | New: `iroh_endpoint_tests`, "a relay that is dead or says nothing does not hold up a direct dial" |
| `test_direct_addresses_no_qad_relay` | Local addresses are known without anybody outside. | New: `iroh_endpoint_tests`, "an endpoint listens where it is told and nowhere else" |
| `test_external_addr` | Addresses that the app names are published, and can be added and removed while running. | `networks_tests`, "an address named by hand counts as ours until it is taken back", "iroh is told of an address named by hand, and tries it" |
| `graceful_close` | The code and the reason arrive though the endpoint closes at once. | New: `iroh_endpoint_tests`, "why a connection ended is heard though its endpoint is closed at once" |
| `metrics_smoke` | Numbers are counted at both ends. | `early_tests`, "who was here before is heard before the handshake is over" (its last lines). The text format of Prometheus is not ours: `Counters` is a plain struct |
| `connect_multiple_alpn_negotiated` | Of several protocols the one is spoken that whoever accepts likes best, whatever the order of the dial. | New: `iroh_endpoint_tests`, "of several protocols the one that whoever accepts likes best is spoken" |
| `watch_net_report` | There is a report on the network. | `early_tests`, "who was here before is heard before the handshake is over" (`report`); `home_tests`, "whoever answers in the place of a relay's host is found out". What it says is asked for and not pushed to the app |
| `connect_multi_time` | The first dial to each of 32 peers isn't 20 times slower than the second. | New: `iroh_endpoint_tests`, "the first dial to a peer is not much slower than the next" |
| `test_custom_relay` | An endpoint takes relays of one's own, one or several. | `home_tests`, "one of several relays becomes ours at once" |
| `test_bind_addr_clear` | It listens at the one address that was named. | New: `iroh_endpoint_tests`, "an endpoint listens where it is told and nowhere else, and not at all where somebody else does" |
| `test_bind_addr_no_clear`, `test_bind_addr_default`, `test_bind_addr_nonzero_prefix`, `test_bind_addr_prefix_len_0_not_default` | Which of iroh's own two sockets an address of the app replaces, by its prefix. | Not ours: `Config.listen` is the whole list, and nothing is added to it |
| `test_bind_addr_badport` | A port that is taken is an error. | New: the test for `test_bind_addr_clear` |
| `test_bind_addr_badport_notrequired`, `test_bind_addr_badport_default_notrequired`, `test_bind_addr_badport_notrequired_no_other_transports` | A socket can be marked as one that may be missing. | `networks_tests`, "an address that may be missing is left out, and taken when the network changes and it is there", "bind fails if an address that has to be there is not" (`Config.listen_if`) |
| `connect_via_relay_becomes_direct_and_sends_direct` (off, flaky) | Once there is a direct path, most bytes go there. | `direct_tests`, "a relayed connection goes direct, and back to the relay" (200,000 bytes, of which less than a tenth on the relay) |
| `same_endpoint_id_relay` | Of two endpoints with one key the later one gets what comes, and the earlier one is told once. | `server_tests`, "packets go to the newest connection of an id, and who leaves is announced", and at iroh's own relay in `iroh_relay_tests` |
| `test_closed_endpoint_behaviour` | No call on a closed endpoint does harm. | New: `iroh_endpoint_tests`, "a closed endpoint refuses every call" |
| `test_closed_endpoint_unpolled_accept_fut`, `test_closed_endpoint_polled_accept_fut` | Whoever waits for a caller stops when the endpoint is closed. | `live_tests`, "what another task asks for is done while one waits"; `wait_tests`, "what cannot come any more ends the wait" |
| `test_endpoint_online_add_relay` | An endpoint without a relay is online once it gets one. | `home_tests`, "a relay that is named while we have none is dialled at once, and measured at once beside ours" |
| `test_endpoint_online_close` | Whoever waits for a relay stops when the endpoint is closed. | New: `iroh_endpoint_tests`, "whoever waits for a relay is told when the endpoint is closed" |
| `test_endpoint_relay_auth_token` | A wrong token is refused with a reason, the right one lets in. | New: `iroh_endpoint_tests`, "a relay that wants a token says so, and takes whoever brings it later" |
| `test_endpoint_relay_protocol_incompatible` | A relay without a version of the protocol that we speak is reported as such. | New: `iroh_endpoint_tests`, "a relay that speaks no version of ours is reported, also when it lets us in with another" |
| Examples: `metrics` (three) | Every number starts at 0; a map or Prometheus' text can be made of them. | New for the zero: `iroh_endpoint_tests`, "an endpoint listens where it is told". The rest is not ours, as with `metrics_smoke` |
| Example: `RelayMode::custom` | Two relay URLs make a list. | `home_tests`, "a relay and a list of relays do not go together, and a bad one in the list is refused" |

### `iroh/src/endpoint/connection.rs`, `endpoint/quic.rs`

| iroh's test | It proves | Here |
|---|---|---|
| `test_0rtt` | The second dial to a peer can speak before the handshake is over. | `early_tests`, "who was here before is heard before the handshake is over" |
| `test_0rtt_non_consecutive` | A dial to somebody else in between changes nothing about that. | New: `iroh_endpoint_tests`, "tickets for one peer are still good after a dial to another" |
| `test_0rtt_after_server_restart` | A peer that began anew doesn't take it, and gets the bytes again. | New: `iroh_endpoint_tests`, "a peer that began anew takes nothing early, and hears it all the same" |
| `test_0rtt_handshake_completed_errs_if_handshake_never_completes` | A caller that spoke early and never finished the handshake doesn't count as connected. | New: `iroh_endpoint_tests`, "a caller that spoke early and gave up before the answer never counts as connected" |
| `test_paths_watcher` | An app sees the relay's path and the direct one, and that they are gone with the connection. | `direct_tests`, "a relayed connection goes direct, and back to the relay" (`paths` and `Moved`); the end: `iroh_endpoint_tests`, "a closed endpoint refuses every call" |
| `test_paths_wait_helpers` | Helpers of a stream of path lists. | Not ours: there is no such stream. An app hears `Moved` and asks for `paths` |
| `test_key_exchange_group_classical` | Without ML-KEM both agree on X25519, and say so. | `interop_tests`, "an iroh without post-quantum key exchange and we get through to each other". Two of ours always have ML-KEM |
| `test_key_exchange_group_classical_0rtt` | The same on a connection that spoke early. | Not ours, for the same reason |
| `test_key_exchange_group_post_quantum_hybrid`, `test_key_exchange_group_default_is_post_quantum_hybrid` | With ML-KEM, which is what one gets by default, both say that it was used. | `dial_tests`, "a dial finds the peer behind an address where nobody is" (`post_quantum`) |
| `test_key_exchange_group_post_quantum_hybrid_0rtt` | The same on a connection that spoke early. | New: `iroh_endpoint_tests`, "a connection that began early has post-quantum keys too" |
| Examples in `quic.rs` (three) | Settings can be made. | `memory_tests`, "the test layer refuses what a real endpoint refuses" |

### `iroh/src/protocol.rs`

| iroh's test | It proves | Here |
|---|---|---|
| `test_shutdown` | Shutting the router closes the endpoint. | `wait_tests`, "what cannot come any more ends the wait" |
| `test_limiter_hook` | A hook can forbid a dial. | Not ours: only the app itself calls `connect`, so it asks before that |
| `test_accepting_remote_addr` | Whoever knocks shows where from. | `arrival_tests`, "a caller waits until it is let in, and has the number of its knock then" |
| `addr_retry`, `addr_retry_then_validated`, `relay_retry_then_validated` | A caller can be made to prove its address first, and knocks again. | `arrival_tests`, "a caller that has to prove its address knocks again, and only once"; through the relay "whoever knocks through the relay is named, and gets the same answers" |
| `addr_reject`, `relay_reject` | A caller can be told no. | `arrival_tests`, "a refused caller hears so at once, and an ignored one hears nothing"; through the relay as above |
| `addr_ignore`, `relay_ignore` | A caller can be left without an answer. | `arrival_tests`, "a refused caller hears so at once, and an ignored one hears nothing"; through the relay new: `iroh_endpoint_tests`, "a caller through the relay that gets no answer hears nothing" |
| `test_graceful_shutdown` | What a protocol says when it shuts down still arrives. | New: `iroh_endpoint_tests`, "why a connection ended is heard though its endpoint is closed at once" |
| `protocol_negotiation` | With several protocols the router's order decides. | New: `iroh_endpoint_tests`, "of several protocols the one that whoever accepts likes best is spoken" |

### The rest of the endpoint

| iroh's test | It proves | Here |
|---|---|---|
| `iroh/tests/integration.rs`: `simple_endpoint_id_based_connection_transfer` | Dialling by id alone, with number zero's relay and lookup server. | `lookup_tests`, "finds an iroh endpoint by its id, and is found, through iroh's own server over HTTP", against iroh's servers on this machine |
| `iroh/src/defaults.rs`: `test_dns_lookup_ipv4_ipv6` | The name of number zero's relay has an address. It asks the internet. | `resolve_tests`, "the name of a server is looked up by our name servers", with a name server of our own |
| `iroh/src/metrics.rs`: `test_serde` | The numbers survive being written and read. | Not ours: `Counters` has no format of its own |
| `iroh/src/runtime.rs`: `now_follows_tokio_clock` | iroh's clock is the one that its tests can turn. | Not ours: that is about tokio. Our tests have a clock that they turn, `Warp` in `server_tests` |
| `iroh/src/tls/name.rs`: `test_roundtrip`, `test_snapshot` | The id can be packed into a TLS server name and taken out again. | Not ours: we compare the key in the certificate with the id that was dialled. That another one is refused is in `interop_tests`, "dials iroh directly, and refuses another id" |
| `iroh/src/test_utils.rs`: `test_endpoint_id_from_domain_name` | iroh's stand-in for a name server finds the id in a question. | `record_tests`, "a name server's answer is read, and any other packet is not one" |
| `iroh/src/test_utils/test_transport.rs`: `test_custom_transport_only`, `test_custom_transport_local_addr`, `test_custom_transport_wins_over_ip`, `test_ip_wins_over_custom`, `test_custom_transport_wins_over_relay` | An app can bring a way of its own to carry packets, and say how much it is preferred. iroh calls that unstable. | Not ours, by decision |

## Relay server and client

Our relay speaks the third version of the relay protocol, `iroh-relay-v3`, and the older two only if `min_version` says so. Our client speaks the second and the first, too, with a relay that the app names as old.

### `iroh-relay/src/server.rs`

| iroh's test | It proves | Here |
|---|---|---|
| `test_no_services` | A server that is given nothing to serve ends with an error. | Not ours: `RelayServer` always is a relay |
| `test_conflicting_bind` | A relay does not start on a port that is taken. | New: `iroh_relay_tests`, "a relay does not start where another one listens" |
| `test_root_handler` | A browser that opens the relay's address sees a page. | Not ours: `Admission.answer` serves what pages an app wants |
| `test_captive_portal_service` | `/generate_204` answers a challenge, so that a client notices a hotel's login page in between. | The question: `home_tests`, "whoever answers in the place of a relay's host is found out". The page of our relay: `server_tests`, "a relay with a certificate answers that one page in the open, and nothing else there" |
| `test_relay_access_control` | Whom the relay refuses is told so, and others talk. | `server_tests`, "nobody gets in unless they are listed or bring the token" |
| `test_relay_client_auth_token_forwarded` | Only the right token lets a client in: none and a wrong one do not. | The same test |
| `test_relay_clients_full` | A client that does not read holds up nobody who sends to it. | `server_tests`, "a client that stops reading loses packets and holds up nobody" |
| `test_relay_client_falls_back_to_ipv4` | A dead IPv6 address of the relay is left for its IPv4 address. | `server_tests`, "a relay whose name has several addresses is found at the one that answers" |
| `test_relay_clients` | Two clients talk both ways. An empty packet arrives, too, and costs nobody the connection. | New: `iroh_relay_tests`, "a frame may be empty or 65,536 bytes long, and a longer one costs nobody but its sender the connection"; `pkg/iroh/relay_tests`, "frames from the relay decode as iroh encodes them"; `interop_tests`, "at iroh's relay neither the longest message nor an empty packet costs us our connection to it" |
| `test_relay_largest_payload` | The longest packet that a frame holds arrives. | The same tests; `server_tests`, "a message of 65,536 bytes arrives" |
| `test_https_key_exchange_post_quantum_hybrid` | Client and relay agree on keys with X25519MLKEM768. | New, for the QUIC side with the same TLS settings: `iroh_relay_tests`, "the keys of a question for our address hold against a quantum computer". Over TCP bquic does not say which group it took |
| `test_https_key_exchange_classical_client` | A client with X25519 alone gets in, too. | Not ours: OpenSSL chooses the group from what both sides offer |

### `iroh-relay/src/server/http_server.rs`, `iroh-relay/tests`

| iroh's test | It proves | Here |
|---|---|---|
| `test_listen_backlog` | The number of callers that may wait for the server is what was asked for. | Not ours: there is no setting for it |
| `test_http_clients_and_server`, `test_https_clients_and_server` | Two clients each get an answer to their ping and talk both ways, over http and https. | New for the ping: `iroh_relay_tests`, "a relay answers a ping with what it holds, over http and https". Talk: `server_tests`, "with TLS packets arrive whole and in order" |
| `test_subprotocol_entries`, `test_subprotocol_negotiation_picks_latest` | From a list of versions, with blanks and in any order, the relay takes the best. | New: `iroh_relay_tests`, "whichever versions a client offers beside ours, in whatever order, ours is taken". A list over several header lines: `server_tests`, "a relay answers what is not a client in plain HTTP" |
| `test_subprotocol_negotiation_rejects_unsupported` | No common version: HTTP 426, with the versions there are. | `server_tests`, "a relay answers what is not a client in plain HTTP" |
| `test_set_relay_urls_binds_v3_to_the_new_urls` | A signed answer to the relay's question counts only for the relay's own URLs, and these can change while it runs. | `server_tests`, "a login for another relay, or with somebody else's signature, is turned away". Changing them: `settings_tests`, "a relay gets other URLs while it runs: a login counts for these alone, and whoever is in stays" |
| `test_server_basic` | Two clients talk, and after the relay's end neither can. | `server_tests`, "packets go to the newest connection of an id"; `crew_tests`, "a relay with several threads ends when it is cancelled, and lets everybody go" |
| `test_server_replace_client` | A second connection of one id gets its packets, and can send. | `server_tests`, "packets go to the newest connection of an id, and who leaves is announced" |
| `test_establish_timeout` | A client that stops half-way in is let go, and one that got in stays. | `server_tests`, "a relay lets go of clients that do not log in or fell silent" |
| `captive_portal_silent`, `captive_portal_partial_headers`, `relay_before_tls`, `relay_before_http`, `relay_partial_http_headers`, `relay_waiting_for_auth`, `relay_partial_auth` | The same for every step at which a client can stop. | New: `iroh_relay_tests`, "whoever stops on the way in is let go, however far they came". **Different on purpose**: ours gives 10 seconds for the whole way, iroh's 30, so that a stranger holds a place for less time |
| `accept_errors_back_off` | Out of files, the relay asks for callers about once a second and not all the time, and recovers. | New: `iroh_relay_tests`, "a relay without files for more callers asks again once a second", with a system that says it has none |
| `unknown_token_is_denied`, `token_added_at_runtime_is_admitted`, `revoked_token_disconnects_its_connection`, `revoked_token_cannot_reconnect` | Who may use a relay can change while it runs, and counts at once. | New: `iroh_relay_tests`, "a token counts from when it is given out until it is taken back" |
| `revoked_token_disconnects_every_endpoint_connection` | Of one endpoint's connections only those go that came with the token which was taken back. | New: `iroh_relay_tests` and `server_tests`, by the connection's number |
| `disconnected_connections_are_pruned` | The relay forgets whoever left. | `server_tests`, "a relay takes only so many clients"; `crew_tests`, "senders race those who leave, and nothing is left of them" |
| `relay_embed_axum`, `relay_embed_hyper` | The relay runs inside another web server. | Not ours: these are Rust's web servers. `Admission.answer` serves other pages beside the relay |

### `iroh-relay/src/server/client.rs`, `clients.rs`, `streams.rs`, `resolver.rs`

| iroh's test | It proves | Here |
|---|---|---|
| `test_client_actor_basic` | A client gets packets, hears who left and has its ping answered. | `server_tests`, "packets go to the newest connection of an id, and who leaves is announced"; the ping as above |
| `actor_exits_when_client_leaves_pongs_unread`, `unread_pongs_hold_back_further_pings` | A client that asks and never reads the answers can't fill the relay's memory. | **Different on purpose**: iroh stops reading and then lets it go. Ours goes on reading and drops what finds no place. That takes no more memory, and the client's packets for others go on. New: `iroh_relay_tests`, "answers that nobody reads take a bounded place, and pings go on being read" |
| `shutdown_completes_while_client_leaves_pongs_unread` | Such a client does not hold up the relay's end. | `crew_tests`, "a relay with several threads ends when it is cancelled": it closes the connections and waits for nobody |
| `test_client_v1_protocol`, `test_client_v2_protocol`, `test_duplicate_endpoint_v1_receives_v1health` | Clients with an older version are served. | `server_tests`, "clients of every version share a relay, and each logs in and is told things in the way of its own", "a relay speaks an older version only when it is told to, and then the newest that the client knows". Our client speaks them to a relay that is named as old: `link_tests`, "only a relay that is named as old is offered older versions" |
| `test_duplicate_endpoint_v2_receives_health` | The older of two connections with one id is told. | `server_tests`, "packets go to the newest connection of an id" |
| `test_rate_limit`, `test_rate_limit_notice`, `test_ratelimiter`, `test_ratelimiter_live_update`, `test_bucket_high_refill`, `smoke_test_bucket_high_consume` | A client may send only so much a second, is told when that is too much, and the limit can change while the relay runs. | `server_tests`, "a client may say so much a second, however large its pieces are", "a client over its rate costs an idle relay nothing"; `crew_tests`, "a client over its rate is slowed down, by step and with threads". Changing the limit: `settings_tests`, "a relay gets another rate while it runs, also for those that are in, and none lifts it" |
| `test_clients` | The relay forgets a client that is told to go. | `server_tests`, "packets go to the newest connection of an id, and who leaves is announced" |
| `test_full_queue_drops_are_counted` | What a full queue drops is counted. | `crew_tests`, "a relay counts who comes, what they say to each other and what it drops, by step and with threads" |
| `test_clients_same_endpoint_id` | The newer connection of an id gets its packets. Once it is gone the older one does and is told that it is healthy. | `server_tests`, "packets go to the newest connection of an id, and who leaves is announced" |
| `test_unsendable_packet_is_dropped` | A packet that no frame holds is dropped, and the next one arrives. | Not ours: a packet is passed on in the frame it came in, which keeps its length |
| `test_peer_gone_notification` | Whoever got packets from an id hears that it left. | The same test |
| `text_frames_log_one_warning_at_most` | Text ends the connection and doesn't fill the log. | New: `iroh_relay_tests`, "a client that breaks the rules of a WebSocket or of the relay is let go, and nobody else" |
| `failed_reload_is_retried_before_next_interval` | A renewed certificate is read while the relay runs, and again soon when that fails. | Different: iroh reads the files again once a day, and a minute after it failed. Our relay takes a new certificate from the app while it runs, with `RelaySettings.set_cert`; when to read the files is up to the app. A bad one is refused, and the one before goes on: `settings_tests`, "a relay gets another certificate while it runs, a bad one changes nothing, and whoever is in keeps the old one" |

### `iroh-relay/src/protos`

| iroh's test | It proves | Here |
|---|---|---|
| `test_relay_client_frames_snapshot`, `test_client_relay_frames_snapshot` | The bytes of every frame. | `pkg/iroh/relay_tests`, "frames from the relay decode as iroh encodes them", "frames to the relay are the bytes iroh expects". Our client passes over the old health text of version 1, and our relay never sends it |
| `regression_client_to_relay_undersized_datagram_rejected` | A frame that ends after its type is refused and is no crash. | `pkg/iroh/relay_tests`, "the relay passes a client's packets on under the sender's id" |
| `relay_client_frame_roundtrip`, `client_relay_frame_roundtrip` | What one side writes the other reads. | `pkg/iroh/relay_tests`, "the relay's own frames come back out of the client's decoder", "the relay passes a client's packets on" |
| `client_to_relay_frame_size_limit` | 65,536 bytes are a frame, one more is none, for one packet and for several in one. | New: `iroh_relay_tests`, "a frame may be empty or 65,536 bytes long, and a longer one costs nobody but its sender the connection" |
| `relay_client_frame_encoded_len`, `client_relay_frame_encoded_len`, `datagrams_encoded_len` | A frame's length is known before it is written. | Not ours: nothing here says a length beforehand |
| `client_relay_frame_decode_no_panic`, `relay_client_frame_decode_no_panic` | No bytes crash the decoder: made up, changed or cut. | `pkg/iroh/relay_tests`, "cut-off and unknown frames never trap". New: `pkg/iroh/iroh_relay_tests`, "a frame that was cut or changed in one byte never traps, and is no login" |
| `v1health_rejected_in_v2`, `status_rejected_in_v1` | Each version has its own frames. | **Different on purpose**: our client reads every frame it knows from a relay of any version, and passes over the old health text of the first. That does no harm, since the login goes by the version alone |
| `test_handshake_via_challenge`, `test_handshake_v3_via_challenge`, `test_client_auth_roundtrip`, `test_challenge_verification` | A signature under the relay's question proves the id. | `pkg/iroh/relay_tests`, "the relay believes a login only for its own challenge and URL" |
| `test_handshake_v3_rejects_signature_for_other_relay`, `test_challenge_verification_binds_url` | A signature made for one relay is worth nothing at another. | The same test; `server_tests`, "a login for another relay, or with somebody else's signature, is turned away" |
| `test_handshake_with_auth_positive`, `test_handshake_with_auth_negative` | Who proved an id may still be refused. | `server_tests`, "nobody gets in unless they are listed or bring the token" |
| `test_handshake_via_shared_secrets`, `test_handshake_v3_via_shared_secrets`, `test_handshake_via_shared_secret_with_auth_negative`, `test_km_client_auth_roundtrip`, `test_key_material_verification` | Over TLS a client can prove its id with its first request, by a secret that both ends of the TLS connection know. | `server_tests`, "a proof made on one connection lets its maker in there at once, and is worth nothing anywhere else"; `interop_tests`, "over TLS iroh's relay takes our proof with the first request, and ours takes iroh's" |
| `test_handshake_mismatching_shared_secrets`, `test_handshake_challenge_fallback`, `test_handshake_v3_mismatching_shared_secrets` | When that secret does not fit, as behind a proxy, the question is asked. | `server_tests`, "a proof made on one connection lets its maker in there at once, and is worth nothing anywhere else": one from another connection, a forged one and nonsense are all asked |
| `test_handshake_version_mismatch_fails` | Two sides that mean different versions don't get along by mistake. | `iroh_endpoint_tests`, "a relay that speaks no version of ours is reported"; `server_tests`, "a relay answers what is not a client in plain HTTP" |
| `split_halves_are_both_woken_after_ping_sink`, `split_halves_are_both_woken_after_ping_stream`, `failed_pong_flush_ends_the_stream` | Reading and writing by two tasks wake each other. | Not ours: one thread reads and writes a connection |

### `iroh-relay/src/client.rs`, `client/tls.rs`, `quic.rs`, `http.rs`, `relay_map.rs`, `main.rs`

| iroh's test | It proves | Here |
|---|---|---|
| `protocol_negotiation` | Which version two sides agree on, for every pair of the oldest that each takes. | Our client: `link_tests`, "only a relay that is named as old is offered older versions, one after the other, and only if it asks for another one". Our relay: `server_tests`, "a relay speaks an older version only when it is told to, and then the newest that the client knows" |
| `rejects_downgrade_before_signing` | A relay that names a version we did not ask for gets no signature. | `iroh_endpoint_tests`, "a relay that speaks no version of ours is reported"; `link_tests`, "a relay that does not say which version it speaks is refused at once, and before we sign" |
| `oversized_payload_does_not_disconnect_recipient` | Whoever sends a longer frame is let go. The one it was for sees nothing of it and hears from others as before. | New: `iroh_relay_tests`, "a frame may be empty or 65,536 bytes long, and a longer one costs nobody but its sender the connection" |
| `tries_addresses_until_one_connects`, `falls_back_from_unreachable_preferred_family` | The addresses of a relay are tried until one answers, whichever family it is of. | `server_tests`, "a relay whose name has several addresses is found at the one that answers" |
| `errors_when_all_addresses_unreachable` | None answers: an error. | `status_tests`, "why a relay does not take us stands there until it does" |
| `errors_when_nothing_resolves` | No address for its name: an error. | `link_tests`, "a relay's name is asked for once, waited for with a bound" |
| `proxy_authorization_uses_standard_base64`, `proxy_authorization_decodes_credentials` | A proxy's URL becomes the login that is sent to it. | `networks_tests`, "a proxy's login goes along, and nothing in it becomes a line of its own" |
| `proxy_credentials_are_not_logged` | That login is in no log. | `link_tests`, "a proxy that is not there, has no address or says nothing is named as such, and its login is not" |
| `quic_endpoint_basic` | A client learns its address by QUIC. | `discovery_tests`, "each socket learns its address by QUIC" |
| `qad_server_accepts_no_datagrams` | Who answers there takes no messages. | New: `iroh_relay_tests`, "the keys of a question for our address hold against a quantum computer, and whoever answers takes no messages" |
| `qad_client_accepts_no_streams` | Whoever tells us our address can open no streams to us. | `discovery_tests`, "each socket learns its address by QUIC" |
| `test_qad_client_closes_unresponsive_fast` | A question that nobody answers does not hold up the end. | New: `iroh_relay_tests`, "a question for our address that nobody answers does not hold up closing" |
| `test_qad_connect_delayed` | An answer that comes two seconds late still counts. | New: `iroh_relay_tests`, "an answer to the question for our address counts although it comes two seconds late" |
| `paths_join_onto_the_relay_url` | A relay may lie below a path. | New: `pkg/iroh/iroh_relay_tests`, "the pages of a relay lie below its URL" |
| `all_is_exhaustive` | The list of versions has them all. | Not ours: a test of Rust's own list. `link_tests`, "only a relay that is named as old is offered older versions" goes through all three |
| `relay_map_extend`, two examples in `relay_map.rs` | A list of relays is made of URLs and can be added to. | Not ours: `Config.relays` is a plain list |
| Two examples in `server/http_server.rs`, one in `tls.rs` | TLS settings of an app's own. | Not ours: they are Rust's types. `Config.roots` and `Relay.ca_sha256` say whom to trust |
| `test_relay_urls_tls_fallback`, `test_min_protocol_version_config`, `test_rate_limit_config`, `test_rate_limit_default`, `test_access_config`, `test_access_token_empty_is_rejected`, `test_enable_relay_config` | What iroh's relay program reads from its file. | Not ours: there is no such program and no file. `RelayServerConfig` is made in code |

### `iroh/src/socket/transports/relay.rs`, `relay/actor.rs`

| iroh's test | It proves | Here |
|---|---|---|
| `test_relay_datagram_queue`, `woken_sender_waits_again_when_another_takes_the_slot`, `waiting_senders_fail_once_receiver_drops` | The queue between two tasks loses nothing and wakes who waits. | Not ours: one thread does the work of an endpoint, without such a queue |
| `relay_recv_outputs_are_contiguous_after_drops`, `relay_recv_wakes_after_exhausting_drop_budget` | Packets that are empty or too long for QUIC are left out, and those behind them are read. | Not ours, for the same reason. That such packets do no harm: `interop_tests`, "at iroh's relay neither the longest message nor an empty packet costs us our connection to it" |
| `close_all_active_relays_survives_a_cancelled_task`, `test_prio_inbox_answered_during_backoff`, `test_home_relay_watch_url_guard` | The tasks for the single relays don't get in each other's way. | Not ours: relays have no tasks of their own |
| `no_preferred_relay_demotes_home_relay` | When no relay answers any more, none is ours. | `home_tests`, "the nearest relay is taken, and another only when it is much nearer or ours is gone" |
| `test_active_relay_reconnect` | After a change of network the connection to the relay is looked at: when its address is gone a new one is made at once, else the relay is asked whether it is there. | `networks_tests`, "a relay that no longer answers is given up after 20 seconds, and after a change of network after 5", "after a change of network a relay is dialled again at once if our address on the way to it is gone" |
| `test_active_relay_inactive`, `undialable_relay_actor_exits_when_inactive` | A relay that is not ours and that nobody uses is let go after a minute. | `dial_tests`, "a relay that a peer names is dialled only for whoever has one, … and not kept" |
| `undialable_relay_does_not_stall_relay_actor_on_network_changes`, `undialable_relay_does_not_block_datagrams_to_other_relays` | A relay that can't be reached holds up no other. | New: `iroh_relay_tests`, "relays that cannot be reached do not hold up what goes through another" |
| `active_relay_answers_routes_and_exits_when_server_ignores_close` | A relay that has frozen does not hold up the end. | New: `iroh_relay_tests`, "a relay that has frozen does not hold up closing" |
| `test_ping_tracker` | A question that is not answered in time is noticed, once. | `link_tests`, "a relay that lets us in and hangs up is dialled ever less often". `networks_tests`, "a relay that no longer answers is given up after 20 seconds, and after a change of network after 5" |

## Direct paths

iroh's tests of these run on Linux with simulated routers. Ours have a town in one process and in made-up time, in `iroh_paths_tests`: routers of four kinds, slow lines, losses, and networks that come and go. Every packet of it stays on 127.0.0.1 or ::1. The relay is not slowed down there, and an app that changes the network says so with `network_changed`.

### `iroh/tests/patchbay.rs`, `iroh/tests/patchbay`

| iroh's test | It proves | Here |
|---|---|---|
| `holepunch_simple`, `nat_none_x_none`, `nat_none_x_open`, `nat_none_x_moderate`, `nat_none_x_strict`, `nat_open_x_none`, `nat_open_x_open`, `nat_open_x_moderate`, `nat_open_x_strict`, `nat_moderate_x_none`, `nat_moderate_x_open`, `nat_moderate_x_moderate`, `nat_strict_x_none`, `nat_strict_x_open` | Two behind these routers begin on the relay and go direct. | New: `iroh_paths_tests`, "behind every pair of routers that can be got through, a connection goes direct, and else it stays on the relay" |
| `nat_moderate_x_strict`, `nat_strict_x_moderate`, `nat_strict_x_strict` | The same for these, which iroh can't do either and leaves out. | The same test: they stay on the relay, and talk |
| `add_faster_link_client`, `add_faster_link_server` | A faster network that comes later is taken. | New: `iroh_paths_tests`, "a connection goes to a faster path that comes later, if it is faster by 5 ms there and back" |
| `link_outage_recovery_client`, `link_outage_recovery_server`, `relay_reconnect_link_outage_client`, `relay_reconnect_link_outage_server` | After five seconds without a network a connection goes on, and is direct again where it can be. | New: `iroh_paths_tests`, "a connection outlives five seconds without a network" |
| `hard_nat_to_holepunchable_client`, `hard_nat_to_holepunchable_server` | Whoever leaves a router that nobody gets through for another one goes direct. | New: `iroh_paths_tests`, "whoever leaves a router that cannot be got through for one that can goes direct" |
| `holepunch_many_addrs_client_8`, `holepunch_many_addrs_server_8`, `holepunch_many_addrs_client_16`, `holepunch_many_addrs_server_16`, `holepunch_many_addrs_client_32`, `holepunch_many_addrs_server_32` | Addresses where nobody is don't keep two from going direct. | New: `iroh_paths_tests`, "32 addresses at which nobody is do not keep two from finding each other", on both sides at once |
| `degrade_server_good_wifi`, `degrade_server_congested_wifi`, `degrade_server_weak_4g`, `degrade_server_slow_3g`, `degrade_server_congested_cellular`, `degrade_server_very_bad_cellular`, `degrade_server_satellite`, `degrade_server_barely_usable`, `degrade_server_absurd`, `degrade_client_good_wifi`, `degrade_client_congested_wifi`, `degrade_client_weak_4g`, `degrade_client_slow_3g`, `degrade_client_congested_cellular`, `degrade_client_very_bad_cellular`, `degrade_client_satellite`, `degrade_client_barely_usable`, `degrade_client_absurd` | Two go direct over an ever worse line. iroh leaves out six of them, which fail or don't always pass. | New: `iroh_paths_tests`, "two find each other over a bad line that loses packets in rows" and "… one by one", with iroh's nine lines, without their jitter |
| `relay_connect_ipv4`, `relay_connect_ipv6` | The relay is reached over either family. | New for IPv6: `iroh_paths_tests`, "a relay is reached over IPv6 alone, too". IPv4: every other test there |
| `relay_udp_blocked_both`, `relay_udp_blocked_server`, `relay_udp_blocked_client` | Where UDP doesn't get through on one side or both, the relay carries everything. | New: `iroh_paths_tests`, "without UDP on either side a connection lives on the relay" |
| `relay_reconnect_relay_restart` | After a restart of the relay the same connection goes on. | New: `iroh_paths_tests`, "a connection on the relay goes on once the relay is back after a restart" |
| `sticky_direct_survives_outage` | A stream that is bound to the direct path waits while that is gone and doesn't go through the relay. | `direct_tests`, "a relayed connection goes direct, and back to the relay when the direct path is cut" |
| `switch_client_v4_to_v4`, `switch_client_v4_to_v6`, `switch_client_v4_to_dual`, `switch_client_v6_to_v4`, `switch_client_v6_to_v6`, `switch_client_v6_to_dual`, `switch_client_dual_to_v4`, `switch_client_dual_to_v6`, `switch_client_dual_to_dual`, `switch_server_v4_to_v4`, `switch_server_v4_to_v6`, `switch_server_v4_to_dual`, `switch_server_v6_to_v4`, `switch_server_v6_to_v6`, `switch_server_v6_to_dual`, `switch_server_dual_to_v4`, `switch_server_dual_to_v6`, `switch_server_dual_to_dual` | A connection goes along when one side changes the network, whatever family there is before and after. | New: `iroh_paths_tests`, "a connection goes with whoever changes the network, over IPv4 and IPv6". That the machine notices the change by itself: `networks_tests`, "an endpoint notices by itself that the machine is elsewhere, unless it is told not to" |
| `lan_switch_advertises_new_addr_without_relay` | An endpoint without a relay names its new address at once and the old one no more. | New for what `address` says: `iroh_paths_tests`, "an endpoint says its new addresses after each change of the network". The event for it is new, too: "an endpoint tells its app of its new addresses after each change of the network, without a relay too" |

### `iroh/src/socket.rs`

| iroh's test | It proves | Here |
|---|---|---|
| `test_two_devices_roundtrip_noq_small`, `test_two_devices_roundtrip_noq_large` | A few bytes and 10 KB there and back, whoever dials. | `wait_tests`, "a question, a long answer, and why it ended, over the network" |
| `test_regression_network_change_rebind_wakes_connection_driver` | A dial right after a change of network works. | New: `iroh_paths_tests`, "a new connection comes up right after a change of the network, and does not wait for a relay that hangs" |
| `test_two_devices_roundtrip_network_change_only_a`, `test_two_devices_roundtrip_network_change_a_and_b` | 10 KB there and back while the network changes again and again. | New: `iroh_paths_tests`, "a transfer lives through one change of the network after another, on one side or on both" |
| `test_two_devices_setup_teardown` | Endpoints can be opened and closed ten times over. | Every test in `iroh_paths_tests` with a loop does that |
| `test_direct_addresses` | An endpoint knows its own addresses. | New: `iroh_paths_tests`, "an endpoint says its new addresses after each change of the network" |
| `test_try_send_no_send_addr` | A dial to nobody ends, and the next one to somebody else works. | `dial_tests`, "a dial that leads nowhere ends once" |
| `test_try_send_no_udp_addr_or_relay_url` | A dial with a dead address fails, and works once the right one is known. | `dial_tests`, "a dial tries an address that is named only later" |

### `iroh/src/socket/biased_rtt_path_selector.rs`

| iroh's test | It proves | Here |
|---|---|---|
| `ipv6_wins_over_ipv4_within_bias` | IPv6 is taken unless IPv4 is clearly faster. | New: `iroh_paths_tests`, "IPv6 is taken where it is as fast, IPv4 where that is faster, and any direct path before the relay" |
| `primary_wins_over_backup_regardless_of_rtt` | A direct path goes before the relay, however slow. | The same test, with a round trip of up to 800 ms |
| `same_tier_only_switches_with_significant_rtt_diff` | A path in use is left only for one that is faster by 5 ms. | New: `iroh_paths_tests`, "a connection goes to a faster path that comes later, if it is faster by 5 ms there and back" |
| `no_current_path_selects_best`, `empty_paths_returns_none` | The fastest is taken at first, and none where there is none. | The first test of these; "without UDP on either side a connection lives on the relay" |

### `iroh/src/net_report.rs`, `net_report/probes.rs`, `net_report/reportgen.rs`

| iroh's test | It proves | Here |
|---|---|---|
| `relay_tls_server_names`, `qad_probe_accepts_ipv6_literal_relay_url` | A relay may be named by an IPv6 address, and is asked for our address there. | New: `iroh_paths_tests`, "a relay that is named by an IPv6 address tells us ours" |
| `test_basic` | A report knows that there is UDP, our public address and the nearest relay. | `early_tests` for UDP; `discovery_tests`, "each socket learns its address by QUIC"; `home_tests`, "one of several relays becomes ours at once" |
| `test_add_report_history_set_preferred_relay` | Which relay is taken after several rounds of measuring. | New: `iroh_paths_tests`, "which of two relays is taken over several rounds". Both go by the best time of five minutes: `home_tests`, "the best time of the last five minutes counts, however many rounds there were". **Different on purpose**: iroh measures every 20 to 26 seconds, ours every five minutes, to spare the battery |
| `test_initial_probeplan`, `test_initial_probeplan_some_protocols` | Relays are asked by HTTPS after 200, 300 and 400 ms, in case nobody answers over QUIC. | `home_tests`, "the relays are asked by QUIC first, and by HTTPS after 200 ms where nothing came", "no more than five relays are measured by QUIC". **Different**: ours asks each relay once in a round by HTTP(S), and at once if it can't be asked by QUIC. iroh asks up to three times, and no more at all once two relays have answered by QUIC |
| `test_measure_https_latency` | How far a relay is gets measured by HTTPS. | `link_tests`, "the time a relay takes counts from when it was asked, also with TLS" |
| `test_measure_https_latency_via_proxy` | That goes through the proxy, too. | New: `iroh_paths_tests`, "how far relays are is asked through the proxy, too" |
| `test_probes_ignore_env_proxy` | A proxy in the environment is not used by itself. | Not ours: only the proxy in `Relay.proxy` is used. An app that wants the one of the environment asks for it |
| `test_qad_probe_v4` | The relay tells us our address by QUIC. | `discovery_tests`, "each socket learns its address by QUIC" |

### `iroh/src/socket/remote_map.rs`, `remote_state.rs`, `path_state.rs`, `transports.rs`, `transports/ip.rs`

| iroh's test | It proves | Here |
|---|---|---|
| `blocked_relay_does_not_delay_direct_initial` | A relay that takes nothing doesn't hold up the direct way of a dial. | New: `iroh_paths_tests`, "a new connection comes up right after a change of the network, and does not wait for a relay that hangs" |
| `pending_initial_send_does_not_block_remote_actor_inbox`, `uncongested_initial_send_keeps_remote_actor_responsive`, `pending_initial_sends_are_cancelled_on_shutdown`, `pending_initial_sends_expire_without_sending_late_packets`, `congested_initial_sends_have_bounded_pending_work`, `poll_cleanup_preserves_restarted_sender` | The task for one peer neither hangs nor gets lost while the relay's queue is full. | Not ours: a peer has no task of its own |
| `test_prune_under_max_paths`, `test_prune_at_max_paths_no_prunable`, `test_prune_failed_holepunch`, `test_prune_keeps_most_recent_inactive`, `test_prune_mixed_must_and_can_prune`, `test_prune_relay_paths_not_counted`, `test_prune_preserves_never_dialed`, `test_prune_all_paths_failed` | Of a peer's addresses about 30 are kept, first those that worked. | **Different on purpose**: a dial tries 16 addresses, and QUIC keeps 32 for a connection. The peer names them, so a longer list would let it choose how many hosts we send to. For a minute after a connection ours keeps up to four ways that it used: `recent_tests`, "of a peer only the ways that a connection went are kept, not what it or a server named, and only so many peers" |
| `test_insert_open_path`, `test_abandoned_path` | A path that opened or was given up is known and counted as such. | Not ours, for the same reason. Which paths there are: `direct_tests`, "a relayed connection goes direct" |
| `empty_insert_does_not_drain_pending`, `address_lookup_finished_empty_emits_no_results` | A dial by id waits for the lookup, and ends when that finds nothing. | `lookup_tests`, "a dial by id ends when nobody knows the peer", "of several lookup servers one is enough" |
| `ready_custom_transports_are_polled_fairly` | No way of an app's own keeps another from its turn. | Not ours, by decision |
| `open_senders_stop_batching_after_a_refused_segmented_send` | Where the system can't send packets in bursts, they go one by one. | Not ours: bquic sends the bursts |
| `dropped_relay_transmit_releases_send_queue_slot` | A task that sends nothing holds no place in the queue to the relay. | Not ours: there is no such queue |
| `test_bind_sorting` | Of several sockets of one family the one with the narrowest network goes first. | **Different on purpose**: the system's routing table decides, which stays right when the network changes. `networks_tests`, "of two sockets of one family the one that fits the address sends" |

## Lookups and records

biroh asks lookup servers and publishes there, and has no lookup server of its own. In our tests iroh's own server or a small stand-in is asked, on this machine.

### `iroh/src/address_lookup.rs`, `address_lookup/memory.rs`, `address_lookup/pkarr.rs`

| iroh's test | It proves | Here |
|---|---|---|
| `address_lookup_simple_shared`, `address_lookup_simple_shared_with_arc` | An id is enough for a dial when a lookup knows the peer. | `lookup_tests`, "an app that looks up peers itself is asked, and its answer connects"; `pkg/iroh/memory_tests`, "with a lookup an id is enough, for whoever says where it is" |
| `address_lookup_combined_with_empty_and_right`, `address_lookup_combined_with_empty_and_wrong`, `address_lookup_succeeds_after_other_resolver_errors` | One lookup that knows better is enough beside others that know nothing, know something wrong or fail. | New: `iroh_lookup_tests`, "an old address, and servers that know an old one, refuse or say nothing, do not keep a dial from the server that knows" |
| `address_lookup_with_wrong_existing_addr` | A dial that was given an old address asks the lookups, too. | The same test |
| `address_lookup_combined_wrong_only` | A wrong address alone leads nowhere, and the dial ends. | `dial_tests`, "a dial that leads nowhere ends once" |
| `concurrent_connects_not_blocked_by_slow_lookup`, `concurrent_connects_do_not_race_on_empty_resolve` | A lookup without an answer holds up no dial to anybody else, and two dials at once to one peer both wait for theirs. | New: `iroh_lookup_tests`, "a peer that nobody finds holds up no other dial, two at once to one peer both connect, and the first ends after ten seconds" |
| `pending_resolve_survives_actor_idle_timeout` | A dial waits for its lookup for more than a minute. | New: `iroh_lookup_tests`, "a dial waits for the app's own lookup as long as the app wants, and servers get ten seconds". The servers that we ask ourselves get ten seconds in all; iroh gives a name server three for each question |
| `address_lookup_metrics` | Lookups are counted, those that failed and what each service did. | `lookup_tests`, "of several lookup servers one is enough, and only when all have said no the dial is over", and `iroh_lookup_tests`, "a dial waits for the app's own lookup as long as the app wants, and servers get ten seconds". iroh counts by kind of service, ours by server, with one row for the app: `Endpoint.lookup_counts` |
| `concurrent_address_lookup_addr_filter` | What is published can be the relay alone. | `pkg/iroh/memory_tests`, "only IP addresses, or only the relay, may be said, but nothing at all is no choice"; `lookup_tests`, "an app chooses what a lookup server says of it" |
| `dns_resolve`, `pkarr_publish_dns_resolve`, `pkarr_publish_dns_address_lookup` | What an endpoint publishes over HTTP, its text too, is found through a name server, and leads to a connection. | `lookup_tests`, "finds an iroh endpoint by its id, and is found, through iroh's own name server" |
| `test_basic` in `memory.rs` | An app can say where a peer is, and take that back. | `pkg/iroh/record_tests`, "a book adds what it is told, and forgets by who said it" (`known`) |
| `test_provenance` | An address says who named it. | `lookup_tests`, "an app that looks up peers itself is asked, and its answer connects" |
| `resolver_uses_endpoint_proxy` | A lookup server is asked through the proxy. | New: `iroh_lookup_tests`, "a lookup server is asked through the proxy that is named for it". One for the whole endpoint: `networks_tests`, "the endpoint's proxy leads to every relay and lookup server, a peer's relay too, but not past a relay's own" |

### `iroh-dns/src`

| iroh's test | It proves | Here |
|---|---|---|
| `txt_attr_roundtrip`, `signed_packet_roundtrip` | A record gives back the relay, the addresses and the text that went in. | `pkg/iroh/record_tests`, "a record says where its signer is, and nobody can change it", "a record carries a text, which nobody else can change" |
| `test_from_txt_lookup` | Of several addresses in a name server's answer all count. | `pkg/iroh/record_tests`, "a name server's answer is read, and any other packet is not one", "entries that are not known are left out" |
| `txt_attr_roundtrip_with_custom_addr`, `signed_packet_roundtrip_with_custom_addr` | The same with addresses of an app's own transports. | Not ours, by decision |
| `builder_named_nameservers_carry_server_name` | A name server over TLS or HTTPS has a name that its certificate must be for. | `resolve_tests`, "a name server is asked by UDP, TCP, TLS and HTTPS", "a name server with a certificate for somebody else, or of somebody unknown, is not even asked" |
| `empty_fallback_list_uses_public_resolvers`, `disable_fallback_drops_the_public_resolvers`, `explicit_fallback_list_replaces_the_defaults` | Where the system names no name server, public ones are asked, unless the app says otherwise. | **Different on purpose**: ours never asks a name server that neither the app nor the system named, since that would tell a third party whom you look for |
| `stagger_basic` | A question that gets no answer is asked again beside the first, and the first good answer counts. | `resolve_tests`, "an answer that does not fit into UDP is fetched by TCP, and so is one that does not come", "a name server that cannot tell, hangs up or names more bytes than come is told of, and another is asked" |
| `jitter_test_zero`, `jitter_test_nonzero_lower_bound`, `jitter_test_nonzero_upper_bound` | The pauses in between vary by a fifth. | New: `iroh_lookup_tests`, "the pauses between questions to name servers vary by a fifth" |
| `custom_resolver` | An app can answer for names itself. | `live_tests`, `link_tests`, "a relay's name is asked for once, waited for with a bound": whoever drives the endpoint gets `LookUp` and answers with `found` |

### `iroh-base/src`

| iroh's test | It proves | Here |
|---|---|---|
| `test_from_str` | Keys and ids survive their text. | `pkg/iroh/identity_tests`, "keys, text forms and signatures match iroh", "a secret key survives its text and byte forms" |
| `test_regression_parse_endpoint_id_panic` | A text that is no id is refused and is no crash. | `pkg/iroh/identity_tests`, "parses what iroh parses and refuses the rest" |
| `test_public_key_postcard`, `public_key_postcard`, `public_key_json`, `signature_postcard`, `test_roundtrip_new_addr_type` | Ids, signatures and addresses survive two of Rust's formats. | Not ours: an app stores the bytes or the text, and nothing of these formats goes over the network |
| `test_custom_addr_roundtrip`, `test_custom_addr_serde_roundtrip`, `test_custom_addr_deserialize_is_canonical`, `test_custom_addr_deserialize_oversized_inline`, `test_endpoint_addr_deserialize_arbitrary_bytes`, `test_custom_addr_parse_errors` | The same for addresses of an app's own transports, and that no bytes crash whoever reads them. | Not ours, by decision |
| `test_relay_url_debug_display`, `test_relay_url_absolute`, `test_relay_url_signature_canonical` | A relay's URL has one spelling, and a full stop after its host stays until it is signed. | `pkg/iroh/relay_tests`, "relay URLs get one spelling" |
| `test_relay_url_path_trailing_slash`, `test_relay_url_deserialize_trailing_slash` | A path ends with a slash, and a query stays until the URL is signed. | The same test |
| An example in `key.rs` | A secret key can be made of random bytes. | `pkg/iroh/identity_tests`, "generated keys differ" |

### `iroh-dns-server`

| iroh's test | It proves | Here |
|---|---|---|
| `pkarr_publish_dns_resolve` in `lib.rs`, `integration_smoke`, `default_binds_reachable_v4_and_v6` | A record that comes over HTTP is there over DNS, by both families. | Not ours: there is no such server here. That we get along with iroh's: `lookup_tests`, "finds an iroh endpoint by its id, and is found, through iroh's own server over HTTP", "… through iroh's own name server" |
| `integration_mainline` | The server also finds records in the BitTorrent DHT. | Not ours, for the same reason. An app that wants the DHT can answer `Seek` |
| `missing_type_at_existing_name_is_nodata`, `store_eviction`, `future_dated_packet_is_not_kept_past_eviction`, `dht_zone_insert_cost_is_independent_of_cache_size`, `dht_cache_metric_counts_zones`, `missing_record_lookup_keeps_cached_zone`, `undecodable_packet_gets_refused_and_stays_in_cache`, `cache_miss_decodes_outside_the_cache_lock`, `record_set_append_origin_does_not_compare_records`, `record_set_append_origin_keeps_record_ttls`, `serialize_deserialize_roundtrip`, `deserialize_old_format_without_last_seen_prefix`, `remove_in_memory` | What the server keeps, for how long, and how it answers from that. | Not ours: there is no such server here |
| `test_listen_backlog`, `server_rejects_unfinished_request_body`, `test_idle_connection_closed`, `test_doh`, `test_https_key_exchange_post_quantum_hybrid`, `test_https_key_exchange_classical_client`, `pkarr_put_body_releases_read_buffers`, `dns_query_body_releases_read_buffers`, `test_handshake_timeout` | Its web server takes no harm from slow or strange clients. | Not ours, for the same reason. For our relay: "Relay server and client" |
| `ipv6_addresses_of_one_prefix_share_rate_limit`, `smart_rate_limit_keys_on_forwarded_address`, `simple_rate_limit_ignores_forwarded_address`, `ipv4_mapped_peers_keep_their_own_key`, `ipv6_networks_keep_their_own_key` | Whose requests it counts together. | Not ours, for the same reason. How our relay counts hosts: `server_tests`, "those who do not log in keep nobody out" |

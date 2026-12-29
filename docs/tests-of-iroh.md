# iroh's tests and ours

Every test of iroh 1.7.0, what it proves, and what proves the same here. iroh's behaviour is the specification, so a line without an answer is work to do.

The last column says one of these:

- **A test of ours**, by file and name. Files without a folder are in `pkg/iroh/live`. A name is cut short where that is enough to find it.
- **New**: the test was written for this table.
- **Not there**: biroh can't do it yet. The word after it is the part of 0.4 that brings it: *networks* or *relays*.
- **Different**: both behave otherwise, and how.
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
| `endpoint_relay_map_change` | After a change of relay the address names the new one, and a dial works there. | New: `iroh_endpoint_tests`, "endpoints that change to another relay are reached there", with `set_relay`. Adding and removing single relays: not there, *relays* |
| `removed_relay_stops_being_home_relay` | A relay that is taken off the list is no longer in the address. | `live_tests`, "whoever drives the endpoint hangs up a relay that was changed", with `set_relay`. `remove_relay`: not there, *relays* |
| `endpoint_bidi_send_recv` | Two endpoints dial each other at once by id, and both connections work. | New: `iroh_endpoint_tests`, "two endpoints that dial each other at the same moment by their ids get both connections" |
| `endpoint_unreachable_relay_direct_connect_succeeds` | A dead relay doesn't hold up a direct dial. | New: `iroh_endpoint_tests`, "a relay that is dead or says nothing does not hold up a direct dial" |
| `test_direct_addresses_no_qad_relay` | Local addresses are known without anybody outside. | New: `iroh_endpoint_tests`, "an endpoint listens where it is told and nowhere else" |
| `test_external_addr` | Addresses that the app names are published, and can be added and removed while running. | Not there: *networks*. So far only what `Config.external` refuses is tested (`early_tests`, "an external address says where, whole") |
| `graceful_close` | The code and the reason arrive though the endpoint closes at once. | New: `iroh_endpoint_tests`, "why a connection ended is heard though its endpoint is closed at once" |
| `metrics_smoke` | Numbers are counted at both ends. | `early_tests`, "who was here before is heard before the handshake is over" (its last lines). The text format of Prometheus is not ours: `Counters` is a plain struct |
| `connect_multiple_alpn_negotiated` | Of several protocols the one is spoken that whoever accepts likes best, whatever the order of the dial. | New: `iroh_endpoint_tests`, "of several protocols the one that whoever accepts likes best is spoken" |
| `watch_net_report` | There is a report on the network. | `early_tests`, "who was here before is heard before the handshake is over" (`report`). What is in it beyond UDP: not there, *networks* |
| `connect_multi_time` | The first dial to each of 32 peers isn't 20 times slower than the second. | New: `iroh_endpoint_tests`, "the first dial to a peer is not much slower than the next" |
| `test_custom_relay` | An endpoint takes relays of one's own, one or several. | `home_tests`, "one of several relays becomes ours at once" |
| `test_bind_addr_clear` | It listens at the one address that was named. | New: `iroh_endpoint_tests`, "an endpoint listens where it is told and nowhere else, and not at all where somebody else does" |
| `test_bind_addr_no_clear`, `test_bind_addr_default`, `test_bind_addr_nonzero_prefix`, `test_bind_addr_prefix_len_0_not_default` | Which of iroh's own two sockets an address of the app replaces, by its prefix. | Not ours: `Config.listen` is the whole list, and nothing is added to it |
| `test_bind_addr_badport` | A port that is taken is an error. | New: the test for `test_bind_addr_clear` |
| `test_bind_addr_badport_notrequired`, `test_bind_addr_badport_default_notrequired`, `test_bind_addr_badport_notrequired_no_other_transports` | A socket can be marked as one that may be missing. | Not there: *networks*. So far only `[::]` beside another address may be missing |
| `connect_via_relay_becomes_direct_and_sends_direct` (off, flaky) | Once there is a direct path, most bytes go there. | `direct_tests`, "a relayed connection goes direct, and back to the relay" (200,000 bytes, of which less than a tenth on the relay) |
| `same_endpoint_id_relay` | Of two endpoints with one key the later one gets what comes, and the earlier one is told once. | `server_tests`, "packets go to the newest connection of an id, and who leaves is announced" and "two endpoints with one key take turns at the relay ever more slowly". **Different**: iroh's earlier one stays logged in and hears nothing until the later one leaves. Ours logs in again after a pause that doubles each time, and then the later one is told |
| `test_closed_endpoint_behaviour` | No call on a closed endpoint does harm. | New: `iroh_endpoint_tests`, "a closed endpoint refuses every call" |
| `test_closed_endpoint_unpolled_accept_fut`, `test_closed_endpoint_polled_accept_fut` | Whoever waits for a caller stops when the endpoint is closed. | `live_tests`, "what another task asks for is done while one waits"; `wait_tests`, "what cannot come any more ends the wait" |
| `test_endpoint_online_add_relay` | An endpoint without a relay is online once it gets one. | `live_tests`, "whoever drives the endpoint hangs up a relay that was changed, and comes back to it", with `set_relay`. `add_relay`: not there, *relays* |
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

Our relay and our client speak the third version of the relay protocol, `iroh-relay-v3`, and no other.

### `iroh-relay/src/server.rs`

| iroh's test | It proves | Here |
|---|---|---|
| `test_no_services` | A server that is given nothing to serve ends with an error. | Not ours: `RelayServer` always is a relay |
| `test_conflicting_bind` | A relay does not start on a port that is taken. | New: `iroh_relay_tests`, "a relay does not start where another one listens" |
| `test_root_handler` | A browser that opens the relay's address sees a page. | Not ours: `Admission.answer` serves what pages an app wants |
| `test_captive_portal_service` | `/generate_204` answers a challenge, so that a client notices a hotel's login page in between. | Not there: *relays* for the page, *networks* for the question |
| `test_relay_access_control` | Whom the relay refuses is told so, and others talk. | `server_tests`, "nobody gets in unless they are listed or bring the token" |
| `test_relay_client_auth_token_forwarded` | Only the right token lets a client in: none and a wrong one do not. | The same test |
| `test_relay_clients_full` | A client that does not read holds up nobody who sends to it. | `server_tests`, "a client that stops reading loses packets and holds up nobody" |
| `test_relay_client_falls_back_to_ipv4` | A dead IPv6 address of the relay is left for its IPv4 address. | `server_tests`, "a relay whose name has several addresses is found at the one that answers" |
| `test_https_key_exchange_post_quantum_hybrid` | Client and relay agree on keys with X25519MLKEM768. | New, for the QUIC side with the same TLS settings: `iroh_relay_tests`, "the keys of a question for our address hold against a quantum computer". Over TCP bquic does not say which group it took |
| `test_https_key_exchange_classical_client` | A client with X25519 alone gets in, too. | Not ours: OpenSSL chooses the group from what both sides offer |

### `iroh-relay/src/server/http_server.rs`, `iroh-relay/tests`

| iroh's test | It proves | Here |
|---|---|---|
| `test_listen_backlog` | The number of callers that may wait for the server is what was asked for. | Not ours: there is no setting for it |
| `test_http_clients_and_server`, `test_https_clients_and_server` | Two clients each get an answer to their ping and talk both ways, over http and https. | New for the ping: `iroh_relay_tests`, "a relay answers a ping with what it holds, over http and https". Talk: `server_tests`, "with TLS packets arrive whole and in order" |
| `test_subprotocol_entries`, `test_subprotocol_negotiation_picks_latest` | From a list of versions, with blanks and in any order, the relay takes the best. | New: `iroh_relay_tests`, "whichever versions a client offers beside ours, in whatever order, ours is taken". A list over several header lines: not there, *relays* |
| `test_subprotocol_negotiation_rejects_unsupported` | No common version: HTTP 426, with the versions there are. | `server_tests`, "a relay answers what is not a client in plain HTTP" |
| `test_set_relay_urls_binds_v3_to_the_new_urls` | A login counts only for the relay's own URLs, and these can change while it runs. | `server_tests`, "a login for another relay, or with somebody else's signature, is turned away". Changing them: not there, *relays* |
| `test_server_basic` | Two clients talk, and after the relay's end neither can. | `server_tests`, "packets go to the newest connection of an id"; `crew_tests`, "a relay with several threads ends when it is cancelled, and lets everybody go" |
| `test_server_replace_client` | A second connection of one id gets its packets, and can send. | `server_tests`, "packets go to the newest connection of an id, and who leaves is announced" |
| `test_establish_timeout` | A client that stops half-way in is let go, and one that got in stays. | `server_tests`, "a relay lets go of clients that do not log in or fell silent" |
| `captive_portal_silent`, `captive_portal_partial_headers`, `relay_before_tls`, `relay_before_http`, `relay_partial_http_headers`, `relay_waiting_for_auth`, `relay_partial_auth` | The same for every step at which a client can stop. | New: `iroh_relay_tests`, "whoever stops on the way in is let go, however far they came". Ours gives 10 seconds for the whole way, iroh's 30 |
| `accept_errors_back_off` | Out of files, the relay asks for callers about once a second and not all the time, and recovers. | New: `iroh_relay_tests`, "a relay without files for more callers asks again once a second", with a system that says it has none |
| `unknown_token_is_denied`, `token_added_at_runtime_is_admitted`, `revoked_token_disconnects_its_connection`, `revoked_token_cannot_reconnect` | Who may use a relay can change while it runs, and counts at once. | New: `iroh_relay_tests`, "a token counts from when it is given out until it is taken back" |
| `revoked_token_disconnects_every_endpoint_connection` | Of one endpoint's connections only those go that came with the token which was taken back. | **Different**: `Admission.stays` and `RelayServer.disconnect` know the endpoint and not the single connection, so all of them go or none |
| `disconnected_connections_are_pruned` | The relay forgets whoever left. | `server_tests`, "a relay takes only so many clients"; `crew_tests`, "senders race those who leave, and nothing is left of them" |
| `relay_embed_axum`, `relay_embed_hyper` | The relay runs inside another web server. | Not ours: these are Rust's web servers. `Admission.answer` serves other pages beside the relay |

### `iroh-relay/src/server/client.rs`, `clients.rs`, `streams.rs`, `resolver.rs`

| iroh's test | It proves | Here |
|---|---|---|
| `test_client_actor_basic` | A client gets packets, hears who left and has its ping answered. | `server_tests`, "packets go to the newest connection of an id, and who leaves is announced"; the ping as above |
| `actor_exits_when_client_leaves_pongs_unread`, `unread_pongs_hold_back_further_pings` | A client that asks and never reads the answers can't fill the relay's memory. | **Different**: iroh stops reading and then lets it go. Ours goes on reading and drops what finds no place. New: `iroh_relay_tests`, "answers that nobody reads take a bounded place, and pings go on being read" |
| `shutdown_completes_while_client_leaves_pongs_unread` | Such a client does not hold up the relay's end. | `crew_tests`, "a relay with several threads ends when it is cancelled": it closes the connections and waits for nobody |
| `test_client_v1_protocol`, `test_client_v2_protocol`, `test_duplicate_endpoint_v1_receives_v1health` | Clients with an older version are served. | Not there: *relays* |
| `test_duplicate_endpoint_v2_receives_health` | The older of two connections with one id is told. | `server_tests`, "packets go to the newest connection of an id" |
| `test_rate_limit`, `test_rate_limit_notice`, `test_ratelimiter`, `test_ratelimiter_live_update`, `test_bucket_high_refill`, `smoke_test_bucket_high_consume` | A client may send only so much a second, is told when that is too much, and the limit can change while the relay runs. | Not there: *relays* |
| `test_clients` | The relay forgets a client that is told to go. | `server_tests`, "packets go to the newest connection of an id, and who leaves is announced" |
| `test_full_queue_drops_are_counted` | What a full queue drops is counted. | The dropping: `server_tests`, "a client that stops reading loses packets". Counting: not there, *relays* |
| `test_clients_same_endpoint_id` | The newer connection of an id gets its packets. Once it is gone the older one does and is told that it is healthy. | `server_tests`, "packets go to the newest connection of an id, and who leaves is announced" |
| `test_peer_gone_notification` | Whoever got packets from an id hears that it left. | The same test |
| `text_frames_log_one_warning_at_most` | Text ends the connection and doesn't fill the log. | New: `iroh_relay_tests`, "a client that breaks the rules of a WebSocket or of the relay is let go, and nobody else" |
| `failed_reload_is_retried_before_next_interval` | A renewed certificate is read while the relay runs, and again soon when that fails. | Not there: *relays* |

### `iroh-relay/src/protos`

| iroh's test | It proves | Here |
|---|---|---|
| `test_relay_client_frames_snapshot`, `test_client_relay_frames_snapshot` | The bytes of every frame. | `pkg/iroh/relay_tests`, "frames from the relay decode as iroh encodes them", "frames to the relay are the bytes iroh expects". The old health text of version 1: not there, *relays* |
| `regression_client_to_relay_undersized_datagram_rejected` | A frame that ends after its type is refused and is no crash. | `pkg/iroh/relay_tests`, "the relay passes a client's packets on under the sender's id" |
| `relay_client_frame_roundtrip`, `client_relay_frame_roundtrip` | What one side writes the other reads. | `pkg/iroh/relay_tests`, "the relay's own frames come back out of the client's decoder", "the relay passes a client's packets on" |
| `relay_client_frame_encoded_len`, `client_relay_frame_encoded_len`, `datagrams_encoded_len` | A frame's length is known before it is written. | Not ours: nothing here says a length beforehand |
| `client_relay_frame_decode_no_panic`, `relay_client_frame_decode_no_panic` | No bytes crash the decoder: made up, changed or cut. | `pkg/iroh/relay_tests`, "cut-off and unknown frames never trap". New: `pkg/iroh/iroh_relay_tests`, "a frame that was cut or changed in one byte never traps, and is no login" |
| `v1health_rejected_in_v2`, `status_rejected_in_v1` | Each version has its own frames. | Not there: *relays* |
| `test_handshake_via_challenge`, `test_handshake_v3_via_challenge`, `test_client_auth_roundtrip`, `test_challenge_verification` | A signature under the relay's question proves the id. | `pkg/iroh/relay_tests`, "the relay believes a login only for its own challenge and URL" |
| `test_handshake_v3_rejects_signature_for_other_relay`, `test_challenge_verification_binds_url` | A signature made for one relay is worth nothing at another. | The same test; `server_tests`, "a login for another relay, or with somebody else's signature, is turned away" |
| `test_handshake_with_auth_positive`, `test_handshake_with_auth_negative` | Who proved an id may still be refused. | `server_tests`, "nobody gets in unless they are listed or bring the token" |
| `test_handshake_via_shared_secrets`, `test_handshake_v3_via_shared_secrets`, `test_handshake_via_shared_secret_with_auth_negative`, `test_km_client_auth_roundtrip`, `test_key_material_verification` | Over TLS a client can prove its id with its first request, by a secret that both ends of the TLS connection know. | **Different**: ours always asks and always answers the question, which costs one round trip more |
| `test_handshake_mismatching_shared_secrets`, `test_handshake_challenge_fallback`, `test_handshake_v3_mismatching_shared_secrets` | When that secret does not fit, as behind a proxy, the question is asked. | `server_tests`, "our endpoints and iroh's talk through our https relay, in every combination": iroh sends such a proof, and our relay asks all the same |
| `test_handshake_version_mismatch_fails` | Two sides that mean different versions don't get along by mistake. | `iroh_endpoint_tests`, "a relay that speaks no version of ours is reported"; `server_tests`, "a relay answers what is not a client in plain HTTP" |
| `split_halves_are_both_woken_after_ping_sink`, `split_halves_are_both_woken_after_ping_stream`, `failed_pong_flush_ends_the_stream` | Reading and writing by two tasks wake each other. | Not ours: one thread reads and writes a connection |

### `iroh-relay/src/client.rs`, `client/tls.rs`, `quic.rs`, `http.rs`, `relay_map.rs`, `main.rs`

| iroh's test | It proves | Here |
|---|---|---|
| `protocol_negotiation` | Which version two sides agree on, for every pair of the oldest that each takes. | For the third version as above. Older ones: not there, *relays* |
| `rejects_downgrade_before_signing` | A relay that names a version we did not ask for gets no signature. | `iroh_endpoint_tests`, "a relay that speaks no version of ours is reported". A relay that names none: not there, *relays* |
| `tries_addresses_until_one_connects`, `falls_back_from_unreachable_preferred_family` | The addresses of a relay are tried until one answers, whichever family it is of. | `server_tests`, "a relay whose name has several addresses is found at the one that answers" |
| `errors_when_all_addresses_unreachable` | None answers: an error. | `status_tests`, "why a relay does not take us stands there until it does" |
| `errors_when_nothing_resolves` | No address for its name: an error. | `link_tests`, "a relay's name is asked for once, waited for with a bound" |
| `proxy_authorization_uses_standard_base64`, `proxy_authorization_decodes_credentials` | A proxy's URL becomes the login that is sent to it. | Not ours: an app gives `Proxy.hello` as it goes out |
| `proxy_credentials_are_not_logged` | That login is in no log. | `link_tests`, "a proxy that is not there, has no address or says nothing is named as such, and its login is not" |
| `quic_endpoint_basic` | A client learns its address by QUIC. | `discovery_tests`, "each socket learns its address by QUIC" |
| `qad_server_accepts_no_datagrams` | Who answers there takes no messages. | New: `iroh_relay_tests`, "the keys of a question for our address hold against a quantum computer, and whoever answers takes no messages" |
| `test_qad_client_closes_unresponsive_fast` | A question that nobody answers does not hold up the end. | New: `iroh_relay_tests`, "a question for our address that nobody answers does not hold up closing" |
| `test_qad_connect_delayed` | An answer that comes two seconds late still counts. | New: `iroh_relay_tests`, "an answer to the question for our address counts although it comes two seconds late" |
| `paths_join_onto_the_relay_url` | A relay may lie below a path. | New: `pkg/iroh/iroh_relay_tests`, "the pages of a relay lie below its URL" |
| `all_is_exhaustive` | The list of versions has them all. | Not ours: there is one |
| `relay_map_extend`, two examples in `relay_map.rs` | A list of relays is made of URLs and can be added to. | Not ours: `Config.relays` is a plain list |
| Two examples in `server/http_server.rs`, one in `tls.rs` | TLS settings of an app's own. | Not ours: they are Rust's types. `Config.roots` and `Relay.ca_sha256` say whom to trust |
| `test_relay_urls_tls_fallback`, `test_min_protocol_version_config`, `test_rate_limit_config`, `test_rate_limit_default`, `test_access_config`, `test_access_token_empty_is_rejected`, `test_enable_relay_config` | What iroh's relay program reads from its file. | Not ours: there is no such program and no file. `RelayServerConfig` is made in code |

### `iroh/src/socket/transports/relay.rs`, `relay/actor.rs`

| iroh's test | It proves | Here |
|---|---|---|
| `test_relay_datagram_queue`, `woken_sender_waits_again_when_another_takes_the_slot`, `waiting_senders_fail_once_receiver_drops` | The queue between two tasks loses nothing and wakes who waits. | Not ours: one thread does the work of an endpoint, without such a queue |
| `close_all_active_relays_survives_a_cancelled_task`, `test_prio_inbox_answered_during_backoff`, `test_home_relay_watch_url_guard` | The tasks for the single relays don't get in each other's way. | Not ours: relays have no tasks of their own |
| `no_preferred_relay_demotes_home_relay` | When no relay answers any more, none is ours. | `home_tests`, "the nearest relay is taken, and another only when it is much nearer or ours is gone" |
| `test_active_relay_reconnect` | After a change of network the connection to the relay is looked at: when its address is gone a new one is made at once, else the relay is asked whether it is there. | Not there: *networks*. Ours notices after 45 seconds without a word |
| `test_active_relay_inactive`, `undialable_relay_actor_exits_when_inactive` | A relay that is not ours and that nobody uses is let go after a minute. | `dial_tests`, "a relay that a peer names is dialled only for whoever has one, … and not kept" |
| `undialable_relay_does_not_stall_relay_actor_on_network_changes`, `undialable_relay_does_not_block_datagrams_to_other_relays` | A relay that can't be reached holds up no other. | New: `iroh_relay_tests`, "relays that cannot be reached do not hold up what goes through another" |
| `active_relay_answers_routes_and_exits_when_server_ignores_close` | A relay that has frozen does not hold up the end. | New: `iroh_relay_tests`, "a relay that has frozen does not hold up closing" |
| `test_ping_tracker` | A question that is not answered in time is noticed, once. | `link_tests`, "a relay that lets us in and hangs up is dialled ever less often". **Different** in time: iroh asks every 15 seconds and gives the relay up 5 seconds later, ours gives it up after 45 seconds without a word |

# iroh's tests and ours

Every test of iroh 1.7.0, what it proves, and what proves the same here. iroh's behaviour is the specification, so a line without an answer is work to do.

The last column says one of four things:

- **A test of ours**, by file and name. Files without a folder are in `pkg/iroh/live`. A name is cut short where that is enough to find it.
- **New**: the test was written for this table.
- **Not there**: biroh can't do it yet. The word after it is the part of 0.4 that brings it: *networks* or *relays*. "No part" means that nobody has it.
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
| `endpoint_relay_map_change` | After a change of relay the address names the new one, and a dial works there. | New: `iroh_endpoint_tests`, "endpoints that change to another relay are reached there", with `set_relay`. Adding and removing single relays: not there, *networks* |
| `removed_relay_stops_being_home_relay` | A relay that is taken off the list is no longer in the address. | `live_tests`, "whoever drives the endpoint hangs up a relay that was changed", with `set_relay`. `remove_relay`: not there, *networks* |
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
| `test_bind_addr_badport_notrequired`, `test_bind_addr_badport_default_notrequired`, `test_bind_addr_badport_notrequired_no_other_transports` | A socket can be marked as one that may be missing. | Not there: no part. Only `[::]` beside another address may be missing |
| `connect_via_relay_becomes_direct_and_sends_direct` (off, flaky) | Once there is a direct path, most bytes go there. | `direct_tests`, "a relayed connection goes direct, and back to the relay" (200,000 bytes, of which less than a tenth on the relay) |
| `same_endpoint_id_relay` | Of two endpoints with one key the later one gets what comes, and the earlier one is told once. | `server_tests`, "packets go to the newest connection of an id, and who leaves is announced" and "two endpoints with one key take turns at the relay ever more slowly". One thing differs: iroh's earlier one stays and is silent, ours comes back after a pause that doubles each time |
| `test_closed_endpoint_behaviour` | No call on a closed endpoint does harm. | New: `iroh_endpoint_tests`, "a closed endpoint refuses every call" |
| `test_closed_endpoint_unpolled_accept_fut`, `test_closed_endpoint_polled_accept_fut` | Whoever waits for a caller stops when the endpoint is closed. | `live_tests`, "what another task asks for is done while one waits"; `wait_tests`, "what cannot come any more ends the wait" |
| `test_endpoint_online_add_relay` | An endpoint without a relay is online once it gets one. | `live_tests`, "whoever drives the endpoint hangs up a relay that was changed, and comes back to it", with `set_relay`. `add_relay`: not there, *networks* |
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
| `iroh/src/test_utils/test_transport.rs`: `test_custom_transport_only`, `test_custom_transport_local_addr`, `test_custom_transport_wins_over_ip`, `test_ip_wins_over_custom`, `test_custom_transport_wins_over_relay` | An app can bring a way of its own to carry packets, and say how much it is preferred. iroh calls that unstable. | Not there: no part |

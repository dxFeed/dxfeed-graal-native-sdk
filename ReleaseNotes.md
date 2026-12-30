## v4.0.0-rc1

* **\[MDAPI-827]\[GRAAL]** A schedule definition and the data of schedule defaults can be checked before their use:
  * `dxfg_v4_Schedule_verifySchedule()` and `dxfg_v4_Schedule_verifyDefaults()` give the list of the problems in the
    definition or the data that `dxfg_v4_Schedule_getInstanceByDefinition()` and `dxfg_v4_Schedule_setDefaults()` only
    write to the log, and an exception for a definition or data that those functions reject. They create no schedule
    and do not change the defaults. `dxfg_v4_Schedule_verifySchedule()` also rejects a text that is not exactly one
    schedule, `venue(properties)`.
  * Both functions are experimental, as the methods of QDS 3.360 that they call, and are reported by the feature
    `DXFG_V4_FEATURE_SCHEDULE_VERIFICATION`. The texts of the problems are for a person to read and may change.
* **\[MDAPI-854]\[GRAAL]** **\[BREAKING]** The SDK no longer supports Intel Macs: there are no macOS x64 and x86_64
  iOS Simulator libraries. macOS 26 is the last macOS for Intel Macs, Xcode 27 runs on Apple silicon only, and no
  GraalVM newer than GraalVM for JDK 25.0.1 is released for macOS x64.
  * The archives `x86_64-osx` and `x86_64-osx-compact` are gone, `ios-simulator` and the XCFramework have only arm64,
    and the NuGet packages have no `osx-x64` runtime.
  * The iOS Simulator library is built with the GraalVM of the other platforms and gets its security updates.
  * The SDK is built with GraalVM 25.4 or later; the build stops on an older one.
* **\[MDAPI-835]\[GRAAL]** **\[BREAKING]** The minimum version of the iOS and iOS Simulator libraries is 15.0, the oldest
  one that Xcode 26 and 27 support: 12.0 before, 14.0 for the arm64 simulator. The minimum of macOS stays 14.0.
* **\[MDAPI-504]\[GRAAL]** **\[BREAKING]** The C API has one form: the functions deprecated in 3.x are removed, and every
  function has the prefix `dxfg_v4_`.
  * All the 617 functions without the prefix are removed. Each has a replacement with the prefix, which returns a status
    and writes its result to an out parameter.
  * The 25 functions of the tape writer (`dxfg_v4_tape_*`), experimental and deprecated since 3.21.0, are removed with
    their types: the QTP writer (`dxfg_v4_qtp_*`) has the same functions and writes the same bytes.
  * `dxfg_v4_DXEndpoint_getInstanceWithRole()`, deprecated in 3.16, is removed: use
    `dxfg_v4_DXEndpoint_createWithRole()`.
  * The page "Migrating to 4.0.0" of the wrapper guide names the replacement of every removed function. The name alone
    may mislead: 11 of the older functions have a `dxfg_v4_` function of the same name that is another overload, and 4
    have a replacement of another shape.
  * The headers `dxfg_<area>.h` keep the types. The headers `dxfg_qds.h`, `dxfg_system.h` and `dxfg_v4_tape.h` are
    removed: include `dxfg_v4_qds.h`, `dxfg_v4_system.h` and `dxfg_v4_qtp_writer.h`.
  * The advanced revision `DXFG_V4_ADVANCED_REVISION` is 2, since experimental functions are removed.
  * NetTest `p` no longer has the option `--legacy`, which published through a removed function. The option is now an
    error.
  * NetTest writes each of its messages to stderr in one piece: a line of the log could come into the middle of it.

### For integrators

* Replace the calls of the older functions while the application still builds against 3.21, where both generations can be
  mixed: the deprecation warnings and the page "Migrating to 4.0.0" name the replacements.
* Build a wrapper with the headers of 4.0.0: one that is built with the headers of 3.x expects the advanced revision 1
  and finds the experimental functions missing. Regenerate the bindings and refresh the copied headers.
* Replace `dxfg_v4_tape_` by `dxfg_v4_qtp_` and `DXFG_V4_TAPE_` by `DXFG_V4_QTP_` in the calls of the tape writer. The
  names of the feature `DXFG_V4_FEATURE_TAPE_WRITER` and of `libdxfg_v4_tape.a` in the iOS archives stay.
* An application for Intel Macs or for the iOS Simulator on them stays on 3.21. For 4.0.0, remove `x86_64-osx`,
  `osx-x64` and the x86_64 simulator from the lists of platforms and hashes.
* The library identifiers of the XCFramework are `ios-arm64`, `ios-arm64-simulator` (was `ios-arm64_x86_64-simulator`)
  and `macos-arm64` (was `macos-arm64_x86_64`): change the paths that name them.
* An iOS application sets the deployment target to 15.0 or later; an application for iOS 12, 13 or 14 stays on 3.21.

## v3.21.2

* **\[MDAPI-852]\[GRAAL]** The cancel of a request closes only its own connection:
  * The cancel of an instrument profile read by a promise (`dxfg_v4_InstrumentProfileReader_readFromFilePromise()` and
    its variants) over plain HTTP could close the connection of another request to the same server, which then failed
    with `Socket closed`. Such reads, and the candle history requests by a promise, now close their HTTP connections at
    the end, as over HTTPS, and other requests do not reuse them.
  * Such a read or request also closes its connection at once after an HTTP error, not at a garbage collection, and a
    cancel at the moment the request is being sent no longer lets it be sent again.
  * The cancel of a promise read of a local file could leave the file open until a garbage collection, so Windows
    refused to delete it.

## v3.21.1

* **\[MDAPI-837]\[GRAAL]** The Linux aarch64 libraries work again in every application, in all their variants. The
  library of 3.21.0 needs three functions that none of its libraries defines (`__aarch64_cas8_acq_rel`,
  `__aarch64_swp4_acq_rel`, `__aarch64_ldadd8_relax`): an application did not link with it, and a load with `RTLD_NOW`
  failed. Linux aarch64 applications skip 3.21.0. The build now fails when a Linux library needs a symbol that none of
  its libraries defines.
* **\[MDAPI-843]\[GRAAL]** `dxfg_v4_IPFSymbolFilter_update()` and `dxfg_v4_IPFSymbolFilter_forceUpdate()` no longer
  report a failure of a successful update when the system clock steps back a little right after the previous update.

## v3.21.0

* **\[MDAPI-822]\[GRAAL]** Migrated to QDS 3.360:
  * An endpoint of the role `STREAM_FEED`, `STREAM_PUBLISHER` or `LOCAL_HUB` takes the defaults of its
    properties from the system properties (`dxfg_system_set_property()`), as the endpoints of the other roles do
    (QD-1832). Before, these endpoints ignored the system properties. They still do not connect on creation.
    Endpoints with the same `dxscheme.*` properties share one data scheme instead of building one each.
  * The QTP parser no longer allocates an unlimited amount of memory on a corrupted input (QD-1819, QD-1820). A record
    description with an id above the system property `com.devexperts.qd.qtp.maxRecordId` (10000 by default) is
    treated as corrupted.
  * New order sources `TSX`, `tsx`, `TSXV` and `tsxv` of the TMX gates (QD-1827).
  * The log has a warning for a problem in a schedule definition that does not fail the parsing, and the texts of the
    exceptions of a wrong definition changed (QD-1722). `dxfg_Schedule_setDefaults()` now also checks the own `0=`
    day definition of a venue and rejects the defaults where it is wrong.
* **\[MDAPI-786]\[GRAAL]** The login handler (`dxfg_v4_LoginHandler_new()`, `dxfg_v4_LoginHandler_setToken()`,
  `dxfg_v4_LoginRequest_complete()`, `dxfg_v4_LoginRequest_fail()` and their types) is stable: the names and the
  behaviour of 3.20.0 stay. A message connector can be controlled through its handle:
  `dxfg_v4_MessageConnector_start()`, `dxfg_v4_MessageConnector_stop()`, `dxfg_v4_MessageConnector_stopAndWait()`,
  `dxfg_v4_MessageConnector_restart()`, `dxfg_v4_MessageConnector_reconnect()`,
  `dxfg_v4_MessageConnector_getReconnectDelay()` and `dxfg_v4_MessageConnector_setReconnectDelay()`, stable, reported
  by the feature `DXFG_V4_FEATURE_MESSAGE_CONNECTOR_CONTROL`. A stopped connector stays in the list of its endpoint and
  starts again only through its handle (a start, a restart or a reconnect): `dxfg_v4_DXEndpoint_reconnect()` and a
  connect to the same address leave it stopped. The control of a connector that its endpoint closed succeeds and
  changes nothing but the reconnect delay.
  * The requests to the ORCS price level service can be limited in time and cancelled.
    `dxfg_v4_PriceLevelService_setRequestSendingTimeout()` limits the wait for the connection and the sending (60
    seconds by default), `dxfg_v4_PriceLevelService_setRequestRunningTimeout()` the wait for the result (no limit by
    default); 0 means no limit. Both are stable and reported by the feature `DXFG_V4_FEATURE_ORCS_REQUEST_TIMEOUTS`.
    `dxfg_v4_PriceLevelService_close()` cancels the requests in progress on other threads: before, a request that
    waited for the connection hung forever after the close.
  * The instrument profiles can be read from a URL without blocking the calling thread, with timeouts and a cancel:
    `dxfg_v4_InstrumentProfileReader_readFromFilePromise()`,
    `dxfg_v4_InstrumentProfileReader_readFromFileWithUserAndPasswordPromise()` and
    `dxfg_v4_InstrumentProfileReader_readFromFileWithTokenPromise()` return a promise, and
    `dxfg_v4_Promise_List_InstrumentProfile_getResult()` returns its profiles. The connect and read timeouts belong to
    one read, 0 means no timeout. `dxfg_v4_Promise_cancel()` and `dxfg_v4_system_shutdown()` close the connection. The
    functions are stable and reported by the feature `DXFG_V4_FEATURE_IPF_READ_PROMISE`.
  * The filter of the symbols of an instrument profile source (QD `IPFSymbolFilter`) is available as
    `dxfg_v4_ipf_symbol_filter_t`: `dxfg_v4_IPFSymbolFilter_create()` takes a specification such as
    `ipf[<address>,update=1h]`, `dxfg_v4_IPFSymbolFilter_accept()` checks a symbol, `dxfg_v4_IPFSymbolFilter_update()`
    and `dxfg_v4_IPFSymbolFilter_forceUpdate()` read the source again and report a failure, and the getters return the
    number of the symbols, the times and the update period. A dynamic filter is shared with the feed filters of the
    same specification. The functions are stable and reported by the feature `DXFG_V4_FEATURE_IPF_SYMBOL_FILTER`.
* **\[MDAPI-818]\[GRAAL]** **Deprecated:** macOS x64 and the x86_64 iOS Simulator; 3.22.0 (moved to 4.0.0) removes
  them. macOS 26 is the last macOS for Intel Macs, Xcode 27 runs on Apple silicon only, and no GraalVM newer than
  GraalVM for JDK 25.0.1 is released for macOS x64. The libraries of 3.21.0 are built and published as before.
* **\[MDAPI-835]\[GRAAL]** **Deprecated:** iOS 12, 13 and 14; 3.22.0 (moved to 4.0.0) raises the minimum version
  of the iOS and iOS Simulator libraries to iOS 15.0. Xcode 26 and Xcode 27 support deployment targets from iOS 15 only.
  The libraries of 3.21.0 are built for iOS 12.0 as before (the arm64 iOS Simulator for 14.0).
* **\[MDAPI-816]\[GRAAL]** NetTest `p` with `-r` raises the resolution of the system timer to 1 ms for the run on
  Windows: the generator no longer publishes the batches of a 15.6 ms timer tick back to back, which set the tail of the
  consumer's lag (p99 at 100k records/s fell from about 2.6 ms to 0.7 ms). The summary reports the period in
  `schedule_slip.timer_ns`, the optional feature `timer` of the NetTest specification; the README asks for two CPUs for
  `p`.
* **\[MDAPI-815]\[GRAAL]** A network part of the QTP writer no longer misses the end of a batch now and then: the
  records of such a batch waited for the sender's sleep to end, 1 ms by design and up to a timer tick of the system
  (about 15 ms on Windows). A writer whose sender is busy still makes no lock and no system call at the end of a batch.
* **\[MDAPI-811]\[GRAAL]** Promise handlers, finalizers and schedule filters can be stopped: each gets a listener
  handle, and `dxfg_v4_NativeListener_deactivate()`, the release of its last handle,
  `dxfg_v4_NativeListener_deactivateAll()` and `dxfg_v4_system_shutdown()` stop it as any other listener. The call waits
  for the function running on other threads, and after it returns the function is never called again, also for a promise
  completed later, a call already queued on an executor or an object collected later, so the user data can be freed
  (e.g. before an application domain is unloaded). The new functions: `dxfg_v4_PromiseHandler_new()` with
  `dxfg_v4_Promise_whenDoneWithHandler()` and `dxfg_v4_Promise_whenDoneAsyncWithHandler()`,
  `dxfg_v4_FinalizeListener_new()` with `dxfg_v4_Object_finalizeWithListener()`, `dxfg_v4_DayFilterListener_new()` and
  `dxfg_v4_SessionFilterListener_new()` with `dxfg_v4_DayFilter_newWithListener()` and
  `dxfg_v4_SessionFilter_newWithListener()`. A search with a filter whose listener is deactivated fails with an
  `IllegalStateException` instead of skipping days. The older functions work as before and cannot be stopped.
* **\[MDAPI-803]\[GRAAL]** The QTP writer (`dxfg_v4_qtp_writer.h`, experimental) replaces the tape writer: it writes
  QD records into tapes, as before, and publishes them to QD peers over the network, without an isolate. An address of
  several parts, each in parentheses, encodes each record once and writes it to every part:
  `(tape:quotes.qds)(hub.example.com:7400)`. A network part `host:port` connects to a peer and reconnects after a
  failure, and `:port` listens for one peer at a time. It speaks QTP and sends the records its peer subscribes to as
  `RAW_DATA`, with the event flags when the peer takes them. It never makes a call wait or fail: the records it cannot
  send (no peer, a peer slower than the writer, no subscription) are dropped and counted, and a new subscription gets
  no snapshot. dxfg_v4_qtp_writer_get_part_status() tells the state, the port and the counters of each part, and
  dxfg_v4_qtp_writer_get_part_error() its last network error. A QD hub takes the records on a connector for its data
  sources, and a dxFeed endpoint of the role `FEED` that connects to a listening part gets what it subscribes to. The
  option `bufferSize` sets the buffer of a network part. Network parts are not available on iOS. A text tape may be
  one of the parts: the writer then encodes each record once as text and once in the binary form for the other parts,
  and fails the records `Message` and `Configuration` for all of them.
  * The functions of `dxfg_v4_tape.h` are deprecated and will be removed in a later version. Each one has a twin with
    the same arguments: `dxfg_v4_tape_writer_` becomes `dxfg_v4_qtp_writer_`, the other `dxfg_v4_tape_` functions
    `dxfg_v4_qtp_`, and the types and codes change their names only. The tape functions call the same writer, so a
    tape has the same bytes either way.
  * A network part whose peer reads slower than the writer writes keeps only the latest record of each symbol of the
    records without a time whose events are published to the ticker contract (`Quote`, `Trade`, `Summary`, `Profile`
    and the like) until the peer catches up, with no order kept between different symbols; the other records are
    dropped when the buffer is full. The part status counts the replaced records in `conflated` and the
    symbols kept in `conflation_table_size`. A call still never waits for the network.
  * `NetTest p --native` publishes through the QTP writer instead of an endpoint, to any address of the writer, so that
    it can be compared with the publisher of an endpoint against the same consumer; its summary file names the
    publisher (`config.publisher`) and gives the counters of each part (`parts`). `TapeBench --address` writes to any
    address of the writer, network parts included, and prints the state, the counters and the last error of each part;
    `TapeBench --rate` paces the calls.
* **\[MDAPI-805]\[GRAAL]** `dxfg_v4_DXFeedSubscription_getSymbols()` and `getDecoratedSymbols()` (and their older
  twins) no longer corrupt the heap of the process when another thread changes the symbols of the subscription at the
  same time: the list could get more elements than were allocated, or a size that did not match its elements. Every
  list that the SDK returns is now built from one copy of the Java collection. A list read while the symbols change
  may hold a state in the middle of the change, as the Java `DXFeedSubscription.getSymbols()` view does: `setSymbols`
  removes the old symbols and adds the new ones one by one, so the list may hold some of the old and some of the new.
* **\[MDAPI-760]\[GRAAL]** The history endpoint (`dxfg_v4_candlewebservice.h`) gets a connect and a read timeout:
  `dxfg_v4_HistoryEndpoint_Builder_withConnectTimeout()` and `dxfg_v4_HistoryEndpoint_Builder_withReadTimeout()`, in
  milliseconds, 0 for no timeout. Without them a request keeps the timeouts of QD, 30 s to connect and 60 s of silence
  between reads (the system properties `com.devexperts.io.URLInputStream.connectTimeout` and `readTimeout`). The query
  values are now URL-encoded as UTF-8: a symbol with `&`, `+`, `#`, `%` or a space was sent wrong before, so the
  service got another symbol or none. Concurrent requests of one endpoint could send wrong `start` and `stop` dates,
  since they shared a date formatter that is not thread-safe; now each one sends its own. An address that already has
  a query (`...?key=value`) now gets the request parameters after `&`; before, a second `?` spoiled the request.
  * The history endpoint gets a request that can be cancelled: `dxfg_v4_HistoryEndpoint_getTimeSeriesPromise()`
    returns a promise of the list of events at once. dxfg_v4_Promise_cancel() and a timed-out
    dxfg_v4_Promise_awaitWithTimeout() abort the request and close its connection, also while it waits for the server
    or reads a stalled body, and free the thread that ran it. The requests run on a shared pool of at most 16 daemon
    threads, or on the executor of `dxfg_v4_HistoryEndpoint_Builder_withExecutor()` (not the one of an event queue);
    the handlers of dxfg_v4_Promise_whenDone() are called on that thread, or on the thread that cancels the promise.
    dxfg_v4_system_shutdown() cancels the requests in flight and stops the pool.
* **\[MDAPI-756]\[GRAAL]** NetTest `c`: every interval of the `--summary` report now has the lags of its records.
  A listener call that the reporter read between the count of its records and the record of their lags put the records
  into one interval and the lags into the next, so an interval could have records and no `lag_p50_ns`, and the e2e lag
  count of the measured intervals differed from their records. The flaky C test `NetTestTest.Consumer` of this case is
  fixed. The C tests that start a server on `:port` now pick a port that is free on every local address, not on the
  loopback only, so a producer whose server socket cannot bind on macOS becomes much rarer.
* **\[MDAPI-737]\[GRAAL]** The tape writer (`dxfg_v4_tape.h`) takes every message type of QD as the option `saveAs` of
  the address of dxfg_v4_tape_writer_open(), in any case, as QD does: `ticker_data`, `stream_data` and `history_data`
  write the records as data messages of that type, and another type (such as `history_add_subscription`) only goes
  into the header of the tape while the records stay `RAW_DATA`. The tapes have the bytes that QD writes with the same
  option. An unknown name is an error that lists the names. `Qds record -t` takes these values too.
  * The tape writer writes compressed tapes as QD does: a file name that ends in `.gz` or `.zip`, in any case, writes a
    gzip or a zip file, and the option `compression` (`none`, `gzip` or `zip`, optionally with `[level=N]`, e.g.
    `quotes.qds[compression=zip[level=1]]`) wins over the name. The data and the fields of the file are those of QD;
    the deflate bytes may differ. The file thread flushes the data to the file within about a second, and
    dxfg_v4_tape_writer_close() ends the file. Files of 4 GiB and more get the zip64 records of the JDK. The library
    has zlib 1.3.1 inside (its licence is in `licenses/zlib`, and the SBOM of the archive lists it). `Qds record -t`
    writes compressed tapes too.
  * The tape writer takes `time=long` and `time=text`, as QD does: the tape has no times inside, and a time file next
    to it (`quotes.qds` → `quotes.time`, `quotes.qds.gz` → `quotes.time.gz`, compressed as the tape) gets a line
    `<time>:<position>` for each new time, in milliseconds or in the text format of QD in the local time zone. The
    tape and the time file have the bytes that QD writes. A tape named `.time` is an error with these options.
    `Qds record -t` takes them too.
  * The tape writer writes split tapes as QD does: with the option `split` (a time period such as `1h`) a file name
    with the timestamp marker `~` gets a file for each period, named by its time (`quotes-~.qds` →
    `quotes-20261130-083000-0330.qds`), each a whole tape with the bytes that QD writes. A file open for twice the
    period with no batch in progress is closed, as QD closes it, and the next record starts a new one with its records
    described again. The option `tmpDir` keeps the open files in another directory until they close, and
    `storageTime` and `storageSize` delete the oldest files of a split tape, as in QD. `Qds record -t` takes these
    options too.
  * The tape writer writes the records `Message` and `Configuration` into binary tapes: their `SERIAL_OBJECT` field
    takes the serialized bytes of the object, as `Marshalled.getBytes()` of QD gives them with the Java serialization,
    through dxfg_v4_qtp_writer_set_bytes() or a batch; NULL is the null object. The tapes have the bytes that QD
    writes. A text tape rejects these records, as it cannot write an object. `Qds record -t` writes them into a binary
    tape, and a pattern such as `*` leaves them out of a text tape with a warning.
  * The QTP writer writes the records of another scheme, built at run time: the experimental
    `dxfg_v4_qtp_scheme_new`, `dxfg_v4_qtp_scheme_add_record`, `dxfg_v4_qtp_scheme_add_field` and
    `dxfg_v4_qtp_scheme_release` describe the records (name, id, whether they have time) and their fields (name and
    serial type, the `VOID` int fields of QD included), `dxfg_v4_qtp_writer_open_with_scheme` opens a writer with a copy
    of it, and `dxfg_v4_qtp_writer_get_record_count`, `_get_record_name`, `_find_record`, `_get_field_count` and
    `_get_field_name` list the records and fields of a writer. The tapes have the bytes that QD writes with that scheme.
    `dxscheme.` options other than `dxscheme.bat` stay errors in the address. `Qds record` opens the writer with the
    scheme of its endpoint, so `-Ddxscheme.bat=millis`, `-Ddxscheme.price=int` and the other properties work with it.
  * The tape writer writes the formats `csv` and `blob:<record>:<symbol>` of QD (the option `format`, its name in any
    case). A csv tape has the tokens of the text format separated by commas and no header or footer; it takes no
    `Message` and `Configuration`, as a text tape. A blob tape has the fields of the records of one record and symbol
    only, in the binary form; the writer skips the other records, where QD fails the batch. A blob tape cannot be
    split (QD fails a split blob tape at its first record), takes no `saveAs` of a data type other than `raw_data` and
    `history_data`, and a blob tape of `Profile` cannot share a writer with a binary tape or a network part. The tapes
    have the bytes that QD writes.
    `Qds record -t` takes both formats.
  * The iOS and iOS Simulator archives have the tape writer: `libdxfg_v4_tape.a` (arm64; arm64 and x86_64 for the
    simulator) next to the image object, listed in `link-flags.txt` and part of the XCFramework.
    dxfg_v4_qtp_is_available() and `DXFG_V4_FEATURE_TAPE_WRITER` report it there too, and `Qds record -t` writes tapes
    on iOS. A network part fails to open on iOS. No test runs the writer on iOS yet: the build checks that the archive
    has every function and that the image links with it.
* **\[MDAPI-754]\[GRAAL]** The description of `dxfg_v4_DXEndpoint_removeMessageConnectorListener` now says that the
  function does not wait: a state change whose delivery is in progress may still reach the removed listener after it
  returns; release the listener to wait. The behaviour is unchanged. The flaky JVM test of this case is fixed.
* **\[MDAPI-753]\[GRAAL]** The SDK masks the credentials in the texts it passes on to C and to its own logs. A typo in
  the address of a connect (`dxfg_v4_DXEndpoint_connect`, `dxfg_DXEndpoint_connect`) returned the password or the token
  in the exception, since QD puts the address into the message: `Port number format error in "host:1[password=...`.
  Now the `message` and `print_stack_trace` of `dxfg_exception_t` and of its causes, the texts of the logging listener
  (`message`, `exception`, `formatted_message`), the address and the message of a connection error, the address of a
  message connector and the SDK's own log lines show `****` for the values of `user=`, `password=`, `login=`, `token=`,
  `authToken=` and `auth=` and for the userinfo of `scheme://user:password@host` and `scheme://user:password`. QD's own
  masking knew only `user=`, `password=` and the userinfo before `@`. The class names and the stack frames stay as they
  are. The `DxfgClient mc` sample no longer prints the address of a failed connect.
* **\[MDAPI-744]\[GRAAL]** `dxfg_v4_tape_writer_set_double()` converts a price with cents or sub-cent digits to the
  decimal of the tape 2.5-3 times faster (about 45 ns to about 16 ns a call on Windows x64 and Linux x64), with the same
  bits as QD: TapeBench writes a tape whose prices it sets from doubles 1.45 times faster on Windows x64, and the tape
  is the same byte for byte. Whole numbers and the raw setters take the same time as before. TapeBench gets
  `--decimals double` to time this path, and the parity test with QD now covers every cent to $100000.00 and sub-cent
  steps.
* **\[MDAPI-747]\[GRAAL]** The Windows library can be built with GraalVM before 25.4 (such as GraalVM Community for
  JDK 25.0.1, which builds macOS x64) with no extra options, to reproduce defects of that GraalVM on Windows. The
  released libraries are not affected.
* **\[MDAPI-738]\[GRAAL]** The tape writer (`dxfg_v4_tape.h`) writes the Bid and Ask times in milliseconds with the
  new option `dxscheme.bat=millis` of the address of dxfg_v4_tape_writer_open(): `BidTime` and `AskTime` of `Quote`,
  `Quote&A` to `Quote&Z` and `MarketMaker` are then `TIME_MILLIS`, set as a long, and the tape has the bytes and the
  record descriptions that QD writes with the property `dxscheme.bat=millis`. `seconds` (any case) is the default,
  whose tapes stay byte for byte as before. The new function dxfg_v4_tape_writer_get_field_serial_type() (experimental)
  tells the serial type of a field as a writer writes it. The other `dxscheme.` properties are still rejected.
* **\[MDAPI-643]\[GRAAL]** The regular libraries of Linux, Windows and macOS (with the static C runtime and static
  library archives of Windows) are built at `-O3` instead of the default `-O2` of native-image. Against v3.20.0, the C
  NetTest publishes 32% more events per second on Windows x64, 20% on macOS arm64 and 7% on Linux x64 (17-24% less CPU
  per published event on Windows and macOS, 7% on Linux), and a consumer of 1 million records per second spends 14-21%
  less CPU per event on Windows and macOS (3% on Linux). macOS x64 is built with GraalVM Community for JDK 25.0.1: it
  is built at `-O3` too, but its library does not grow, and no speed-up is expected there. The libraries are larger
  (MB, archive and library):

  | Platform | Archive v3.20.0 | Archive v3.21.0 | Library v3.20.0 | Library v3.21.0 |
  |---|---:|---:|---:|---:|
  | Linux x64 | 21.1 | 37.4 | 54.9 | 94.8 |
  | Linux aarch64 | 21.2 | 38.1 | 55.3 | 94.6 |
  | Windows x64 | 21.2 | 37.0 | 56.1 | 94.4 |
  | macOS arm64 | 21.7 | 38.2 | 55.5 | 94.1 |
  | macOS x64 | 24.0 | 22.9 | 68.3 | 66.2 |

  The `-debug` archives stay at `-O0`, the iOS and iOS Simulator archives at `-O2`, the `oracle` and `oracle-g1`
  variants at `-O3`. The build-info file records the level (`native-image.optimization-level`), and the build fails when
  native-image resolved another one than the build asked for. `-Dsdk.optimize=O2` builds the library at the old level.
  * The new build variant `compact` keeps the old build: GraalVM Community at `-O2` with the Serial GC, for Linux x64
    and aarch64, Windows x64, macOS arm64 and macOS x64 (`graal-native-sdk-<version>-<platform>-compact.zip`), built for
    every release and required for it. Its tests run on Linux x64, Windows x64, macOS arm64 and macOS x64 on every
    merge to `main` and every night; Linux aarch64 has no tests, like its regular build. The NuGet package
    `DxFeed.Graal.Native`, the dependency of `DxFeed.Graal.Net`, now has the `compact` libraries, so its size stays as
    before; the new package `DxFeed.Graal.Native.O3` has the regular `-O3` libraries of all five platforms and replaces
    it like `DxFeed.Graal.Native.Oracle` (`ExcludeAssets="all"` on `DxFeed.Graal.Native`, the same version).
* **\[MDAPI-708]\[GRAAL]** The new QDS tool `record` (`Qds help record`) records the data of a subscription into a tape
  without losses: `qds record <address> <records> <symbols> -c stream -t <file>`. It writes on the reading thread of the
  connection with the tape writer of the SDK, so a tape that falls behind makes the source wait instead of dropping
  records, as `connect -t` does when the buffer of its endpoint is full. It writes binary and text tapes (no `.gz`,
  `.zip` or split files) and the records of the default scheme that the writer has (a pattern leaves out Message and
  Configuration with a warning); the run ends when a `file:` source ends, after `--stop-after <period>`, or with the
  exit code 1 when the tape fails. Not on iOS. The description of `dxfg_v4_Tools_main` now explains the buffer of
  `connect` (the system property `com.devexperts.qd.impl.matrix.Agent.MaxBufferSize`, about 250-350 bytes per buffered
  record), `dump -t` and `record` for tapes without losses, and that the source must not drop records either.
  * The tape writer no longer crashes when a text tape cannot be created (e.g. in a missing directory): the open fails
    with the error of the file, as for a binary tape.
  * Ctrl+C and SIGTERM (Ctrl+Break too on Windows) stop `record` cleanly: the tape is drained and closed, and the
    exit code is 0; a second signal while it stops ends the process at once. While `record` runs, the library
    handles these signals for the whole process and gives them back to the handlers of the application afterwards.
  * The clone form `qds record <address> <subscription-address> -t <file>` records the union of the subscription of
    the peers that connect to the subscription address, as `connect` does, follows its changes and sends the peers no
    data.
* **\[MDAPI-710]\[GRAAL]** The QD of the macOS x64 and iOS Simulator x86_64 libraries named itself
  `QDS-3.359+file-UNKNOWN` instead of `QDS-3.359` in the header of its tapes and in the describe message of its
  connections, so its tapes differed from those of the other platforms and of the tape writer (`dxfg_v4_tape`). Now it
  is `QDS-<version>` on every platform. GraalVM for JDK 25.0.1, which builds these libraries, finds a package without
  classes for any name, and QD took the absent package of `qds-file` for one of another version.

### For integrators

* QDS 3.360: a system property (`dxfeed.wildcard.enable`, `dxscheme.*`, `dxfeed.aggregationPeriod`,
  `dxendpoint.eventTime` and the others that an endpoint builder supports) now applies to the endpoints of the roles
  `STREAM_FEED`, `STREAM_PUBLISHER` and `LOCAL_HUB` too. An application that sets such a property for its `FEED` or
  `PUBLISHER` endpoints and must keep the endpoints of these roles without it sets the opposite value on their builder
  (`dxfg_v4_DXEndpoint_Builder_withProperty()`): a builder property takes precedence. A wrapper with its own list of
  order sources adds `TSX` and `TSXV` (publishable `Order`, full order book) and `tsx` and `tsxv` (publishable
  `Order`). A wrapper test that compares the text of a schedule parsing exception needs the new texts.
* An application or a wrapper that compares the text of an exception or of a log record with the address it connected
  to sees `****` in place of the credentials. The masking is best effort: a secret under another key passes, so keep
  secrets out of the application's own logs of an address. The address of an instrument profile connection
  (`dxfg_v4_InstrumentProfileConnection_getAddress`) is not masked: do not log it as is. A failure of a connector
  listener or of a task of the in-place executor reaches the logging listener as a message with the masked stack
  trace and `exception` NULL.
* The regular archives of Linux, Windows and macOS arm64 are about 39 MB larger (94 MB instead of 55 MB per library;
  the archives about 16-17 MB larger). To keep the old size, take the `-compact` archive of your platform, or build with
  `-Dsdk.variant=compact` (or `-Dsdk.optimize=O2`) yourself.
* NuGet: `DxFeed.Graal.Native` keeps its size and speed (the `compact` libraries). For the faster `-O3` libraries,
  reference `DxFeed.Graal.Native.O3` of the same version and exclude the assets of `DxFeed.Graal.Native` (see the README
  of the package); a project that gets both packages fails the build with an error that names them.
* To record a feed into a tape without losses, use `qds record ... -c stream -t <file>` instead of `qds connect ... -t`,
  or `qds dump <address> -t <file>` for what a source sends; with `connect -t`, check the log for "Stream buffer
  overflow".
* The tape writer now has the records `Message` and `Configuration`: dxfg_v4_qtp_get_record_count() is larger, and the
  records after them in the scheme have other numbers than in v3.20.0. Look a record up by name with
  dxfg_v4_qtp_find_record() instead of keeping its number. A loop over all the records into a text tape must skip
  these two, as dxfg_v4_qtp_writer_begin_record() of them fails there with `DXFG_V4_QTP_ERROR_INVALID_ARGUMENT`.
* A C or C++ build that calls the tape writer (`dxfg_v4_tape_`) now gets a deprecation warning for each call, which
  fails a build that treats warnings as errors. Move to the `dxfg_v4_qtp_` twins, which the wrapper guide lists
  (`docs/wrapper-guide/tape.md`), or define `DXFG_DEPRECATED(message)` empty before the headers until you do (MSVC:
  `/wd4996`). A wrapper that binds the functions by name keeps working until they are removed.
* An iOS application that links the files of the `aarch64-ios` or `ios-simulator` archive itself, without
  `link-flags.txt` or the XCFramework, links `libdxfg_v4_tape.a` too: the image object needs it now. A wrapper that
  reported the tape writer as not available on iOS can bind its functions there.
* A wrapper with a cancellable history request (a cancellation token, a context) maps its cancel to
  dxfg_v4_Promise_cancel() of the promise of `dxfg_v4_HistoryEndpoint_getTimeSeriesPromise()`. The synchronous
  `dxfg_v4_HistoryEndpoint_getTimeSeries()` cannot be aborted: only its connect and read timeouts bound it.
* A wrapper that bound the login handler only under the check of the advanced revision may bind it always: its
  functions are stable since 3.21.0, with the names and the signatures of 3.20.0.
* 3.22.0 (moved to 4.0.0) removes macOS x64: the `x86_64-osx` archive and its `-compact` variant, the x86_64 slice of
  the macOS framework of the XCFramework and `osx-x64` in the NuGet packages. The iOS Simulator becomes arm64-only: the
  `ios-simulator` archive and the iOS Simulator framework of the XCFramework lose x86_64. An application that runs on
  Intel Macs or in an x86_64 iOS Simulator stays on 3.21; a wrapper that ships these files announces the same in its
  next release.
* 3.22.0 (moved to 4.0.0) raises the minimum iOS version from 12.0 to 15.0 for the `aarch64-ios` and `ios-simulator`
  archives and the iOS frameworks of the XCFramework. An application that supports iOS 12, 13 or 14 stays on 3.21 or
  raises its deployment target; a wrapper that ships these files announces the same in its next release.

## v3.20.0

* **\[MDAPI-676]\[GRAAL]** The file thread of the tape writer formats a text record with about 10-25% less CPU on
  Linux and Windows x64, so with two or more CPUs a text tape is written 7-30% faster, and on a single CPU it is again
  at least as fast as before MDAPI-674. Records are formatted straight from the packed frame with one jump per field and
  shorter paths for integers, decimals and symbols; the output is byte for byte the same. The CPU of the calling thread
  and the binary format are unchanged.
* **\[MDAPI-675]\[GRAAL]** The libraries are built with GraalVM 25.6 (`graal-25.6.5.1`, JDK 25.0.5.1). The GraalVM of
  the platforms: GraalVM Community 25.6.5.1 for Linux, Windows, macOS arm64, iOS and the iOS Simulator arm64; Oracle
  GraalVM 25.6.5.1 for the `oracle` and `oracle-g1` variants; GraalVM Community for JDK 25.0.1 for macOS x64 and the
  iOS Simulator x64, as before. The trust store (root CAs and blocked certificates) is the same as in GraalVM 25.5.
  Publishing, receiving and writing tapes run at the same rate as with GraalVM 25.5 within the measurement noise
  (Windows x64, regular and `oracle` builds); the library size is unchanged.
* **\[MDAPI-651]\[GRAAL]** Documented a limit of the QDS `connect` tool with a tape and the stream or history contract
  (`connect -c stream ... -t <file>`, see `dxfg_v4_Tools_main`): when the tape falls behind the incoming data, it drops
  the oldest records not yet written and goes on, with only "records skipped" lines and a `Dropped:` counter in the log.
  QDS has no option that makes the tool wait for the tape; the Java tool drops the same way, only at higher feed rates,
  since the library formats a text tape several times slower than the JVM.
* **\[MDAPI-652]\[GRAAL]** The NetTest tools (C `NetTest` and Java `NetTestApi`) no longer lose the tail of a tape.
  At the end of a run `p` waits until its endpoints have processed what was published (`awaitProcessed`) and only
  then closes them; before, the records still in the buffer of a `tape:` connector were dropped at the close. With
  the role `PUBLISHER` a tape still drops its oldest records when it falls behind the publisher, so `p` with a tape and
  that role prints a warning that names `--role STREAM_PUBLISHER`, with which the tape has every published record. The
  `-D` properties of a run with a `STREAM_*` role now also go to the endpoint builders, since those endpoints do not
  read the system properties: before, a `STREAM_PUBLISHER` tape ignored `-Ddxfeed.wildcard.enable=true` and stayed
  empty. At the stop `NetTestApi` no longer interrupts a generator inside a publish call (only one that has not
  stopped in 5 s), which dropped the rest of a batch blocked on a full `STREAM_PUBLISHER` buffer while it was still
  counted. The [NetTest specification](docs/wrapper-guide/nettest.md) has these rules.
* **\[MDAPI-647]\[GRAAL]** Documented a limit of the `oracle-g1` build variant: a wrong value of a heap or GC option
  of the isolate (`-Xmx64q`, also `-Xms`, `-Xmn`, `-XX:MaxHeapSize`, `-XX:ParallelGCThreads` and the others listed in
  `graal_isolate.h`), or a maximum heap size larger than the address space, ends the process with the exit code 1
  instead of failing `graal_create_isolate`. The G1 GC of Oracle GraalVM parses these options itself; the other
  variants are not affected. See [Build variants](README.md#build-variants).
* **\[MDAPI-674]\[GRAAL]** The tape writer formats text tapes on its file thread. The calling thread only packs each
  record, so a text record costs it about 65 ns of CPU instead of 165 on Linux and Windows x64, close to a binary one;
  the output is byte for byte the same. With two or more CPUs the wall time of a text tape is about the same or lower;
  on a single CPU it is about 15% higher, since both threads share it. Running out of memory while formatting is sticky
  like an error of the file: the later calls and `close` return `DXFG_V4_TAPE_ERROR_OUT_OF_MEMORY`. `TapeBench` reports
  the CPU of the rest of the process next to that of the calling thread.
* **\[MDAPI-672]\[GRAAL]** The tape writer writes text tapes about twice as fast. Numbers and strings are formatted
  with fewer branches and divisions, the setters of a text record take the fast path of a binary one, and the offset
  of the local time zone is looked up once per 15 minutes of event time unless it changes within them. `TapeBench`
  reports the size of a text tape given with its options (`--file t.txt[format=text]`).
* **\[MDAPI-660]\[GRAAL]** Login handlers renew the token of a connection without a restart. The experimental
  `dxfg_v4_LoginHandler_new` in `dxfg_v4_endpoint.h` creates a named handler with a C function and an optional token,
  and an address selects it with `[login=callback:<name>]`. The handler sends its current token to the server and calls
  the function when it has none or the server rejected it; the application answers with
  `dxfg_v4_LoginRequest_complete` or `dxfg_v4_LoginRequest_fail`, during the call or later from another thread.
  `dxfg_v4_LoginHandler_setToken` replaces the token before it expires: the next connection and the next login request
  of the server use it, and `dxfg_v4_DXEndpoint_reconnect` switches a live connection at once. See
  [Authentication](README.md#authentication).
  * `dxlink:` addresses take `[login=callback:<name>]` too: the value of the token goes as the dxLink AUTH token. A
    dxLink server gives the same reason to a new connection and after a rejected token, so each connector sends each
    current token once without a call and calls the function on the next request with the same token.
  * The `DxfgClient` case `LoginHandlerCase` (`lh`) is a sample of a login handler: the function fetches the token on
    another thread, and the token is renewed with `dxfg_v4_LoginHandler_setToken`. `DxfgClient lh local` runs it
    against a local publisher that requires a login.
* **\[MDAPI-659]\[GRAAL]** Migrated to QDS 3.359
  (see the [QD release notes](https://github.com/devexperts/QD/blob/master/ReleaseNotes.txt)) for its default trading
  schedules. US equities trade 23/5 from Sunday 2026-12-06 21:00 ET, which opens the trade date 2026-12-07: the trading
  day of `NewYorkETH`, `XNAS`, `EquityUS`, `ARCX` and the other US equity venues ends at 20:15 ET instead of midnight,
  the pre-market session of `NewYorkETH`, `XNAS`, `EquityUS` and `ARCX` starts at 21:00 ET of the previous day, and the
  day of `OPRA` and `OPRA15` ends at 20:15 ET too. New schedules: the Canadian `XMOD`, `NEON` and `XCNQ`, `Gettex`,
  `Gettex_CERT`, `OPRA_GTH_EQ`, `OPRA15_GTH_IDX` and `OPRA15_GTH_ETF`; `XTSE` is in the time zone `Canada/Eastern` and
  has an after-market session from 16:15 to 17:00.
* **\[MDAPI-133]\[GRAAL]** A dxlink endpoint no longer prints `SLF4J: Failed to load class
  "org.slf4j.impl.StaticLoggerBinder"` and two more lines to stderr. The library has the no-operation SLF4J binding
  for the reflections library of dxlink, so the messages that reflections logs through SLF4J are dropped.
* **\[MDAPI-648]\[GRAAL]** `dxfg_v4_system_get_build_info()` with `DXFG_V4_BUILD_INFO_GC` gives `G1 GC` in the
  `oracle-g1` build variant instead of NULL: when the runtime names no garbage collectors, the value is the GC of the
  build variant. The `SystemNativeTest` cases run in a process each, so the build info and runtime statistics cases
  run in `oracle-g1` too.
* **\[MDAPI-657]\[GRAAL]** The experimental `dxfg_v4_tape.h` starts a writer of QD tapes that runs in C++ code of the
  library, without an isolate and without the QD pipeline. This release has its scheme (the records of the default
  dxFeed scheme with their fields and QD serial types, and the QD version of a tape) and the life cycle of a writer:
  `dxfg_v4_tape_writer_open()` takes a tape address (`file.qds[format=binary,time=none]`) and creates the file,
  `close`, `release` and `get_error`. The library needs no C++ runtime library for it. Building the SDK on Linux needs a C++17 compiler (devtoolset-10 on Oracle
  Linux 7, found by itself, or `TAPE_WRITER_CXX`).
  * The writer writes binary tapes record by record: `dxfg_v4_tape_find_record()`, `dxfg_v4_tape_writer_find_field()`,
    `dxfg_v4_tape_writer_begin_record()`, the setters of the field values (`set_int`, `set_long`, `set_wide_decimal`,
    `set_string`), `end_record()` and `end_batch()`. The tapes are byte for byte the ones QD writes (`time=message`,
    `time=field`, `time=none`, event flags), and a file thread of the writer writes them to disk. The new `TapeBench`
    app measures the writer.
  * The writer writes text tapes too (`format=text`), byte for byte the ones QD writes, in the local time zone of the
    process. As in QD, a symbol or a string value that ends in a backslash makes a text line that QD's reader rejects;
    such values need the binary format. `dxfg_v4_tape_writer_write_batch()` writes an array of `dxfg_v4_tape_record_t` in one call, as if each
    record were written by the per-record calls and the batch then ended; it gives an error code per record, and an
    empty string in it needs a non-NULL pointer (NULL is the null string).
    `dxfg_v4_tape_is_available()` answers 1, and `dxfg_v4_system_is_feature_supported()` reports
    `DXFG_V4_FEATURE_TAPE_WRITER` (not on iOS). `TapeBench --api batch` measures the batch call.
  * `dxfg_v4_tape_writer_find_fields()` finds the fields of a record in one call, and `dxfg_v4_tape_writer_set_double()`
    sets a decimal field from a double, rounded as QD rounds it.
  * The wrapper guide has a page for the writer: [Tape writer](docs/wrapper-guide/tape.md).
* **\[MDAPI-633]\[GRAAL]** NetTestApi says "cannot bind" only for a port that cannot be bound. Any other failure to
  start the metrics server says `cannot start the HTTP server`, and on Windows, where an antivirus may block the Unix
  domain socket of the NIO selector in the temporary folder, the message adds the hint to set
  `-Djdk.net.unixdomain.tmpdir`. See [Metrics](tools/nettest/README.md#metrics).
* **\[MDAPI-635]\[GRAAL]** NetTestApi measures the lag with a precise clock on Windows and sends no multicast:
  * Its clock has the resolution of `System.nanoTime()`. It was `Instant.now()`, which steps by about 1 ms on Windows,
    so the consumer read the lag about 0.5 ms low, and below zero against the native producers.
  * The QD `TimeSyncTracker` (UDP multicast to `239.192.51.45:5145`) is disabled as in the native SDK;
    `-Dcom.dxfeed.sdk.TimeSyncTracker.enable=true` turns it on.
* **\[MDAPI-627]\[GRAAL]** NetTest and NetTestApi: Quote events, events from a queue and the CPU time in the summary:
  * They publish and receive Quote events (`--event Quote`), and the NetTest consumer can take the events from an
    event queue instead of a listener (`--delivery poll`). The NetTest kit adds the optional features `quote` and
    `delivery`. See [NetTest](docs/wrapper-guide/nettest.md).
  * The summary adds `runtime.cpu_ns`, the CPU time of the run in nanoseconds. `cpu_percent_mean` is a whole percent,
    which is 100 ns per record at 100k records per second; the CPU time per record is `cpu_ns / records`. A wrapper's
    tool may leave the key out.

### For integrators

* The default schedules of a library come with its QDS version and apply to every date. A library with QDS 3.358 or
  earlier gives the old US equity days and sessions after Sunday 2026-12-06 21:00 ET, and this version gives the new
  ones also for earlier dates: a trading day before 2026-12-07 ends at 20:15 ET here too. QD advises to upgrade after
  the Friday 2026-12-04 20:00 ET close and before Sunday 2026-12-06 21:00 ET. A library that cannot be upgraded in
  time can load the new defaults with `dxfg_v4_Schedule_downloadDefaults` or `dxfg_v4_Schedule_setDefaults`.
* To renew the token of a connection without a restart, create a login handler with `dxfg_v4_LoginHandler_new` before
  the connect and add `[login=callback:<name>]` to the address (`dxlink:` addresses too). Give the handler the new
  token with `dxfg_v4_LoginHandler_setToken` before the old one expires; call `dxfg_v4_DXEndpoint_reconnect` only when
  the live connection must switch at once. Fetch a token on a thread of the application attached to the isolate
  (`graal_attach_thread`) and answer the request from there: the function of the handler runs on the thread that
  reads the connection, which receives nothing until the function returns. On a `dxlink:` address the function cannot
  tell a new connection from a rejected token, so it answers with the token it has only when that token is known to
  be valid; an answer with a rejected token calls it again. The `lh` case of `DxfgClient` shows the whole cycle.
* An address with `[login=callback:<password>]`, a basic login of a user named `callback`, now selects a login handler
  of that name and fails to connect if there is none: give such a user with `user=` and `password=` instead.
* A wrapper can offer token renewal with the login handlers of `dxfg_v4_endpoint.h`: its callback runs on a connection
  thread and must not block, the request handle is the callback's to release, and the user data must stay valid until
  the handler is released. The name is global in the isolate, so a wrapper that hides it behind its own handler object
  generates a unique one and builds the address itself. A failed request leaves the connection without data until the
  server's authentication timeout (5 minutes by default) or a reconnect.
* The tape writer of `dxfg_v4_tape.h` needs no isolate and no attached thread. Check `dxfg_v4_tape_is_available` first;
  the iOS builds have no writer, that function included. A wrapper in C, C++, Rust, Swift or .NET writes a record at
  a time; one in Go, Node.js or Python writes batches with `dxfg_v4_tape_writer_write_batch`, where an empty string
  needs a non-NULL pointer. Call `dxfg_v4_tape_writer_close` and check its result: it writes the rest of the tape, so
  its error may be the first. See [Tape writer](docs/wrapper-guide/tape.md).
* With the `oracle-g1` variant, check the heap and GC options that the application passes to `graal_create_isolate`
  (sizes such as `-Xmx`, thread counts, percentages) before the call: a wrong value ends the process there instead of
  returning an error code.
* To write a tape with a NetTest tool, run `p` with `--role STREAM_PUBLISHER` (or `-c stream`) and
  `-Ddxfeed.wildcard.enable=true`: with the role `PUBLISHER` the tape lacks the records that it could not keep up
  with. A run of a `STREAM_*` role with `-D` options now applies them to its endpoints too; drop an option that it
  should not apply. The NetTest of a language API follows the [NetTest specification](docs/wrapper-guide/nettest.md):
  `awaitProcessed` before the close of the endpoints of `p`, the `-D` properties on the builders of the stream roles,
  and the warning for a tape of the role `PUBLISHER`.
* A wrapper that ships the QDS tools (`Qds connect -c stream ... -t <file>`) should say in its tool documentation that
  a tape of the stream or history contract that cannot keep up loses records: record a fast feed to a binary tape or
  with the Java QDS tools, and check the log for "records skipped".

## v3.19.0

* **\[MDAPI-626]\[GRAAL]** Build information of the library, and the NetTest tools closer to their specification:
  * The stable `dxfg_v4_system_get_build_info()` (`dxfg_v4_system.h`, feature `DXFG_V4_FEATURE_BUILD_INFO`) tells how
    the library was built and what runs it: the QDS version, the vendor and version of the runtime, the target machine
    of the build (`-march`) and the garbage collectors, keys `DXFG_V4_BUILD_INFO_*`. The values are text for display
    and records, not for parsing.
  * The C NetTest writes them to `tool.qd_version` and `tool.build` of its summary file, which were `null`, and follows
    the whole NetTest specification now. `tool.build.vendor` of the Java NetTestApi is the vendor version of the JVM
    (`java.vendor.version`) when it has one.
  * The NetTest kit has a Prometheus configuration and a Grafana dashboard for the `nettest_*` metrics of every tool
    (`docs/wrapper-guide/nettest/monitoring/`, "Prometheus and Grafana" in the wrapper guide).
  * The specification settles what the tools of other APIs asked about: the rate errors of `-r`, an option value that
    starts with `-`, the summary intervals (they cover the whole run), `schedule_slip`, the `runtime` totals, the coarse
    wall clocks and the last block after a failure; the kit has vectors for the first two.
  * The summary file of the Java NetTestApi has the intervals before the first tick and the short last one too, as the
    C tool's, and its `schedule_slip.max_ns` is the largest slip of the measured intervals (of all when none is
    measured) without the slip at the end added. It prints the last block of a run shorter than the statistics period,
    as the C tool does.
  * The NetTest tools take `-h` and `-help` as `--help`. The C NetTest prints the usage for `--help` anywhere outside
    the value of an option, also after an invalid argument, as the specification says.
  * A signal while the C NetTest reads its symbols (a large IPF file) ends it, once the symbols are read, with the
    summary of the status `stopped_by_signal`, and a second signal ends the process at once; the specification says so
    for every tool.

* **\[MDAPI-603]\[GRAAL]** `dxfg_v4_system_shutdown`, `dxfg_v4_system_close_all_and_await_termination` and
  `dxfg_v4_DXEndpoint_closeAndAwaitTermination` no longer wait forever for an endpoint with the executor of
  `dxfg_v4_ExecutorBaseOnConcurrentLinkedQueue_new`: the endpoint terminates only after the tasks it scheduled on the
  executor have run, so these functions now run them on the calling thread while they wait. The active listeners of
  such an endpoint may be called on that thread. See [Shutdown](README.md#shutdown).
* **\[MDAPI-581]\[GRAAL]** Migrated to QDS 3.358
  (see the [QD release notes](https://github.com/devexperts/QD/blob/master/ReleaseNotes.txt)). QD now reads the
  deserialization allow-list `META-INF/SerialClassWhitelist.txt` itself, so the SDK no longer installs it by reflection
  into QD; the classes it accepts stay the same ([Deserialization](README.md#deserialization)). The new address
  properties of QD work in the library: `maxSub` limits the subscription of a channel of a server address
  (`:7400[channels=(ticker[maxSub=100])(stream[maxSub=50])]`), and `statusPeriod` (10 s by default) sets how often a
  connection reports the records it dropped and the subscription it rejected to its peer and to the log; the new
  connection attributes of JMX show these counts. Control characters
  other than tab, line feed and carriage return in the messages of the log are written as `?`. Among the fixes of QD:
  the NIO writer of a connection no longer hangs in its selector loop, the thread-local object pool no longer keeps
  every object it hands out, and a closed RMI connection releases its composed responses; the holidays of 2027.
* **\[MDAPI-602]\[GRAAL]** The README explains the LeakSanitizer reports inside the SDK at the exit of a process that
  does not tear the isolate down (the memory of the isolate's runtime, up to about 11 KB, which does not grow), and the
  two ways for sanitizer tests: tear the isolate down, or suppress `leak:libDxFeedGraalNativeSdk`, which also hides the
  leaks in callbacks and unreleased handles. See [LeakSanitizer](README.md#leaksanitizer).
* **\[MDAPI-622]\[GRAAL]** The documentation of `dxfg_v4_system_shutdown`, the README and the wrapper guide state what
  holds after the call, now covered by `ShutdownTest`: a second call is allowed and closes the endpoints created since
  the first; the promise handlers, the `dxfg_v4_Object_finalize` functions and the day and session filters are still
  called; a new isolate works, also after the old one is torn down, except in `oracle-g1`. They describe how a wrapper
  bounds the wait of the call. `V4_Conventions`, the README and the
  [wrapper guide](docs/wrapper-guide/versioning.md) state that a deprecated function is migrated to its replacement,
  never by its name, and list the 11 older functions whose `dxfg_v4_` name is another overload and the alternatives of
  another shape; the build checks the lists against `dxfg-api.json`. No function changes.
* **\[MDAPI-623]\[GRAAL]** 72 experimental functions and 4 event structures are stable now, with the same names and
  signatures: the functions of `IndexedTxModel`, `TimeSeriesTxModel` and `TxModelListener`
  (`dxfg_v4_event_model.h`), of `IndexedEventTxModel` (`dxfg_v4_indexed_event_tx_model.h`) and
  `SubscriptionController` (`dxfg_v4_subscription_controller.h`),
  `dxfg_v4_DXFeedSubscription_getSubscriptionController`, `dxfg_v4_DXFeedSubscription_getTotalDroppedEvents`, and the
  structures `dxfg_nuam_order_t`, `dxfg_nuam_trade_t`, `dxfg_nuam_time_and_sale_t` and `dxfg_order_imbalance_t`.
  Where the Java member is `@Experimental` in QD, a change of it does not reach the C function; if it is removed
  without a replacement, the function stays, its body is replaced by one that fails with
  `UnsupportedOperationException`, and the function is deprecated and removed only in a major release
  ([wrapper guide](docs/wrapper-guide/versioning.md)). The event peek of `TimeSeriesTxModel`, the feed filters, the
  ready signal of an event queue, the listener of the message connectors and the last connection errors stay
  experimental. The deprecation messages of the older functions no longer call the replacement experimental.

### For integrators

* Migrate every call of a deprecated function to the `replacements` of `dxfg-api.json` (the function its deprecation
  message names), never to the `dxfg_v4_` function of the same name: for 11 older functions, e.g.
  `dxfg_Schedule_getInstance`, that is another overload, which compiles and binds but does something else. Check the
  migrations made so far against the list in the [wrapper guide](docs/wrapper-guide/versioning.md).
* Bind the functions of MDAPI-623 unconditionally: move them out of the check of
  `dxfg_v4_system_get_advanced_revision()`. A wrapper that keeps them under the check works while the revision stays
  1, but a later increment for the experimental functions would make it drop the stable ones too.

## v3.18.0

* **\[MDAPI-577]\[GRAAL]** [NetTest](src/main/c/src/apps/NetTest) writes the JSON summary of the
  [NetTest specification](docs/wrapper-guide/nettest.md) (`--summary <file>`, schema `nettest-summary/1`) with the
  intervals, the e2e lag percentiles of an HdrHistogram, the publishing time, the schedule slip, the runtime and the
  connector statistics, and serves them in the Prometheus text format (`--metrics-port [<host>:]<port>`, the line
  `{*NetTestMetrics-<name>*}`). `--warmup <time>` marks the first intervals as warm-up and leaves them out of the
  totals. `-r` keeps an intended schedule from the first batch that sleeps without a busy wait and catches up after a
  delay, instead of the token bucket; the statistics lines are as before.
* **\[MDAPI-582]\[GRAAL]** [NetTest](src/main/c/src/apps/NetTest) generates the symbols of QD NetTest
  (`java.util.Random` with the seed of QD's `SymbolGenerator`) in the order of first appearance, so a run that mixes it
  with QD NetTest or `NetTestApi` and `-S <n>` gets the whole stream; before, the two sets barely overlapped and only
  `-S <n>@<file>` avoided it. The [NetTest specification](docs/wrapper-guide/nettest.md) and its kit follow, with
  vectors for 10, 1000 and 100000 symbols.
* **\[MDAPI-574]\[GRAAL]** [NetTestApi](tools/nettest) has the consumer mode of the
  [NetTest specification](docs/wrapper-guide/nettest.md): `NetTestApi c <address>` subscribes each instance to its
  slice of the symbols and reports the mean end-to-end lag in microseconds from the nanosecond time of the events. It
  stops with exit code 1 when no records come for 30 s after a record or for 60 s after the connection (`no_data`), or
  when the first 1000 events have no nanosecond part (`nano_missing`). `-c stream|ticker` sets the contract and the
  roles of both modes as the specification does. The command line, its error texts and the statistics lines follow the
  specification: the long options take `--option=value`, a repeated option takes its last value, and the label of the
  publisher's statistics is `NetTestProducerSide` instead of `NetTestApiProducerSide`, with a line per instance also
  for one instance.
* **\[MDAPI-576]\[GRAAL]** [NetTestApi](tools/nettest) follows the whole
  [NetTest specification](docs/wrapper-guide/nettest.md): `--summary <file>`
  writes the JSON summary `nettest-summary/1` with the intervals, the end-to-end lag percentiles (HdrHistogram), the
  publishing calls, the schedule slip and the runtime, also after `no_data`, `nano_missing` or Ctrl+C;
  `--metrics-port [<host>:]<port>` serves `/metrics` in the Prometheus text format and prints the `NetTestMetrics`
  line; `--warmup <time>` leaves the first intervals out of the totals. With `-r` the publisher keeps one schedule of
  whole batches and reports its slip instead of taking from QD's rate limiter. The events come from the xorshift64*
  pools of the specification, the generated symbols keep the order of their first appearance, and the statistics
  lines go to stdout at the multiples of the period on the wall clock, without the prefix of QD's log.
* **\[MDAPI-575]\[GRAAL]** [NetTest](src/main/c/src/apps/NetTest) gets the consumer mode of the
  [NetTest specification](docs/wrapper-guide/nettest.md): `NetTest c <address>` subscribes to the events of a producer
  through `dxfg_v4_DXFeed_createSubscription()` and prints `{*NetTestConsumerSide-<name>*}` blocks with the mean
  end-to-end lag in microseconds, from the time and the nanosecond part of each event against the clock of the
  consumer. It stops with exit code 1 when the first 1000 events lack the nanosecond part (`nano_missing`) or when the
  records stop on an open connection (`no_data`). Both modes take `-c stream|ticker` and `--role` with the roles of
  the specification, the long names of the options, `--option=value` and `--help`; the default roles stay PUBLISHER
  on `p` and become STREAM_FEED on `c`.
* **\[MDAPI-579]\[GRAAL]** Benchmark builds of the library: `-Dmarch=<level>` builds it for another CPU level than
  `-march=compatibility` of the releases (the default), and the build fails when native-image resolved another level
  than the one requested (`native-image.march` of the build-info file); the README describes how to build with another
  GraalVM (`-Dgraalvm.version`) and its limits ([Build variants](README.md#build-variants)). The TeamCity build
  `Benchmark archive` builds the Linux x64 archive of a variant, a `-march` and a GraalVM, named by them, and deploys it
  nowhere; the releases are built as before.
* **\[MDAPI-543]\[GRAAL]** The SDK deserializes only the classes of an allow-list
  (`META-INF/SerialClassWhitelist.txt`: the dxFeed and QD classes, the JDK collections, boxed values and exceptions)
  in the attachments of `Message` and `Configuration`, the object fields of QD records and the results of the ORCS
  `PriceLevelService`; QD 3.357 accepted every class registered in the library, including the JMX and RMI ones. An
  attachment of another class is NULL in C, an ORCS result of another class fails the call. The README describes the
  risk of the JMX RMI connector (the endpoint property `jmx.rmi.port`): no authentication, all network interfaces, and
  how to filter what it deserializes with `-Djdk.serialFilter` in the isolate arguments
  ([Deserialization](README.md#deserialization)).
* **\[MDAPI-544]\[GRAAL]** A security policy ([SECURITY.md](SECURITY.md)): the latest minor version of 3.x gets the
  security fixes, a vulnerability is reported privately on GitHub and acknowledged within 5 business days. Every
  archive with a library except the XCFramework (the SBOMs of the macOS and iOS archives describe it) has its CycloneDX
  SBOM, `docs/graal-native-sdk-sbom.cdx.json`: the Java libraries in the library, the GraalVM that built it and its
  JDK. The GitHub release has the SBOM of each archive and `SHA256SUMS`, the
  SHA-256 checksums of its files ([SBOM and checksums](README.md#sbom-and-checksums)).
* **\[MDAPI-542]\[GRAAL]** The README describes how the SDK follows the security fixes of GraalVM and the JDK
  ([Security updates of GraalVM and the JDK](README.md#security-updates-of-graalvm-and-the-jdk)): a library contains
  the JDK of the GraalVM that built it, and a version built with the fixed GraalVM is released within 30 days of a
  Critical Patch Update or of a GraalVM release that fixes vulnerabilities, at once when a fix concerns the libraries.
  The GraalVM of the platforms: GraalVM Community 25.5.5.0.3 (JDK 25.0.5) for Linux, Windows, macOS arm64, iOS and the
  iOS Simulator arm64; Oracle GraalVM 25.5.5.0.3 for the `oracle` and `oracle-g1` variants; GraalVM Community for JDK
  25.0.1 for macOS x64 and the iOS Simulator x64, the last GraalVM released for macOS x64. These two stay supported but
  get no security fixes of the JDK or GraalVM made after JDK 25.0.1. The libraries are not affected by
  CVE-2026-114938 (the AVX-512 Base64 decoder): the Linux x64 and Windows x64 libraries are built for the baseline
  x86-64 CPU (`-march=compatibility`) and Native Image checks only AVX and AVX2 at run time, so the AVX-512 code is not
  in them; the macOS x64 and iOS Simulator x64 libraries are built with GraalVM for JDK 25.0.1, which predates that
  code; the arm64 libraries have no such code.
* **\[MDAPI-565]\[GRAAL]** [NetTest](src/main/c/src/apps/NetTest) builds against an unpacked SDK archive, outside the
  build of the library: `cmake -S src/main/c/src/apps/NetTest -B <dir> -DDXFG_SDK_DIR=<unpacked archive>`, with the
  SDK library copied next to the executable. The C test `NetTestStandalone` builds it this way against the archive of
  the build and runs it once, so the C tests now need the archive of `mvn package` in `target/`.
* **\[MDAPI-540]\[GRAAL]** A new page of the wrapper guide, the [NetTest specification](docs/wrapper-guide/nettest.md)
  (`nettest/1`), is the contract of the NetTests of all language APIs, so that one benchmark stand runs them side by
  side: the command line, the events and their pools, the output lines, the consumer, the summary file, the metrics and
  the exit codes, with a kit of test vectors in `docs/wrapper-guide/nettest/`. [NetTest](src/main/c/src/apps/NetTest)
  and [NetTestApi](tools/nettest) now build every endpoint with `dxscheme.nanoTime=true`, so their events carry the
  nanosecond part of the time without an option, also through STREAM_FEED consumers; `-Ddxscheme.nanoTime=false` turns
  it off, and a peer without the property still receives the events, with the nanosecond part 0. Their READMEs list
  how they differ from the specification.
* **\[MDAPI-541]\[GRAAL]** On macOS x64 and the iOS Simulator x64, whose libraries are built with GraalVM
  jdk-25.0.1, `graal_create_isolate()` now prints to stderr why it rejects an isolate option (`Error: <reason>`)
  before it returns 22, as on the other platforms; before, it returned 22 without a word.
  [NetTest](src/main/c/src/apps/NetTest) names the options it passed to the isolate when the isolate rejects one, on
  every platform (`NetTest: the isolate rejected one of the options: -Xmx64m -XX:+NetTestNoSuchOption`), instead of
  pointing at a reason above, and accepts `-Xss<size>`, the stack size of the threads that the isolate starts.
* **\[MDAPI-578]\[GRAAL]** A new function, `dxfg_v4_MessageConnector_getIoStatistics()`, reads the I/O statistics of a
  message connector into a `dxfg_v4_message_connector_io_stats_t`: all ten cumulative I/O counters of QD's statistics
  (the data and subscription records, the bytes, the lag sums and the round-trip time sums, read and written) and the
  open and closed connections. The lags and round-trip times are in microseconds, summed over the records; the round-trip
  time is 0 until the first heartbeats, and the counters stay 0 on iOS and the iOS Simulator. The feature
  `DXFG_V4_FEATURE_MESSAGE_CONNECTOR_IO_STATISTICS` tells whether the library has the function. The function, the
  struct and the feature are stable. `dxfg_v4_MessageConnector_getStatistics()` and its struct are unchanged; the
  header now says that a stopped connector (replaced, disconnected or closed) reads 0 for the data records of its
  statistics, as for the new I/O counters, since QD closes them: only the bytes and the connection counts stay.
  [NetTest](src/main/c/src/apps/NetTest) reads the new statistics when the library has the feature, and
  [NetTestApi](tools/nettest) reads the same counters of its QD: both export `nettest_connector_lag_seconds_total` (on
  `c` only), `nettest_connector_rtt_seconds_total` and `nettest_connector_sub_records_total` on `/metrics` and fill the
  `v2` of each connector in the summary, as the [NetTest specification](docs/wrapper-guide/nettest.md) defines.

### For integrators

* A wrapper of the message connectors (C++, Rust, .NET, Go) can wrap `dxfg_v4_MessageConnector_getIoStatistics()` for
  the lag and the round-trip time of a connector: check `DXFG_V4_FEATURE_MESSAGE_CONNECTOR_IO_STATISTICS` with
  `dxfg_v4_system_is_feature_supported()` before binding it, since a library before 3.18.0 does not have it. Keep the
  v1 `dxfg_v4_MessageConnector_getStatistics()` binding as it is; its struct does not change.

## v3.17.0

* **\[MDAPI-526]\[GRAAL]** [NetTest](src/main/c/src/apps/NetTest) passes its `-Xmx<size>`, `-Xms<size>`,
  `-Xmn<size>` and `-XX:<option>` arguments to the Graal isolate, as `java` takes them (`-Xmx512m -XX:+PrintGC`), so
  that the heap and the GC log of the isolate can be set for a benchmark; an option that the isolate rejects, or
  another `-X` argument, exits with 2. At the end of the run the tool closes all endpoints and tears the isolate down,
  so `-XX:+PrintGCSummary` prints its summary.
* **\[MDAPI-527]\[GRAAL]** A new Java tool, [NetTestApi](tools/nettest), publishes generated Trade or TimeAndSale
  events through the `DXPublisher` of the dxFeed Java API with the command line of
  [NetTest](src/main/c/src/apps/NetTest) and prints the statistics line of the QD tool `NetTest p`, so that the event
  layer can be benchmarked in Java next to the C API and QD. It is a tool of QD's `Tools` and is deployed with every
  release as `com.dxfeed:graal-native-sdk-nettest` (the all-in-one jar has the classifier `all`); it is not part of the
  SDK archives. The NetTest README now says that a TimeAndSale consumer needs `-c stream`.
* **\[MDAPI-528]\[GRAAL]** The last connection error (`dxfg_v4_MessageConnector_getLastError()`,
  `dxfg_v4_DXEndpoint_getLastConnectionError()`) is no longer lost when QD's other socket thread of the connection
  closes it first. In a few percent of the connections, a TLS failure (for example, a `tls+` address of a plain port)
  was reported only by the next connect attempt, 10–20 s later.
* **\[MDAPI-529]\[GRAAL]** A new function, `dxfg_v4_system_get_runtime_statistics()`, reads the runtime statistics
  of the isolate into a `dxfg_v4_runtime_stats_t`: the heap used, committed and maximum, the young and full garbage
  collections with their time, the eden, survivor and old generation use, the live, peak, daemon and started threads,
  the uptime, the CPU time of the process and the available processors. A value that the platform or the GC does not
  give is -1: the GC and heap pool fields on G1, and the allocated bytes with GraalVM 25.5. The feature
  `DXFG_V4_FEATURE_RUNTIME_STATISTICS` tells whether the library has the function.
  [NetTest](src/main/c/src/apps/NetTest) prints a runtime line after each statistics block: the heap used and
  committed, the collections of the period with their time, and the CPU load of the process
  (`{*NetTestRuntime-NetTest*} heap 120 MB of 256 MB, gc 3 (15 ms), cpu 85%`); the summary line is unchanged.
* **\[MDAPI-533]\[GRAAL]** [NetTestApi](tools/nettest) prints the same runtime line for its JVM after each statistics
  block, so that the heap, the GC and the CPU load of one benchmark can be compared between the JVM and the Graal
  isolate. `gc` counts the stop-the-world collections of all collectors; the concurrent cycles of G1, ZGC and
  Shenandoah are not counted. The QD NetTest lines are unchanged.

## v3.16.0

* **\[MDAPI-513]\[GRAAL]** A logging listener (`dxfg_v4_logging_set_listener()`) at the level TRACE or ALL no
  longer breaks the calls that log at a Java level the SDK has no constant for: since 3.14.0 such a call (for example
  `dxfg_v4_DXEndpoint_connect()`, which logs at `FINER`) failed with `NullPointerException`. The listener now gets
  `FINER` as TRACE, `CONFIG` as DEBUG and any other level as the next lower SDK level, and a failed listener call drops
  its record instead of failing the code that logged (the first failure is reported to stderr).
* **\[MDAPI-514]\[GRAAL]** `dxfg_v4_DXEndpoint_Builder_withProperties()` and the deprecated
  `dxfg_DXEndpoint_Builder_withProperties()` close the properties file before they return, also on an error. Before,
  the file stayed open until the garbage collection: every call leaked a file handle, and on Windows the file could not
  be deleted, renamed or rewritten meanwhile.
* **\[MDAPI-515]\[GRAAL]** `dxfg_v4_DXEndpoint_getInstanceWithRole()` is deprecated in favour of
  `dxfg_v4_DXEndpoint_createWithRole()`, which does the same: despite its name it never returned the singleton of the
  Java `DXEndpoint.getInstance(Role)`. It is removed in 4.0.0. `dxfg_v4_message_connector.h` now documents what a
  connector answers after a replace, a disconnect or the close of its endpoint, that a listener added to a closed
  endpoint is never called, and that a server socket connector of `:7400` returns the address `*:7400`.
* **\[MDAPI-520]\[GRAAL]** A new tool, [NetTest](src/main/c/src/apps/NetTest), publishes generated Trade or
  TimeAndSale events through `dxfg_v4_DXPublisher_publishEvents()` at a fixed rate and prints the statistics line of
  the QD tool `NetTest p`, so that publishing over the C API can be benchmarked like the QD API. It is built with the C
  samples and is not part of the SDK archive.
* **\[MDAPI-522]\[GRAAL]** Every archive has `docs/graal-native-sdk-build-info.properties`: the SDK version, the
  GraalVM that built the library, the optimization level, target machine and garbage collector that native-image
  resolved, and the options the build passed to it. The libraries and the headers do not change.
* **\[MDAPI-522]\[GRAAL]** The NuGet package `DxFeed.Graal.Native` no longer gives the warning MSB4011 (the targets
  imported twice) in .NET Framework projects.
* **\[MDAPI-522]\[GRAAL]** Two build variants, built with Oracle GraalVM at `-O3`, come with the regular archives:
  `oracle` (the Serial GC; Linux x64 and arm64, macOS arm64, Windows x64) and `oracle-g1` (the G1 GC, one isolate per
  process; Linux x64 and arm64, macOS arm64). Their archives end with `-oracle` and `-oracle-g1`
  (`graal-native-sdk-<version>-amd64-linux-oracle.zip`), and the NuGet packages `DxFeed.Graal.Native.Oracle` and
  `DxFeed.Graal.Native.Oracle.G1` replace `DxFeed.Graal.Native`. The C API and the library names are the same. The
  libraries contain the Oracle GraalVM runtime, distributed under the GraalVM Free Terms and Conditions. See
  [Build variants](README.md#build-variants).

### For integrators

* A call of `dxfg_v4_DXEndpoint_getInstanceWithRole()` now gives a deprecation warning, which fails a build that
  treats warnings as errors; call `dxfg_v4_DXEndpoint_createWithRole()` instead.

## v3.15.0

* **\[MDAPI-509]\[GRAAL]** The libraries are built with GraalVM 25.5 (`graal-25.5.5.0.3`, JDK 25.0.5.0.3). A library
  trusts the root CAs of the JDK that builds it unless the application sets `javax.net.ssl.trustStore`, so it no
  longer trusts the eMudhra and Comodo roots that JDK 25.0.5 removes (`comodoaaaca`, `emsigneccrootcag3`,
  `emsignrootcag1`, `emsignrootcag2`) and rejects the eMudhra TLS CAs G3B that it blocks (CVE-2026-91403,
  CVE-2026-114820). The macOS x64 and iOS Simulator x64 libraries are still built with GraalVM `jdk-25.0.1`, the last
  one for macOS x64, but with the trust store of GraalVM 25.5; the distrust rules that later JDKs implement in code
  (the Chunghwa ePKI Root CA) are not in them.

### For integrators

* A connection to a server whose certificate chains up to one of the removed roots now fails the TLS handshake. An
  application that sets `javax.net.ssl.trustStore` keeps its own trust store.

## v3.14.0

* **\[MDAPI-478]\[GRAAL]** The message connectors of an endpoint (`dxfg_v4_message_connector.h`): what an endpoint
  is connected to and how much data flows, as `com.devexperts.qd.qtp.MessageConnector` reports it.
  `dxfg_v4_DXEndpoint_getConnectors()` returns the current connectors, one per address of the address string, released
  by `dxfg_v4_message_connector_list_release()`. A connector reports its name, kind (`DXFG_V4_MESSAGE_CONNECTOR_KIND_*`:
  a client or a server socket, or another), configured address with the credentials masked, the addresses it is
  connected to now, its state (`DXFG_V4_MESSAGE_CONNECTOR_STATE_*`: connecting, connected, disconnected), whether it is
  active, its open and closed connection counts, and its statistics (`dxfg_v4_MessageConnector_getStatistics()`: bytes
  and data records read and written, without resetting them; the data record counts stay 0 on iOS and the iOS Simulator,
  whose SDK has no QD monitoring). A connector listener (experimental: `dxfg_v4_MessageConnectorListener_new()`,
  `dxfg_v4_DXEndpoint_addMessageConnectorListener()`, `dxfg_v4_DXEndpoint_removeMessageConnectorListener()`) is called
  after the state changes, also of the connectors of a later connect, on one thread of the SDK;
  `dxfg_v4_system_shutdown()` stops that thread. `DXFG_V4_FEATURE_MESSAGE_CONNECTORS` reports the family.
* **\[MDAPI-477]\[GRAAL]** The last connection error of a message connector and of an endpoint, and `log.level` that
  really sets the level of logging.
  * The last connection error (experimental, `dxfg_v4_message_connector.h`): why a connect failed or a connection
    dropped. `dxfg_v4_MessageConnector_getLastError()` and `dxfg_v4_DXEndpoint_getLastConnectionError()` return a copy
    (`dxfg_v4_connection_error_t`, released by `dxfg_v4_ConnectionError_release()`) or NULL: the time, the configured
    address with the credentials masked, the category (`DXFG_V4_CONNECTION_ERROR_*`: DNS, connect failed (refused or
    timed out), read timeout, heartbeat timeout, closed by remote, TLS, I/O, other), whether an established connection
    dropped, the exception class name, a bounded message and the error count. The endpoint keeps its newest error
    after a connect to another address; a successful connection clears nothing. The error is recorded before the
    connector listener is called. The SDK captures the errors from QD's log records, without the logging listener and
    at any `log.level`; with another `log.className` nothing is captured, and a level the user sets on QD's connector
    loggers wins. `DXFG_V4_FEATURE_CONNECTION_ERRORS` reports the family.
  * `log.level`, `err.level`, `dxfg_logging_set_log_level()` and `dxfg_logging_set_err_level()` (and their v4
    functions) also set the level of the root logger of `java.util.logging` when `log.className` is
    `com.devexperts.logging.InterceptableLogging`: `DEBUG` and `ALL` now produce the messages below `INFO`, and the
    messages below the level are no longer created. The default `log.level` is `INFO`, which was already the effective
    default.
* **\[MDAPI-479]\[GRAAL]** Migrated to QDS 3.357
  (see the [QD release notes](https://github.com/devexperts/QD/blob/master/ReleaseNotes.txt)). The close of a live
  instrument profile connection (`dxfg_InstrumentProfileConnection_close()`,
  `dxfg_v4_InstrumentProfileConnection_close()`, `dxfg_v4_system_shutdown()`) now ends its thread and its connection to
  the server at the next data from the server, a heartbeat at the latest (every 10 seconds), and nothing received after
  the close reaches the collector (QD-1802). Before, the thread stayed in the socket read while the server kept the
  stream open: the collector still got the updates and `graal_tear_down_isolate()` did not return. QDS 3.357 also fixes
  the exception in `DXEndpoint.close()` of an endpoint built with an executor (QD-1801) and an
  `ArrayIndexOutOfBoundsException` in the distribution of concurrent subscriptions that closed connections (QD-1804).
* **\[MDAPI-501]\[GRAAL]** On macOS x64 `graal_create_isolate()` now installs the no-op handlers of `SIGPIPE` and
  `SIGXFSZ`, as on Linux and macOS arm64 since 3.7.0: a write to a socket closed by the peer fails with an error
  instead of killing the process. The macOS x64 library is built with an older GraalVM, which installed them only in
  native executables. `-XX:-EnableSignalHandling` still turns them off, and a handler or `SIG_IGN` of the application is
  kept.
* **\[MDAPI-503]\[GRAAL]** The wrapper guide and the conformance kit, for the authors of wrappers in other languages.
  * The wrapper guide (`docs/wrapper-guide/` in every archive, the "Wrapper guide" of the C API reference) states the
    contract between the SDK and a wrapper: threads and attachment (long-lived threads, releases from finalizers),
    ownership, return codes and outcomes, tiers and the start-up check, which delivery to use for what, and what the
    kit proves.
  * The conformance kit (`kit/` in the archives with a dynamic library and `CMakeLists.txt`) checks a wrapper by
    running it: a runner (C++17 source) sends the requests of scenarios over a line protocol to an adapter written in
    the wrapper's language and checks the responses. The scenarios cover the fields of Quote, Profile, TimeAndSale,
    Order, Candle and Message, the ownership of polled lists, the outcomes of a poll, conflation, streams and drops,
    polls on other threads, the ready signal, shutdown and tear-down, and the skips of an advanced-revision mismatch.
    They publish to a `DXFG_ENDPOINT_ROLE_LOCAL_HUB` endpoint in the adapter's process, with no network. A reference
    adapter on the C API is included, and the SDK's CTest runs the kit with it on every platform.
  * The build checks that the guide and the kit name only functions, types, features and event fields that the API
    description has, none of them deprecated. No exported function is changed or added.

### For integrators

* Check `DXFG_V4_FEATURE_MESSAGE_CONNECTORS` with `dxfg_v4_system_is_feature_supported()` before binding the connector
  functions. Bind the experimental listener functions only when `dxfg_v4_system_get_advanced_revision()` equals
  `DXFG_V4_ADVANCED_REVISION` of the headers the wrapper is built with.
* `dxfg_v4_message_connector_list_release()` releases the list with all its handles; clone a connector with
  `dxfg_v4_JavaObjectHandler_clone()` to keep it. The handles stay valid after the endpoint is closed. A connect to
  another address replaces the connectors, so read the list anew. The connector handle passed to a listener is valid
  during the call only.
* For a status display, reading the connectors on a timer is enough. The listener is called on one thread of the SDK
  for the whole isolate, one call at a time; fast changes of a connector may come as one call, so the listener reads
  the current state. It should return quickly and may call any function of the SDK, `dxfg_v4_DXEndpoint_connect()`
  included. Remove a listener before releasing it.
* Data arrives when `read_data_records` grows between two reads of the statistics; `read_bytes` grows on heartbeats
  too. The counters are never reset: compute the rates from the differences. `dxfg_v4_message_connector_stats_t`
  keeps its layout; new counters will come with a new function.
* In the explicit shutdown of the application, call `dxfg_v4_system_shutdown()` first (it also stops the listener
  thread), then release the remaining handles.
* The README section "Message connectors" has an example, and `DxfgClient mc` prints the connectors of an endpoint.
* Check `DXFG_V4_FEATURE_CONNECTION_ERRORS` and the advanced revision before binding the connection error functions.
  Treat an unknown category as `DXFG_V4_CONNECTION_ERROR_OTHER`: new categories may come. Release every error with
  `dxfg_v4_ConnectionError_release()`. Read the error in the connector listener or after a state other than
  connected; its time tells how old it is.
* An application that set `log.level` to `DEBUG` or `ALL` with `InterceptableLogging` now gets the debug messages it
  asked for; set `INFO` to keep the output as before.
* On macOS x64 an application that relied on `SIGPIPE` keeping its default action (ending the process) now gets
  `EPIPE` from the write instead, as on the other platforms; a workaround that sets `SIG_IGN` itself can stay or go.
* 4.0.0, the next major release, removes the deprecated functions of the C API (marked `DXFG_DEPRECATED`: the
  functions that have a `dxfg_v4_` twin, `dxfg_free_strings()` and `dxfg_free_string_to_double_map_entries()`). To
  find the calls, build with the deprecation warnings on (do not define `DXFG_DEPRECATED` empty and do not disable
  the warning C4996 of MSVC), then move each call to the function that its warning names. A warning that ends in
  "(experimental)" names an experimental function (the twins of `IndexedTxModel`, `TimeSeriesTxModel` and the other
  experimental Java API): it may change in a minor release, so a wrapper checks
  `dxfg_v4_system_get_advanced_revision()` before binding it. The experimental functions themselves are not removed.
* Wrapper authors: read the wrapper guide, then write an adapter for the conformance kit and run it in strict mode on
  every platform the wrapper supports (`kit/README.md` in the archive).

## v3.13.0

* **\[MDAPI-466]\[GRAAL]** The event queue (`dxfg_v4_event_queue.h`): the events of a subscription received on the
  application's own thread, without callbacks. `dxfg_v4_EventQueue_new()` creates a queue on a subscription (on one
  attached to a feed, before its symbols are added, as for a listener); `dxfg_v4_EventQueue_poll()` waits up to a
  timeout and returns the events as a `dxfg_v4_event_type_list`, or the positive codes `DXFG_EVENT_QUEUE_NO_EVENTS`
  and `DXFG_EVENT_QUEUE_CLOSED`;
  `dxfg_v4_EventQueue_wakeUp()`, `dxfg_v4_EventQueue_close()` and `dxfg_v4_EventQueue_getDroppedEvents()` complete it.
  The SDK retrieves the events only when the queue is polled, on the polling thread, so the lasting events are
  conflated and the buffers of the SDK bound the memory; the lost events are counted. `dxfg_v4_system_shutdown()` and
  `dxfg_v4_NativeListener_deactivateAll()` close the queues, so the polling threads can leave the SDK before
  `graal_tear_down_isolate()`. The executor of a subscription with an event queue cannot be changed:
  `dxfg_v4_DXFeedSubscription_setExecutor()`, `dxfg_v4_SubscriptionController_setExecutor()` and their older functions
  fail with `IllegalStateException`. `dxfg_v4_DXFeed_detachSubscriptionAndClear()` does not wait for a poll of the
  queue of the subscription.
* **\[MDAPI-468]\[GRAAL]** The shared event queue: one thread polls many subscriptions and runs the models.
  `dxfg_v4_EventQueue_create()` creates a queue without a subscription, `dxfg_v4_EventQueue_attach()` attaches a
  subscription with an `int64_t` tag, and `dxfg_v4_EventQueue_pollTagged()` returns a `dxfg_v4_tagged_event_list` (the
  events and a parallel array of their tags, released by `dxfg_v4_tagged_event_list_release()`); a subscription close
  detaches only that subscription. `dxfg_v4_EventQueue_getExecutor()` returns the queue's executor for the models, the
  instrument profile collector, the subscription and controller setters, the endpoint builder and the promise handlers:
  their listeners run inside the polls on the polling thread, and a poll that ran only their work returns
  `DXFG_EVENT_QUEUE_NO_EVENTS` at once. A closed queue calls no listener of the application, also from the work it
  still runs for the SDK. A queue made by `dxfg_v4_EventQueue_new()` stays bound to its subscription and rejects
  `attach` and `getExecutor`. The executor of an attached subscription is refused by every function that accepts an
  executor (`IllegalStateException`); `dxfg_v4_ExecutorBaseOnConcurrentLinkedQueue_processAllPendingTasks()` fails with
  `IllegalArgumentException` for an executor it did not create, instead of a `ClassCastException`.
* **\[MDAPI-482]\[GRAAL]** Stable and experimental functions. A stable function changes only by deprecation and is
  removed only in a major release; an experimental one may change or be removed in a minor release, and an incompatible
  change gives it a new name. The experimental functions are marked `DXFG_EXPERIMENTAL` (`dxfg_common.h`, empty unless
  the application defines it first, e.g. as a deprecation attribute) and listed on the "Experimental declarations" page
  of the C API reference: the twins of the experimental Java API (`dxfg_v4_indexed_event_tx_model.h`,
  `dxfg_v4_subscription_controller.h`, `dxfg_v4_DXFeedSubscription_getSubscriptionController()`,
  `dxfg_v4_DXFeedSubscription_getTotalDroppedEvents()`, the `IndexedTxModel`, `TimeSeriesTxModel` and `TxModelListener`
  functions of `dxfg_v4_event_model.h`). These 73 functions came out in 3.12.0 with no tier and are experimental from
  now on; their older twins stay until 4.0.0 as the other deprecated functions do, and their deprecation messages say
  that the replacement is experimental. Later advanced headers with experimental functions only are not included by
  `dxfg_v4_api.h`; the header check of the build enforces the boundary. The Nuam and `OrderImbalance` event types are
  experimental in their descriptions. `dxfg_v4_system_get_version()`, `dxfg_v4_system_get_advanced_revision()`
  (`DXFG_V4_ADVANCED_REVISION`, now 1) and `dxfg_v4_system_is_feature_supported()` (`DXFG_V4_FEATURE_EVENT_QUEUE`,
  `DXFG_V4_FEATURE_SHARED_EVENT_QUEUE`) let a wrapper check the library before it binds the other functions.
* **\[MDAPI-483]\[GRAAL]** The description of the C API for wrapper generators: every archive has `dxfg-api.json` next
  to the library, generated from the headers and the same on every platform. It lists the version, the advanced
  revision, the features, the headers with their tiers and the functions, types and macros with their tiers and the
  versions that added them; a function has its return type, its parameters with `DXFG_OUT`, the functions that
  release its results and its `DXFG_DEPRECATED` replacements. The build checks the headers against the committed
  description of 3.12.0: a stable declaration is not changed or removed, an experimental one changes only with a higher
  `DXFG_V4_ADVANCED_REVISION`, and a new declaration needs `@since`. See "API description" in the README.
* **\[MDAPI-484]\[GRAAL]** The library no longer prints the JDK warning about `sun.misc.Unsafe` ("A terminally
  deprecated method in sun.misc.Unsafe has been called", from `com.devexperts.util.AtomicArraysUnsafe` of QD) to
  stderr of the application: the image is built with `--sun-misc-unsafe-memory-access=allow`.
* **\[MDAPI-485]\[GRAAL]** The ready signal of an event queue: an event loop polls without a reader thread.
  `dxfg_v4_EventQueue_setReadySignal()` (experimental, `dxfg_v4_event_queue.h`) gives a queue an OS object of the host,
  which the SDK makes ready whenever the queue has work (the events of a subscription, the work of a model or the
  collector, a wake-up, the close): a non-blocking file descriptor on Linux, macOS and iOS
  (`DXFG_V4_READY_SIGNAL_FD`, an `eventfd` or the write end of a pipe; a blocking or read-only descriptor is refused
  with `IllegalArgumentException`), an event on Windows (`DXFG_V4_READY_SIGNAL_WINDOWS_EVENT`). The loop waits for the
  object, resets it and polls with the timeout 0; no work is left without a signal, and a signal without work gives
  `DXFG_EVENT_QUEUE_NO_EVENTS`. The host creates, owns and closes the object, after the queue is closed; the SDK never
  closes it and does not write to it after the signal is removed or the queue is closed.
  `DXFG_V4_FEATURE_EVENT_QUEUE_READY_SIGNAL` reports the function; `DXFG_V4_ADVANCED_REVISION` stays 1. A loop that
  cannot wait for a foreign object (the asyncio proactor loop and libuv on Windows) keeps a reader thread.

* **\[MDAPI-488]\[GRAAL]** A promise created, completed and failed from C (`dxfg_v4_feed.h`):
  `dxfg_v4_Promise_new()` creates a promise, `dxfg_v4_Promise_complete()` completes it with a Java object handle (or
  NULL) and `dxfg_v4_Promise_getResult()` reads the result of a promise of any kind as a handle.
  `dxfg_v4_Promise_completeExceptionallyWithClassNameAndMessage()` fails a promise and
  `dxfg_v4_Promise_failedWithClassNameAndMessage()` creates a failed one, with an exception of the named class and the
  message. The class comes from a fixed set (`RuntimeException`, `IllegalArgumentException`, `IllegalStateException`,
  `UnsupportedOperationException`, `java.io.IOException`, `CancellationException`, `TimeoutException`, by their fully
  qualified names); any other name gives a `RuntimeException` whose message starts with the name. As in Java, the first
  result wins: a later completion does nothing and returns success. `dxfg_Promise_failed()`,
  `dxfg_v4_Promise_failed()` and the `completeExceptionally` functions that take a `dxfg_exception_t` keep their
  behaviour; their descriptions point to the new functions.
* **\[MDAPI-491]\[GRAAL]** The instrument profile writer (`dxfg_v4_ipf.h`):
  `dxfg_v4_InstrumentProfileWriter_writeToFile()` writes a list of profile structures to a file and
  `dxfg_v4_InstrumentProfileWriter_writeToBytes()` to memory, as a new `dxfg_v4_byte_list` (`dxfg_v4_javac.h`, released by `dxfg_v4_byte_list_release()`, never NULL on success);
  `writeHandlesToFile()` and `writeHandlesToBytes()` do the same for a list of profile handles. As in Java, the name
  selects plain text, `.gz` or `.zip`. The custom fields of the structures are written: the header lists their names.
  A NULL argument or list element fails with `IllegalArgumentException` before anything is written, data over
  `Integer.MAX_VALUE - 8` bytes with `IllegalStateException`. The description of `dxfg_instrument_profile2_t` no
  longer says that the handle of its custom fields always shares them with the profile: a field added through the
  handle may move them to a new storage.

* **\[MDAPI-489]\[GRAAL]** Four members of the Java API that the SDK did not export, and the exceptions of the ORCS
  server with their classes. The new listeners stop on release and on `dxfg_v4_NativeListener_deactivateAll()`.
  * `dxfg_v4_ObservableSubscriptionChangeListener_newWithConfigurationChanged()` (`dxfg_v4_events.h`) creates a
    subscription change listener with the `configurationChanged` callback (called, for example, when the aggregation
    period changes); each of its four callbacks may be NULL.
  * `dxfg_v4_DXFeedTimeSeriesSubscription_getFromTime()` returns the time that
    `dxfg_v4_DXFeedTimeSeriesSubscription_setFromTime()` set.
  * `dxfg_v4_AuthOrderSource_create()` creates an AuthOrderSource from the entries of identifiers and symbols; a NULL
    entry, symbol list or symbol and a duplicate identifier fail the call.
  * `dxfg_v4_OnDemandPropertyChangeListener_new()`, `dxfg_v4_OnDemandService_addPropertyChangeListener()` and
    `dxfg_v4_OnDemandService_removePropertyChangeListener()` report the property changes of an on-demand service
    (`replaySupported`, `replay`, `clear`, `speed`, `time`) with the old and the new values, each with its kind
    (`DXFG_V4_ON_DEMAND_PROPERTY_VALUE_NULL` for null).
  * The `PriceLevelService` functions (also the older `dxfg_PriceLevelService_*`) report the exceptions of the ORCS
    server with their classes: an unsupported order source gave an `UndeclaredThrowableException` over
    `java.lang.Exception` and now gives `IllegalArgumentException`, as in Java. The image registers for serialization
    the classes of the serialization whitelist of ORCS.

* **\[MDAPI-492]\[GRAAL]** The feed filter of QD (`DXFeedFilter`, `dxfg_v4_feed_filter.h`, experimental): a filter
  of named categories, each a QD filter expression (a list, a pattern, a range, an `ipf[...]` file), built with
  `dxfg_v4_DXFeedFilter_newBuilder()`, `_Builder_withCategory()`, `_Builder_withCategories()` and `_Builder_build()`
  for an endpoint. It accepts subscriptions and events (`_accept()`, `_acceptEvent()`) and names their first matching
  category (`_getCategory()`, `_getEventCategory()`, NULL when none matches). A dynamic filter (an expression with an
  update period) has a tracker (`dxfg_v4_DXFeedFilterTracker_*`) with the current version and listeners
  (`dxfg_v4_DXFeedFilterListener_new()`), called on a thread of the SDK; a listener may add, remove or release
  listeners from its call. `DXFG_V4_FEATURE_FEED_FILTER` reports the family.

* **\[MDAPI-490]\[GRAAL]** Day and session filters with user data, and an event peek of the time series model that
  works. `dxfg_v4_DayFilter_newWithUserData()` and `dxfg_v4_SessionFilter_newWithUserData()` (`dxfg_v4_schedule.h`)
  take the conditions of the Java constructors and a function with `void *userData`: a day or a session is accepted
  when it passes the conditions and the function returns 1. A condition of `DXFG_V4_FILTER_ANY` (-1) is not checked;
  a flag other than -1, 0 or 1 or an unknown session type fails with `IllegalArgumentException`. The function gets a
  handle that the SDK releases after the call. The filters are plain Java objects:
  `dxfg_v4_NativeListener_deactivateAll()` does not stop them.
  `dxfg_v4_TimeSeriesTxModel_Builder_withEventPeekFunction()` (experimental, `dxfg_v4_event_model.h`) calls a function
  for each event before the listener gets the list, on the model's executor; NULL removes it, and it is not called
  inside the tasks of a closed event queue or after `deactivateAll`.
  `DXFG_V4_FEATURE_TIME_SERIES_TX_MODEL_EVENT_PEEK` reports it. `dxfg_TimeSeriesTxModel_Builder_withEventPeek()` and
  its v4 twin stay no-ops.

## v3.12.0

* **\[MDAPI-458]\[GRAAL]** The `dxfg_v4_` functions: the operations of the C API in one form. A v4 function returns the
  `int32_t` status only (`DXFG_EXECUTE_SUCCESSFULLY` or `DXFG_EXECUTE_FAIL`), writes its result to the last parameter,
  marked `DXFG_OUT` (a NULL result means "no value", never an error), returns collections as `dxfg_v4_<element>_list`
  with a `_release` function, and its name has no digit suffix: an overload is named by its parameters. Its types are
  `dxfg_v4_` typedefs of the older ones, so the older and the v4 functions can be mixed. The headers are
  `dxfg_v4_<area>.h`, all included by `dxfg_v4_api.h` and `dxfg_api.h`; the rules are in the "The v4 functions" group of
  the C API reference. The prefix names a generation of the C API, not a release of the SDK: later releases, major
  ones included, keep it until these rules change. This release adds the twins of:
  * `dxfg_free()` (`dxfg_common.h`) and the functions of `dxfg_javac.h`, `dxfg_catch_exception.h`, `dxfg_endpoint.h`,
    `dxfg_feed.h`, `dxfg_subscription.h`, `dxfg_publisher.h` and `dxfg_events.h`, e.g.
    `dxfg_v4_get_and_clear_thread_exception()`, `dxfg_v4_JavaObjectHandler_release()`,
    `dxfg_v4_DXEndpoint_createWithRole()`, `dxfg_v4_DXEndpoint_getState()` (writes the enum value),
    `dxfg_v4_Promise_getException()` (no `(dxfg_exception_t *)-1` marker) and `dxfg_v4_promise_list_release()`.
  * The functions of `dxfg_ipf.h`: the instrument profiles are read, iterated and given to a collector as structures
    (`dxfg_v4_instrument_profile_data_t`, the older `dxfg_instrument_profile2_t`) in
    `dxfg_v4_instrument_profile_data_list`, e.g. `dxfg_v4_InstrumentProfileReader_readFromFile()`,
    `dxfg_v4_Iterable_InstrumentProfile_next()`, `dxfg_v4_InstrumentProfileCollector_updateInstrumentProfiles()`. The
    forms with profile handles keep a suffix (`dxfg_v4_InstrumentProfileReader_readFromFileAsHandles()`,
    `dxfg_v4_Iterable_InstrumentProfile_nextHandle()`,
    `dxfg_v4_InstrumentProfileCollector_updateInstrumentProfileHandles()`).
  * The functions of `dxfg_schedule.h`: `dxfg_v4_Schedule_getInstance()` takes an instrument profile structure,
    `dxfg_v4_Schedule_getInstanceByProfileHandle()` a handle and `dxfg_v4_Schedule_getInstanceByDefinition()` a
    definition string; a day or a session that is not found is written as NULL. `dxfg_v4_session_list_release()`
    releases the sessions of a list together with the list, `dxfg_v4_session_list_wrapper_release()` the list only.
  * The functions of `dxfg_glossary.h`: the arrays with a size become lists, `dxfg_v4_double_list` (the price
    increments), `dxfg_v4_string_to_double_map_entry_list` (the map of additional underlyings) and
    `dxfg_v4_cfi_value_list` (the values of a CFI code).
  * The functions of `dxfg_event_model.h`, `dxfg_indexed_event_tx_model.h`, `dxfg_ondemand.h`, `dxfg_orcs.h`,
    `dxfg_candlewebservice.h`, `dxfg_subscription_controller.h`, `dxfg_logging.h`, `dxfg_system.h` and `dxfg_qds.h`,
    e.g. `dxfg_v4_OrderBookModel_getFilter()` (writes the enum value), `dxfg_v4_system_get_property()` (a missing
    property is written as NULL), `dxfg_v4_OnDemandService_getInstanceByEndpoint()`,
    `dxfg_v4_OnDemandService_replayWithSpeed()`, `dxfg_v4_PriceLevelService_getOrdersWithCaller()` and
    `dxfg_v4_symbols_by_order_source_map_entry_list_release()`. A function that already has the v4 form gets a twin with
    the `dxfg_v4_` name and types.
* **\[MDAPI-458]\[GRAAL]** **Deprecated:** `dxfg_free()` and the functions of `dxfg_javac.h`, `dxfg_catch_exception.h`,
  `dxfg_endpoint.h`, `dxfg_feed.h`, `dxfg_subscription.h`, `dxfg_publisher.h`, `dxfg_events.h`, `dxfg_ipf.h`,
  `dxfg_schedule.h`, `dxfg_glossary.h`, `dxfg_event_model.h`, `dxfg_indexed_event_tx_model.h`, `dxfg_ondemand.h`,
  `dxfg_orcs.h`, `dxfg_candlewebservice.h`, `dxfg_subscription_controller.h`, `dxfg_logging.h`, `dxfg_system.h` and
  `dxfg_qds.h`: each one is marked `DXFG_DEPRECATED` and names its v4 twin. The instrument profile forms with an array
  and a size, `dxfg_free_strings()` and `dxfg_free_string_to_double_map_entries()` have no twin: their deprecation names
  the list function or the release function of the list. They work as before and are removed in 4.0.0.
* **\[MDAPI-458]\[GRAAL]** The build checks that the C API headers declare the functions that the library exports, with
  the same numbers of parameters, that every older function is marked `DXFG_DEPRECATED` in favour of declared `dxfg_v4_`
  functions, that `dxfg_v4_api.h` includes every `dxfg_v4_*.h` and that `dxfg_api.h` includes `dxfg_v4_api.h`
  (`-Dapi.headers.check.skip=true` skips it).
* **\[MDAPI-464]\[GRAAL]** `dxfg_v4_NativeListener_deactivateAll()` (`dxfg_v4_javac.h`) deactivates all the
  listeners of the isolate created by the `dxfg_*Listener_new` functions and waits for their callbacks in progress on
  other threads; the listeners created afterwards are inactive from the start. `dxfg_v4_system_shutdown()`
  (`dxfg_v4_system.h`) deactivates them and then closes the endpoints and instrument profile connections, as
  `dxfg_v4_system_close_all_and_await_termination()` does, so that no callback runs while they are closed.

### For integrators

* Code that calls a deprecated function gets a compiler warning (C4996 with MSVC, `-Wdeprecated-declarations` with GCC
  and Clang), an error with `-Werror` or `/WX`. Move the call to the v4 twin, or silence the warning: define the macro
  empty before the headers are included (`#define DXFG_DEPRECATED(message)`, or `-DDXFG_DEPRECATED(message)=` with GCC
  and Clang), or disable C4996 with `/wd4996`.
* To stop the callbacks before the objects of the application are destroyed, call `dxfg_v4_system_shutdown()` first
  in the explicit shutdown of the application instead of releasing or deactivating the listeners one by one; then
  release the remaining handles. Do not call it from an exit handler of a DLL: a callback that waits for the loader
  lock never finishes.

## v3.11.0

* **\[MDAPI-453]\[GRAAL]** New functions for the Java API of QDS 3.326–3.351:
  * `dxfg_DXEndpoint_setRequestedAggregationPeriod[Millis]()`, `dxfg_DXEndpoint_getRequestedAggregationPeriod[Millis]()`:
    the aggregation period that the endpoint requests from the server (`DXEndpoint.setRequestedAggregationPeriod`). In
    millis, -1 means that no period is requested.
  * `dxfg_DXEndpoint_getAggregationPeriodInfo()` and `dxfg_DXFeedSubscription_getAggregationPeriodInfo()`: the minimum
    and maximum period that was applied, in millis, negative while unknown (`TimePeriodInfo`).
  * `dxfg_DXFeedSubscription_getTotalDroppedEvents()` (experimental in Java).
  * `dxfg_Schedule_getDefinition()`.
* **\[GRAAL]** The version info of `DxFeedGraalNativeSdk.dll` has the `FileVersion` string, so .NET
  (`FileVersionInfo`, PowerShell `VersionInfo`) reads the company, the description and the versions: before, it showed
  them empty, while Explorer showed them. The copyright year is the year of the build, and an rc build is marked as a
  pre-release.

## v3.10.0

* **\[GRAAL]** The C API reference of a release is generated by Doxygen 1.18.0, the version that checks the headers in
  the pull request build, instead of Doxygen 1.8.5 of the Linux build image: the code samples (`dxfg_logging.h`,
  `dxfg_glossary.h`, `dxfg_javac.h`) are code blocks now, not text with backticks. The reference of 3.9.0 at
  https://dxfeed.github.io/dxfeed-graal-native-sdk/3.9.0/ is published again; its zip in the GitHub release stays as it
  is. The build `Publish C API Docs to GitHub Pages` can publish the reference generated from a tag
  (`env.C_API_DOCS_SOURCE` = `tag`).
* **\[MDAPI-443]\[GRAAL]** The C API reference is online: https://dxfeed.github.io/dxfeed-graal-native-sdk/latest/ (the
  latest release), every release from 3.9.0 on at `https://dxfeed.github.io/dxfeed-graal-native-sdk/<version>/`. The
  new build `Publish C API Docs to GitHub Pages` of the release chain publishes it after `Publish GitHub Release`.
  Every header of `src/main/c/api` describes every type, field and function: what a function returns on error, who
  releases its result and how, on which thread a listener is called, and the Java method a function calls.
* **\[MDAPI-439]\[GRAAL]** IndexedTxModel and TimeSeriesTxModel are part of the SDK now (`com.dxfeed.sdk.model.tx`,
  copied from `dxfeed-model` 2.3.1 without changes): the build no longer needs the artifact
  `com.dxfeed.api.experimental.model:dxfeed-model`. The functions `dxfg_IndexedTxModel_*`, `dxfg_TimeSeriesTxModel_*`
  and `dxfg_TxModelListener_new()` and their types are the same and are described in `dxfg_event_model.h`; the listener
  frees the copies of the source and the events even if its call fails.
* **\[GRAAL]** The release chain releases the SDK in Jira after `Publish GitHub Release`: the new build `Release in Jira`
  creates the version `graal-native-sdk vX.Y.Z` of MDAPI, sets it on the SDK tickets in Waiting for build / Waiting for
  test, resolves them, sends the release mail and releases the version. An rc release changes nothing in Jira.

## v3.9.0

* **\[GRAAL]** The archives no longer contain `docs/changelog.txt` (a list of the commit messages by tags).
* **\[GRAAL]** New Windows archives with the static library of the SDK:
  `graal-native-sdk-<version>-amd64-windows-static-lib.zip` and `graal-native-sdk-<version>-amd64-windows-debug-static-lib.zip`
  (the GitHub release, the Maven classifiers `amd64-windows-static-lib` and `amd64-windows-debug-static-lib`).
  `DxFeedGraalNativeSdk_static.lib` links the SDK into the executable: no DLL, no Visual C++ Redistributable. The
  builds of the `-static-crt` archives make it from the same image and check it before the deploy with the four C
  runtimes.
* **\[GRAAL]** Migrated to QDS 3.356
  (see the [QD release notes](https://github.com/devexperts/QD/blob/master/ReleaseNotes.txt)) and `orcs-api` /
  `auther-api` 549. The event structures stay the same; the only change of the C API is the executor of the endpoint,
  see the next item.
* **\[GRAAL]** New `dxfg_DXEndpoint_Builder_withExecutor()` sets the executor of the endpoint's notifications (events,
  state changes, etc.) when the endpoint is built. **Deprecated:** `dxfg_DXEndpoint_executor()`: QDS 3.356 deprecated
  `DXEndpoint.executor(Executor)` in favour of `DXEndpoint.Builder.withExecutor(Executor)` (QD-1795). Changing the
  executor of an endpoint that already works is unsafe: called after `dxfg_DXEndpoint_getFeed()` (or another function
  that uses the feed, e.g. `dxfg_OnDemandService_getInstance2()`), it leaves the feed with the default executor, which
  is shut down, and the last events requests (`dxfg_DXFeed_getLastEventPromise()`, etc.) never complete. The builder
  sets the executor before the endpoint exists, so the order cannot be wrong. `dxfg_DXEndpoint_executor()` still works
  as before and stays in the library.
* **\[MDAPI-304]\[GRAAL]** New Windows archives linked with the static C runtime (`/MT`):
  `graal-native-sdk-<version>-amd64-windows-static-crt.zip` and `graal-native-sdk-<version>-amd64-windows-debug-static-crt.zip`
  (the GitHub release, the Maven classifiers `amd64-windows-static-crt` and `amd64-windows-debug-static-crt`). Their
  `DxFeedGraalNativeSdk.dll` does not need the Visual C++ Redistributable (no `VCRUNTIME140.dll`, `api-ms-win-crt-*.dll`);
  the C API and the other files are the same. Each archive is checked before the deploy, also in a Windows container
  without the Redistributable.
* **\[MDAPI-302]\[GRAAL]** The Windows library can be built with the static C runtime: `-DwindowsStaticRuntime=true`
  (the Maven profile `windowsStaticRuntime`). The JDK libraries of GraalVM are built with `/MD`, so
  `scripts/windows-static-runtime/New-CrtShim.ps1` assembles the pointers of their CRT imports to the static CRT, and
  native-image links the image with them and `libcmt`, `libvcruntime`, `libucrt` instead of the dynamic CRT.

### For integrators

* The archives with the static C runtime were named `-static-mt` in 3.9.0-rc1, now `-static-crt`: download
  `graal-native-sdk-<version>-amd64-windows[-debug]-static-crt.zip` (the Maven classifiers
  `amd64-windows-static-crt` and `amd64-windows-debug-static-crt`).
* The `DxFeedGraalNativeSdk.dll` of the `-static-crt` archives fits an application built with `/MT`, `/MTd`, `/MD` or
  `/MDd`: the C runtime is inside the library.
* The static library of the `-static-lib` archives fits an application built with `/MT`, `/MTd`, `/MD` or `/MDd`,
  without `/NODEFAULTLIB`. Link it with the Windows libraries listed in `link-flags.txt`, or use `CMakeLists.txt` of
  the archive (the target `DxFeedGraalNativeSdk`). Only the `dxfg_*` and `graal_*` functions are visible to the
  application, so the JDK inside (zlib, `JNU_*`) does not clash with its symbols, and the executable exports nothing.
* The changes are described in this file (and in the description of the GitHub release), not in `docs/changelog.txt`.
* The compilers warn where `dxfg_DXEndpoint_executor()` is used (`DXFG_DEPRECATED`: C4996 in MSVC,
  `-Wdeprecated-declarations` in GCC and Clang), so a build that treats warnings as errors fails until the call is
  replaced. Its first call in an isolate logs
  `WARNING: DEPRECATED use of executor() method. Set executor in the DXEndpoint.Builder`.
* Create the endpoint with the builder and pass the executor to it. Wrappers (C++, .NET, Swift, Go) that have a method
  to change the executor of an endpoint should move it to their endpoint builder.
  ```c
  // Before
  dxfg_endpoint_t *endpoint = dxfg_DXEndpoint_create(thread);
  dxfg_DXEndpoint_executor(thread, endpoint, executor);

  // After (dxfg_DXEndpoint_Builder_withRole() for a role other than FEED)
  dxfg_endpoint_builder_t *builder = dxfg_DXEndpoint_newBuilder(thread);
  dxfg_DXEndpoint_Builder_withExecutor(thread, builder, executor);
  dxfg_endpoint_t *endpoint = dxfg_DXEndpoint_Builder_build(thread, builder);
  dxfg_JavaObjectHandler_release(thread, &builder->handler);
  ```
* A custom executor is often not needed: the size of the default thread pool is set by the properties
  `dxfeed.threadPoolSize` (the FEED and ON_DEMAND_FEED roles) and `dxpublisher.threadPoolSize` (PUBLISHER), e.g. with
  `dxfg_DXEndpoint_Builder_withProperty()`; the listeners of one subscription can get their own executor with
  `dxfg_DXFeedSubscription_setExecutor()`.
* Until the migration, call `dxfg_DXEndpoint_executor()` right after the endpoint is created, before
  `dxfg_DXEndpoint_getFeed()` and `dxfg_DXEndpoint_getPublisher()`.

## v3.8.0

* New artifact `graal-native-sdk-<version>-xcframework.zip` (the GitHub release, the Maven classifier `xcframework`):
  `DxFeedGraalNativeSdk.xcframework` with static frameworks for iOS and the iOS Simulator and a dynamic framework for
  macOS (arm64 and x86_64), each with the headers and the Clang module `DxFeedGraalNativeSdk`, for Swift Package Manager
  (`binaryTarget`) and Xcode. The other archives do not change.
* The archives for iOS, the iOS Simulator and macOS contain `link-flags.txt`: the linker flags of an application, the
  platforms and the minimum versions, made from the files of the archive. The build checks that the iOS image links
  with these flags only (without autolinking) before the archive is published.
* iOS and the iOS Simulator: `libDxFeedGraalNativeSdk.o` declares the platform of each architecture
  (`LC_BUILD_VERSION`): `ios` 12.0 on arm64 in `aarch64-ios`, `iossimulator` 14.0 on arm64 and 12.0 on x86_64 in
  `ios-simulator`, so the linker reports an object linked for the wrong platform. native-image declared none (the arm64
  object of the simulator is the object of the device). The size of the object does not change. The build checks
  that the object links with the libraries of its archive before the archive is published.
* The archives for iOS and the iOS Simulator do not contain `CMakeLists.txt` any more: it imported a dynamic library
  that they do not have. The `docs` of the simulator archive do not contain the reports of the build for iOS any more.
* `graal_isolate.h` and `graal_isolate_dynamic.h` are documented (the C API documentation and the headers in the
  archives): the isolate threads, the shutdown and the isolate arguments of `graal_create_isolate_params_t.argv`
  (`-D<name>=<value>`, `-Xmx`, `-XX:` options, `ignore_unrecognized_args`). The documentation described the parameters
  of GraalVM 22 (version 1, without `argc` and `argv`); the build fails if the declarations of the headers differ from
  the ones that native-image generates (the GraalVM of the x64 libraries declares version 4 of the parameters, with
  the same fields).

### For integrators

* iOS and the iOS Simulator: an object of the SDK linked for the wrong platform now fails the link (it was a warning:
  "no platform load command found"). The size of the object and of the linked application does not change.
* `link-flags.txt` of the iOS, iOS Simulator and macOS archives lists the files and the system libraries to link
  (`-framework Foundation -framework CFNetwork -lz`); with autolinking (the default of clang and Xcode) the files and
  `-framework Foundation` are enough, `-lc++` is not needed.
* The iOS archives do not contain `CMakeLists.txt`, the archives contain the documented `graal_isolate.h` (version 5 of
  `graal_create_isolate_params_t`).
* `graal-native-sdk-<version>-xcframework.zip` contains `DxFeedGraalNativeSdk.xcframework`: link it on all the platforms
  instead of the files of the iOS and iOS Simulator archives and of the macOS libraries (Xcode takes the slice of the
  platform); embed it on macOS only (the frameworks for iOS and the simulator are static). Unpack the zip with `ditto`
  or `unzip`: Gradle's `zipTree` turns the links of the macOS framework (`Versions/Current`, ...) into files. A Clang
  module map of the application cannot name the headers inside the framework (they belong to its module
  `DxFeedGraalNativeSdk`): import the module, or copy the headers out. A test bundle that imports the module links a
  second copy of the static SDK, unless autolinking is disabled for it
  (`-Xfrontend -disable-autolink-framework -Xfrontend DxFeedGraalNativeSdk`).

## v3.7.0

* Fixed on macOS x64: the jvmstat support called the 32-bit inode `fdopendir` and `readdir` of the system (GraalVM
  jdk-25.0.1 for macOS x64 declares them without `$INODE64`) but read the 64-bit inode layout of `dirent` when it
  cleaned up the `hsperfdata` directory at the start: it read the file names at a wrong offset and passed them to
  `unlinkat` (the stale files were not removed), and an application with AddressSanitizer aborted at the creation of
  the first isolate. The performance data now stays in the memory of the process on macOS x64 (tools such as `jstat` do
  not see the process there), and the build fails if the library imports a 32-bit inode function.
* Fixed: the macOS library declared the macOS version of the build machine as its minimum version (macOS 26.0 for
  3.6.0, 3.7.0-rc1 and 3.7.0-rc2), so the linker of an application for an older macOS warned that the library was
  built for a newer version. It now declares macOS 14.0 on arm64 and macOS 11.0 on x64, the minimum versions of the
  GraalVM libraries that it is built with, and the build fails if the library declares another version.
* iOS and the iOS Simulator: the JDK library names the system libraries that it needs for the linker
  (`LC_LINKER_OPTION`): `-lz` and `-framework CFNetwork`, so an application links them without adding them. With
  GraalVM 25 (since 3.6.0) the SDK uses the zlib functions of `java.util.zip` (`Inflater`, `Deflater`), and an
  application without `-lz` did not link; an application in C or Objective-C also needed `-framework CFNetwork`
  (Swift adds it with Foundation). The libraries do not embed their own zlib, so there is no conflict with the zlib
  of the application.
* Fixed: on Linux and macOS, the process could be killed by `SIGPIPE` when an endpoint was disconnected or closed
  while its connector wrote to the socket (a QD writer thread writing to a socket already shut down by the stopping
  thread). The SDK now ignores `SIGPIPE` and `SIGXFSZ` as the JVM does: when an isolate is created and the action of
  the signal is the default one, a no-op handler is installed, so such a write fails with `EPIPE` (handled by QD) and
  a handler or `SIG_IGN` set by the application is kept. A no-op handler, unlike `SIG_IGN`, is not inherited by the
  programs that the application executes. It can be turned off with the isolate argument `-XX:-EnableSignalHandling`.
* Fixed the archives for iOS and the iOS Simulator (`aarch64-ios`, `ios-simulator`): an application did not link with
  them since 3.6.0 (undefined symbols such as `Java_java_io_FileInputStream_isRegularFile0` and `svm_get_locale`), as
  their JDK and Substrate VM libraries were built for GraalVM 22. The libraries are now built from the sources of the
  GraalVM versions that build the SDK (see `jre-ios/README.MD`).
* The archives contain only the library of the SDK: they do not contain `management_ext` (`management_ext.dll`,
  `libmanagement_ext.so`, `libmanagement_ext.dylib`) and `libosxkrb5.dylib` any more. native-image copied these JDK
  libraries next to the SDK library: `management_ext` could not even be loaded without the `java` and `jvm` libraries
  of a JDK (the SDK already contains the native code of `OperatingSystemMXBean` that it uses), `libosxkrb5.dylib` is
  needed only for the Kerberos authentication on macOS. The NuGet package never contained them.
* Fixed memory leaks: the release of a `NuamOrder` (`dxfg_EventType_release`, the lists of events, the events of
  the listeners) did not free its strings `client_order_id`, `customer_account`, `customer_info` and `exchange_info`,
  and `dxfg_Exception_release` did not free the method names of the stack trace.
* **\[MDAPI-169\]** Added `dxfg_DXFeed_getLastEvent2` and `dxfg_DXFeed_getLastEvents2`. They only read the given
  events (the caller allocates and frees them with any allocator, as for `dxfg_DXPublisher_publishEvents`) and write
  new events into the output parameter: the last events, or copies of the given events when the last events are not
  available, as `DXFeed.getLastEvent` in Java. They return 0 or -1 on error (the output is `NULL` then). Free the
  results with `dxfg_EventType_release` and `dxfg_CList_EventType_release`.
* **Deprecated:** `dxfg_DXFeed_getLastEvent` and `dxfg_DXFeed_getLastEvents`: they write into the given events and free
  their strings with the SDK's allocator, so an event allocated by the caller leaks the SDK's strings or corrupts
  memory. They still work. The compilers warn where the deprecated functions are used (`DXFG_DEPRECATED`), including
  `dxfg_InstrumentProfileCustomFields_addNonEmptyFieldNames` (deprecated before).
* Fixed the declaration of `dxfg_DXFeedSubscription_getSubscriptionController`: its output parameter is
  `dxfg_subscription_controller_t **`, as the function writes the pointer to the handle there (it was declared as
  `dxfg_subscription_controller_t *`).

### For integrators

* iOS and the iOS Simulator: an application links `libDxFeedGraalNativeSdk.o` and the two `.a` libraries of the
  archive. They name `-lz` and `-framework CFNetwork` for the linker themselves, so they are not needed in the
  linker flags any more (they do no harm there); the SDK checks that the libraries link with `-framework Foundation`
  only.
* Minimum OS versions: macOS 14.0 on arm64 and macOS 11.0 on x64 (before: the version of the build machine, macOS 26.0
  in 3.6.0); iOS 12.0, the iOS Simulator 14.0 on arm64 and 12.0 on x86_64 (the `.a` libraries;
  `libDxFeedGraalNativeSdk.o` declares no platform).
* The archives of Windows, Linux and macOS do not contain `management_ext` and `libosxkrb5.dylib` any more.
* Linux and macOS: an isolate installs no-op handlers of `SIGPIPE` and `SIGXFSZ` when their action is the default one
  (`-XX:-EnableSignalHandling` turns it off).
* macOS x64: tools such as `jstat` do not see the process.
* The compilers warn where `dxfg_DXFeed_getLastEvent` and `dxfg_DXFeed_getLastEvents` are used (use
  `dxfg_DXFeed_getLastEvent2` and `dxfg_DXFeed_getLastEvents2`); a call of
  `dxfg_DXFeedSubscription_getSubscriptionController` that casts its output parameter to
  `dxfg_subscription_controller_t *` may need a change.

## v3.6.0

* **Changed:** the `attachment` of `Message` and `Configuration` (`dxfg_message_t`, `dxfg_configuration_t`) is a UTF-8
  string or `NULL`. Java -> C: a `String` attachment is passed as is (it was JSON before: `"text"` with the quotes),
  another object as its `toString()`, no attachment as `NULL` (it was the string `null`). C -> Java: the attachment
  becomes a `String` (`NULL`: no attachment), it was lost before. So a non-string attachment loses its type when the
  event is published back from C. An attachment that cannot be deserialized is `NULL` with a warning in the log (it
  failed the whole listener call before, e.g. for a `Configuration` without an attachment read from a QD text tape).
  See `dxfg_message_t` for the memory ownership. Arbitrary Java attachments are not supported in C; for a string payload
  prefer `TextMessage` and `TextConfiguration`.
* The SDK library does not use Jackson any more: `jackson-databind` was used only for the attachments, it is a test
  dependency now.
* Pre-releases (e.g. `3.6.0-rc1`): the file version of `DxFeedGraalNativeSdk.dll` has the number of the pre-release
  in the fourth field (`3.6.0-rc2` -> `3.6.0.2`, 0 for a release); the release notes of a version include the changes
  of its pre-releases; the GitHub release of a pre-release is marked as a pre-release. See
  [Pre-releases](README.md#pre-releases).

## v3.5.0

* Fixed the configuration of a project that adds the SDK from a Linux debug build (`*-debug.zip`) without defining
  `INSTALL_SHARED` (`install FILES given no DESTINATION!`): the debug info is installed next to the library then.
* **Changed:** `dxfg_Promise_awaitWithoutException` returns `DXFG_PROMISE_AWAIT_TIMED_OUT` (1) when the wait times out
  (the promise is cancelled then), it returned 0 ("completed") before. 0 still means "completed", -1 means an error.
* **Changed:** the listeners created by the `dxfg_*Listener_new` functions stop calling their functions when their last
  handle is released (`dxfg_JavaObjectHandler_release`), which waits for the calls in progress, so the user data can be
  freed after that. Before, a released listener kept calling its function with the old user data.
  The new `dxfg_NativeListener_deactivate` does the same explicitly. See [Listeners](README.md#listeners).
* **Changed:** the QD `TimeSyncTracker` (UDP multicast to `239.192.51.45:5145` from every process) is disabled by default,
  set the system property `com.dxfeed.sdk.TimeSyncTracker.enable=true` to enable it.
  See [Network activity](README.md#network-activity).
* Added `dxfg_system_close_all_and_await_termination`: closes all the endpoints and instrument profile connections
  created through the SDK, so that `graal_tear_down_isolate` does not wait for their threads forever.
  See [Shutdown](README.md#shutdown). The debug builds print the threads that block the isolate tear-down
  for more than 10 seconds (`-XX:TearDownWarningSeconds`).
* Fixed `MissingReflectionRegistrationError` for the connector properties in addresses (e.g. `:7700[bindAddr=127.0.0.1]`):
  all the properties of the QD connectors, codecs (`ssl`, `tls`, `shaped`, `delayed`) and file/tape parameters
  are registered for reflection.
* `DXFG_EXECUTE_SUCCESSFULLY` and `DXFG_EXECUTE_FAIL` compile in C (they used the C++ cast syntax).
* C API documentation: the endpoint creation functions (`dxfg_DXEndpoint_getInstance2` creates a new endpoint on every
  call), closing, executor, state and event listeners, promises.

## v3.3.1

* Linux debug builds (`*-debug.zip`) include the separate debug info `libDxFeedGraalNativeSdk.so.debug`
  and `gdb-debughelpers.py`; the SDK code keeps frame pointers, so LSan/ASan and gdb unwind the stack through the SDK.
  See [Debug builds](README.md#debug-builds).

## v3.3.0

* **\[MDAPI-420]\[GRAAL]** Migrated to GraalVM 25.4.4.1.1 (JDK 25.0.4); Oracle GraalVM is supported as well.
* Migrated to QDS 3.355 and MDD 548.
    * All QDS modules have the same version now (the previous releases mixed QDS 3.352 and 3.353 modules).
    * Supported the new connector JMX attributes `Role`, `DisplayFilter` and `DisplayChannels`.
    * The new `NEO` and `neo` order sources are available.
* The C API documentation (`c-api-docs-html.zip`) is published with every release to the Maven repositories and to the GitHub release.
* Publishing releases to the public Maven repository https://repo.devexperts.com/repository/mdd-maven/ is prepared but temporarily disabled.
* JFrog credentials and references removed from TeamCity settings and scripts.
* Samples: fixed the crash of the `DxfgClient` `HistoryEndpointCase` on a server error.

## v3.2.999

## v3.2.99

## v3.2.13

## v3.2.12

## v3.2.11

## v3.2.10

* **\[MDAPI-415]\[GRAAL]** Fixed Graal SDK build and deployment.

## v3.2.0

* **\[MDAPI-315]\[GRAAL]** Added `dxfg_CList_IndexedEventSource_release` function.
* Improved the reflection and serialization.

## v3.1.0

* **\[MDAPI-71]\[GRAAL]** Added new alternatives to the `getAggregationPeriod` and `setAggregationPeriod` methods for subscription.
  * Added `int32_t dxfg_DXFeedSubscription_getAggregationPeriodMillis(graal_isolatethread_t *thread, dxfg_subscription_t *sub, DXFG_OUT int64_t *aggregationPeriod)` function.
  * Added `int32_t dxfg_DXFeedSubscription_setAggregationPeriodMillis(graal_isolatethread_t *thread, dxfg_subscription_t *sub, int64_t aggregationPeriod)` function.

## v3.0.0

* **\[MDAPI-243]\[GRAAL]** Added `NuamOrder`, `NuamTimeAndSale`, `NuamTrade`, and `OrderImbalance` events.
  * Added all necessary structs, mappers, wrappers.
  * Impoved the `DxfgClient` tool.
  * Added reflection info for the `NuamOrder`, `NuamTimeAndSale`, `NuamTrade`, and `OrderImbalance` events.
  * Added `dxfg_IndexedEventSource_new2(graal_isolatethread_t *thread, int32_t sourceId, DXFG_OUT dxfg_indexed_event_source_t** source)` function.
* **\[MDAPI-296]\[GRAAL]** TimeAndSale, Trade and TradeETH events extended with new field tradeId.
* Migrated to QDS 3.347 and MDD 525
* **\[MDAPI-298]** dxFeed Graal Native SDK + ORCS API.
  * Added `dxfg_orcs.h` header
  * Added `PriceLevelServiceHolder` class.
  * Added all mappers, wrappers, headers, and handlers for ORCS API.
* **\[MDAPI-282]\[GRAAL]** Fixed build with new CMake.
* **\[MDAPI-244]\[GRAAL]** Added IndexedEventTxModel.
  * `DxfgExecutor` renamed to `DxfgExecutorHandle`. Added `DxfgExecutorHandlePointer`.
  * `DxfgTimePeriod` renamed to `DxfgTimePeriodHandle`. Added `DxfgTimePeriodHandlePointer`.
  * Added `dxfg_subscription_controller.h` header.
  * Added `DxfgSubscriptionControllerHandle` (`dxfg_subscription_controller_t` struct), `DxfgSubscriptionControllerHandlePointer`, mapper and native wrappers.
  * Added functions to `SubscriptionControllerNative` (`dxfg_subscription_controller.h`):
    * `dxfg_SubscriptionController_*`.
  * Added functions to `SubscriptionNative` (`dxfg_subscription.h`):
    * `dxfg_DXFeedSubscription_getSubscriptionController`
  * Added `dxfg_indexed_event_tx_model.h` header.
  * Added `DxfgIndexedEventTxModelHandle` (`dxfg_indexed_event_tx_model_t` struct), `DxfgIndexedEventTxModelHandlePointer`, mapper and native wrappers.
  * Added `DxfgIndexedEventTxModelListenerHandle` (`dxfg_indexed_event_tx_model_listener_t` struct), `DxfgIndexedEventTxModelListenerHandlePointer`, mapper and native wrappers.
  * Added `DxfgIndexedEventTxModelBuilderHandle` (`dxfg_indexed_event_tx_model_builder_t` struct), `DxfgIndexedEventTxModelBuilderHandlePointer`, mapper and native wrappers.
  * Added `DxfgIndexedEventTxModelListenerEventsReceivedFunctionPointer` (`dxfg_IndexedEventTxModel_Listener_eventsReceived_f` define).
  * Added functions to `IndexedEventTxModelNative` (`dxfg_indexed_event_tx_model.h`):
    *  `dxfg_IndexedEventTxModel_*`
    *  `dxfg_IndexedEventTxModel_Listener_new`
    *  `dxfg_IndexedEventTxModel_Builder_*`
  * Added `DxfgClient`'s cases:
      * `IndexedEventTxModelCase`.

## v2.6.0

* **\[MDAPI-260]\[GRAAL]** Improved the export of `HistoryEndpoint.Builder` methods:
    * Removed an unnecessary `newBuilder` parameter from exported functions `dxfg_HistoryEndpoint_Builder_withCompression` and `dxfg_HistoryEndpoint_Builder_withFormat`.
    * Removed all error messages "The `newBuilder` pointer is null"
* Migrated to QDS 3.342 and MDD 510

## v2.5.0

* **\[MDAPI-242]\[GRAAL]** Migrated to QDS 3.340.
    * Migrated to QDS 3.340 and MDD 507
    * Added `DxfgTextConfiguration` interface and `dxfg_text_configuration_t` struct.
    * Added `DXFG_EVENT_TEXT_CONFIGURATION` to `DxfgEventClazz` enum and `DXFG_EVENT_TEXT_CONFIGURATION`
      to `dxfg_event_clazz_t` C-enum.
    * `com.dxfeed.event.misc.TextConfiguration` info added to the `reflect-config.json`.
    * The mappers are moved according to the packages in QD.
    * Added `getEventClazz` method to the `EventMapper` interface. Added implementation to all inheritors.
* **\[MDAPI-241]\[GRAAL]** Implemented HistoryEndpoint.
    * Added `HistoryEndpoint`.
    * Added `DxfgHistoryEndpointHandle` interface (`dxfg_history_endpoint_t` struct), mappers, etc.
    * Added `DxfgHistoryEndpointBuilderHandle` (`dxfg_history_endpoint_builder_t`), mappers, etc.
    * Added `DxfgHistoryEnpointCompression` enum (`dxfg_history_endpoint_compression_t`).
    * Added `DxfgHistoryEnpointFormat` enum (`dxfg_history_endpoint_compression_t`).
    * Added `dxfg_candlewebservice.h` header.
    * Added functions:
        * `dxfg_HistoryEndpoint_newBuilder`.
        * `dxfg_HistoryEndpoint_getTimeSeries`.
        * `dxfg_HistoryEndpoint_Builder_withAddress`.
        * `dxfg_HistoryEndpoint_Builder_withUserName`.
        * `dxfg_HistoryEndpoint_Builder_withPassword`.
        * `dxfg_HistoryEndpoint_Builder_withAuthToken`.
        * `dxfg_HistoryEndpoint_Builder_withCompression`.
        * `dxfg_HistoryEndpoint_Builder_withFormat`.
        * `dxfg_HistoryEndpoint_Builder_build`.
* **\[MDAPI-233]\[GRAAL]** Fixed an issue with setting the buffer size for the collector.
* **\[MDAPI-237]\[GRAAL]** The deprecated cached mappers and unused StringMapperCacheStore were removed.

## v2.4.0

* **\[MDAPI-230]\[GRAAL]** Improved InstrumentProfileCustomFields.
    * Added `dxfg_InstrumentProfileCustomFields_getNonEmptyNames` function.
    * Deprecated the `dxfg_InstrumentProfileCustomFields_addNonEmptyFieldNames` function.

## v2.3.0

* **\[MDAPI-223]\[GRAAL]** Improved InstrumentProfile
    * Migrated to QDS 3.339 and MDD 504.
    * Added structs:
        * `dxfg_instrument_profile2_t` struct.
        * `dxfg_instrument_profile_custom_fields_t` handle struct.
        * `dxfg_instrument_profile2_list_t` struct.
        * `dxfg_java_object_t` struct.
    * Added functions:
        * `dxfg_free_strings`.
        * `dxfg_Object_new`.
        * `dxfg_InstrumentProfileField_formatNumber`.
        * `dxfg_InstrumentProfileField_parseNumber`.
        * `dxfg_InstrumentProfileField_formatDate`.
        * `dxfg_InstrumentProfileField_parseDate`.
        * `dxfg_InstrumentProfileCustomFields_new`.
        * `dxfg_InstrumentProfileCustomFields_new2`.
        * `dxfg_InstrumentProfileCustomFields_new3`.
        * `dxfg_InstrumentProfileCustomFields_new4`.
        * `dxfg_InstrumentProfileCustomFields_getField`.
        * `dxfg_InstrumentProfileCustomFields_setField`.
        * `dxfg_InstrumentProfileCustomFields_getNumericField`.
        * `dxfg_InstrumentProfileCustomFields_setNumericField`.
        * `dxfg_InstrumentProfileCustomFields_getDateField`.
        * `dxfg_InstrumentProfileCustomFields_setDateField`.
        * `dxfg_InstrumentProfileCustomFields_addNonEmptyFieldNames`.
        * `dxfg_InstrumentProfileCollector_updateInstrumentProfile2`.
        * `dxfg_InstrumentProfileCollector_updateInstrumentProfile2_cached`.
        * `dxfg_InstrumentProfileCollector_updateInstrumentProfiles2`.
        * `dxfg_InstrumentProfileCollector_updateInstrumentProfiles2_cached`.
        * `dxfg_InstrumentProfileCollector_updateInstrumentProfiles3`.
        * `dxfg_InstrumentProfileCollector_updateInstrumentProfiles3_cached`.
        * `dxfg_Iterable_InstrumentProfile_next2`.
        * `dxfg_Iterable_InstrumentProfile_next2_cached`.
        * `dxfg_InstrumentProfileReader_readFromFile4`.
        * `dxfg_InstrumentProfileReader_readFromFile4_cached`.
        * `dxfg_InstrumentProfileReader_readFromFile5`.
        * `dxfg_InstrumentProfileReader_readFromFile5_cached`.
        * `dxfg_InstrumentProfileReader_readFromFile6`.
        * `dxfg_InstrumentProfileReader_readFromFile6_cached`.
        * `dxfg_InstrumentProfileReader_readFromFile7`.
        * `dxfg_InstrumentProfileReader_readFromFile7_cached`.
        * `dxfg_InstrumentProfileReader_readFromFile8`.
        * `dxfg_InstrumentProfileReader_readFromFile8_cached`.
        * `dxfg_InstrumentProfileReader_readFromFile9`.
        * `dxfg_InstrumentProfileReader_readFromFile9_cached`.
        * `dxfg_InstrumentProfileReader_read3`.
        * `dxfg_InstrumentProfileReader_read3_cached`.
        * `dxfg_InstrumentProfileReader_read4`.
        * `dxfg_InstrumentProfileReader_read4_cached`.
        * `dxfg_InstrumentProfileReader_read5`.
        * `dxfg_InstrumentProfileReader_read5_cached`.
        * `dxfg_InstrumentProfileReader_read6`.
        * `dxfg_InstrumentProfileReader_read6_cached`.
        * `dxfg_InstrumentProfileReader_readCompressed2`.
        * `dxfg_InstrumentProfileReader_readCompressed2_cached`.
        * `dxfg_InstrumentProfileReader_readCompressed3`.
        * `dxfg_InstrumentProfileReader_readCompressed3_cached`.
        * `dxfg_instrument_profile_free`.
        * `dxfg_instrument_profile_free_cached`.
        * `dxfg_instrument_profiles_array_free`.
        * `dxfg_instrument_profiles_array_free_cached`.
        * `dxfg_instrument_profile2_list_free`.
        * `dxfg_instrument_profile2_list_free_cached`.
        * `dxfg_Schedule_getInstance4`.
        * `dxfg_Schedule_getInstance4_cached`.
        * `dxfg_Schedule_getInstance5`.
        * `dxfg_Schedule_getInstance5_cached`.
        * `dxfg_Schedule_getTradingVenues2`.
        * `dxfg_Schedule_getTradingVenues2_cached`.
    * Fixed functions:
        * `dxfg_Object_equals`.
        * `dxfg_Object_hashCode`.
        * `dxfg_Comparable_compareTo`.
    * Added `DxfgClient`'s cases:
        * `InstrumentProfileCustomFieldsCase`.
        * `InstrumentProfileFieldCase`.
        * `InstrumentProfileReaderBench` to run ipf loading benchmarks.
    * All of these cached functions use an internal cache for strings when working with tool
      profiles. You should use cached memory release functions if you use cached functions to create
      instrument profiles. This reduces memory usage slightly when you have a large number of profiles.
    * Please see generated docs.
* **\[MDAPI-130]\[GRAAL]** Added MarketMaker event
    * Added `DxfgMarketMaker` interface (`dxfg_market_maker_t` struct), mappers, etc.
    * Added `DXFG_EVENT_MARKET_MAKER` enum value.
    * Improved the `DxfgClient` tool.
    * Added reflection info for the `MarketMaker` event for dxLink.
    * Migrated to QDS 3.338 and MDD 503

## v2.2.0

* **\[MDAPI-222]\[Graal]** Implement TextMessage event
    * Added `DxfgTextMessage` interface (`dxfg_text_message_t` struct), mappers, etc.
    * Added `DXFG_EVENT_TEXT_MESSAGE` enum value.
    * Improved the `DxfgClient` tool.

## v2.1.0

* The TeamCity settings were prepared to support build on linux-aarch64.
* Fixed the `dxfg_DXEndpoint_getEventTypes` function for unknown event types.
* Added `BuildForLinuxAarch64` build step to allow to check project build on `linux-aarch64`.
* Added `BuildAndPushDockerImageForLinuxAarch64` build step to allow to create `linux-aarch64` docker images.
* Added an ability to intercept logged data, configure the logging level, and set it on the fly
    * Added `InterceptableLogging` class and `InterceptableLoggingListener` functional interface.
      Use this code to enable it:
  ```c
  dxfg_system_set_property(isolate_thread, "log.className", "com.devexperts.logging.InterceptableLogging")
  ```
    * Added `log.level` system property that allows to set the logging level to console or to
      listener or to log file (default = `ALL`).
  ```c
  // Disable logging
  dxfg_system_set_property(isolate_thread, "log.level", "OFF");
  ```
    * Added `err.level` system property that allows to set the logging level to an err file (
      default = `WARN`).
    * Added `DxfgLoggingLevel` enum (`dxfg_logging_level_t`). See the `dxfg_logging.h` header.
    * Added `dxfg_logging_listener_t` handle of a wrapper class for a listener that allows to
      intercept logged messages.
    * Added `dxfg_logging_listener_function_t` callback type for the logging listener.
    * Added `dxfg_logging_listener_new` function that creates a new listener.
    * Added `dxfg_logging_set_listener` function that sets the logging listener. This function will
      toggle logging. Messages will not be logged to console and files.
    * Added `dxfg_logging_set_log_level` function that sets the logging level for the listener or
      console or log file.
    * Added `dxfg_logging_set_err_level` function that sets the logging level for the err file.

## v2.0.0

* **\[MDAPI-172]\[GRAAL]** Added com.dxfeed.glossary package to SDK
    * Fixed URLs.
    * Optimized antrun plugin's executions.
    * Version updates:
        * QD -> 3.337
        * jackson-databind -> 2.13.4.2
        * Plugins:
            * build-helper-maven-plugin -> 3.5.0
            * exec-maven-plugin -> 3.3.0
            * maven-compiler-plugin -> 3.13.0
            * maven-antrun-plugin -> 3.1.0
            * git-changelog-maven-plugin -> 1.101.0
    * Added a `Glossary` package.
    * Added `dxfg_glossary.h` C-header.
    * The `maper` package renamed to `mappers`
    * Added `DxfgRoundingMode` (`math.RoundingMode`) enum. Added `dxfg_rounding_mode_t` enum to `dxfg_javac.h`
    * Added `dxfg_additional_underlyings_t` (`DxfgAdditionalUnderlyingsHandle`, `AdditionalUnderlyings`) struct.
    * Added `dxfg_cfi_t` (`DxfgCFI`, `CFI`) struct.
    * Added `dxfg_cfi_attribute_t` (`DxfgCFIAttributeHandle`, `CFI.Attribute`) struct.
    * Added `dxfg_cfi_value_t` (`DxfgCFIValueHandle`, `CFI.Value`) struct.
    * Added `dxfg_price_increments_t` (`DxfgPriceIncrementsHandle`, `PriceIncrements`) struct.
    * Added `dxfg_common.h` header. All headers now have Doxygen file briefs.
    * Added `DxfgAdditionalUnderlyingsHandlePointer` (`dxfg_additional_underlyings_t**`)
    * Added `AdditionalUnderlyingsMapper`.
    * Added `dxfg_AdditionalUnderlyings_*` functions with correct Doxygen documentation and standard way of declaring parameters and result. See: `dxfg_glossary.h`
    * Fixed `DxfgClient` build on Windows.
    * Added `DxfgOut` annotation for output parameters.
    * Added `DxfgStringToDoubleMapEntryPointer` (`dxfg_string_to_double_map_entry_t`) and `DxfgStringToDoubleMapEntryPointerPointer` interfaces.
    * Added `dxfg_CFI_*` functions.
    * Added `dxfg_CFI_Value_*` functions.
    * Added `dxfg_CFI_Attribute_*` functions.
    * Added `dxfg_PriceIncrements_*` functions.
    * Added `dxfg_JavaObjectHandler_clone` function.
    * Added `dxfg_JavaObjectHandler_array_free` function.
    * Added `dxfg_free` function.
    * Added `CInt16Pointer`, `CInt32Pointer`, `CDoublePointerPointer` interfaces.
    * Added `CommonNative` class.
    * Added `dxfg_free_string_to_double_map_entries` function to `dxfg_common.h`.


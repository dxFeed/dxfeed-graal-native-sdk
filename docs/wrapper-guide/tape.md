# QTP writer {#wrapper_tape}

The QTP writer (@ref V4_Qtp, `dxfg_v4_qtp_writer.h`) writes QD records from data the application already has, without an
isolate and without the QD pipeline: into QD tapes of any format, with the same bytes that QD writes for the same
records, and to QD peers over the network (@ref wrapper_tape_network). It replaces the tape writer of `dxfg_v4_tape.h`,
whose functions are deprecated (@ref wrapper_tape_migration). It is experimental (@ref experimental). The revision check
of @ref wrapper_versioning needs an isolate: a wrapper that creates one binds the writer under that check, as any
experimental function; a wrapper that only writes tapes either creates an isolate once for the check or binds the writer
only to the SDK version it was built and tested with. This page says how a wrapper binds the writer; the reference of
each function is in the group.

## Binding {#wrapper_tape_binding}

- The writer is C++ code of the library. Its functions take no `graal_isolatethread_t`, enter no isolate and run no
  Java code, so they need no attached thread (@ref wrapper_threads does not apply to them) and can be called before
  the isolate is created.
- dxfg_v4_qtp_is_available() tells whether the library has the writer, without an isolate. With an isolate,
  dxfg_v4_system_is_feature_supported() with #DXFG_V4_FEATURE_TAPE_WRITER tells the same. Every build has the writer,
  the iOS ones included: their archives carry it as `libdxfg_v4_tape.a` next to the image object (`link-flags.txt` and
  the XCFramework include it), and there a network part fails to open.
- Every function returns #DXFG_EXECUTE_SUCCESSFULLY (0), #DXFG_EXECUTE_FAIL (-1), or a documented positive code
  (#DXFG_V4_QTP_RECORD_DISCARDED from dxfg_v4_qtp_writer_close()). The writer keeps the code and the message of its
  last error: dxfg_v4_qtp_writer_get_error() copies them into the wrapper's buffer, which a wrapper turns into its
  own exception or error value (@ref wrapper_outcomes). dxfg_v4_qtp_writer_open() has no writer yet, so it takes a
  buffer for its message.
- The scheme functions (dxfg_v4_qtp_get_record_count(), dxfg_v4_qtp_get_field_name() and the others) can be called
  from any thread, and the strings they return stay valid while the library is loaded: a wrapper may keep them.

## Which way of writing {#wrapper_tape_ways}

A record is written either by a call per record and per field (dxfg_v4_qtp_writer_begin_record(), the setters,
dxfg_v4_qtp_writer_end_record()) or in a batch: dxfg_v4_qtp_writer_write_batch() takes an array of
#dxfg_v4_qtp_record_t filled in the memory of the caller. A call of the writer costs a few nanoseconds; one thread
writes about 12 million records per second into a binary tape with the file write on Linux and Windows x64 (the
option records of the `TapeBench` app of the SDK). So the cost of crossing into C decides the way:

| Language | Way | Why |
|----------|-----|-----|
| C, C++, Rust, Swift | Per record | A call into C costs as much as a call of the language |
| .NET | Per record | A P/Invoke with blittable arguments (`LibraryImport`, no marshalling) costs nanoseconds, far less than cgo or `ctypes` |
| Go (cgo), Node.js, Python | Batch | A call into C costs tens of nanoseconds or more, as much as the writer's work for a record or more |

The two ways make the same bytes: a batch call is the same as the calls of each of its records followed by
dxfg_v4_qtp_writer_end_batch(), and the two can be mixed on a writer. A wrapper may offer both, with the way of its
language as the default.

## Records and fields {#wrapper_tape_fields}

- Find a record by name with dxfg_v4_qtp_find_record() once; its number does not depend on the writer of the default
  scheme (a writer of another scheme numbers its records itself, see below).
- The numbers of the fields depend on the writer: with `time=field` the fields `EventTime` and `EventSequence` come
  first. Look them up after dxfg_v4_qtp_writer_open(), with dxfg_v4_qtp_writer_find_fields() for all the fields of a
  record in one call, and keep them with the writer. A batch record gives its values in this order, from field 0.
- A field that is not set is 0, or the null string. A decimal field (`WIDE_DECIMAL`, such as `BidPrice`) takes either
  the raw value of QD's `WideDecimal` (dxfg_v4_qtp_writer_set_wide_decimal()) or a double, which
  dxfg_v4_qtp_writer_set_double() rounds as QD rounds it. A slot of a batch record (#dxfg_v4_qtp_value_t) takes the
  raw value only.
- The writer does not convert between types: each setter takes the serial types its reference lists, and another type
  fails the record. dxfg_v4_qtp_writer_get_field_serial_type() tells the type of each field as the writer writes it,
  numbered as the writer numbers it; dxfg_v4_qtp_get_field_serial_type() tells the type of the default scheme, numbered
  as the scheme numbers it, without `EventTime` and `EventSequence`: with `time=field` the field i of the scheme is the
  field i + 2 of the writer.
- The option `dxscheme.bat=millis` of the address writes the times `BidTime` and `AskTime` of `Quote`, of its regional
  records (`Quote&A` to `Quote&Z`) and of `MarketMaker` in milliseconds (`TIME_MILLIS`, set as a long), as QD writes
  them with the property `dxscheme.bat=millis`; `seconds` (`TIME_SECONDS`) is the default. A wrapper that offers the
  option takes the types from dxfg_v4_qtp_writer_get_field_serial_type(), not from the default scheme. The numbers of
  the records and the fields are the same with either value.
- Another scheme (the `dxscheme.` properties of an endpoint such as `dxscheme.price=int`, or a scheme of QD that is not
  a dxFeed one) is built at run time: dxfg_v4_qtp_scheme_new(), then for each record dxfg_v4_qtp_scheme_add_record()
  with its name, its id and whether it has time (`DataRecord.getName()`, `getId()` and `hasTime()` of QD) and
  dxfg_v4_qtp_scheme_add_field() for each field, with its name and the id of its serial type: every int field as
  `DataRecord.getIntField()` lists it, the `VOID` ones too (the second half of a 64-bit field, a missing time field),
  then the object fields. A scheme may hold a part of the records of QD's scheme, with their ids. The scheme checks
  what QD checks and rejects the serial types that the writer does not write; its error buffer tells why.
  dxfg_v4_qtp_writer_open_with_scheme() opens a writer with a copy of the scheme, so the scheme can be released or
  used again at once. The records of such a writer are numbered in the order they were added: look them up with
  dxfg_v4_qtp_writer_find_record(), dxfg_v4_qtp_writer_get_record_count() and the other functions of the writer, not
  with dxfg_v4_qtp_find_record() of the default scheme. Its address takes no `dxscheme.` option, since the scheme has
  them already. As in QD, a `DECIMAL` field `Shares` of a record `Profile` (`dxscheme.wide=false`) goes into a
  binary tape and a network part divided by 1000, and into a text tape as it is. `Qds record` builds such a scheme
  from the scheme of its endpoint, so it records with the `dxscheme.` properties of the endpoint.
- The option `saveAs` names a message type of QD, in any case, as QD's `saveAs` does: `raw_data` (the default),
  `ticker_data`, `stream_data` or `history_data` write the records as data messages of that type; another type (such
  as `history_add_subscription` or `heartbeat`) only goes into the header of the tape, and the records stay
  `RAW_DATA`, as QD writes the `RAW_DATA` it receives. A reader of QD gives `RAW_DATA` to every contract, but
  `ticker_data`, `stream_data` or `history_data` only to the subscription of that contract: a stream feed (such as
  `DXEndpoint` with the role `STREAM_FEED` and a wildcard subscription) reads nothing from a `ticker_data` tape unless
  the address reads it as another type, `file:tape.qds[readAs=stream_data]`.
- The records `Message` (its field `Message`) and `Configuration` (`Configuration`, after the int `Version`) have a
  field of the serial type `SERIAL_OBJECT`: a Java object, which the writer takes as the bytes of its serialization,
  `Marshalled.getBytes()` of QD for an object marshalled by `Marshaller.SERIALIZATION`
  (dxfg_v4_qtp_writer_set_bytes(), or a batch slot with the pointer and the size). The writer does not read the
  bytes; a reader of QD deserializes them when it gets the object. NULL with the size 0 is the null object, the value
  of the field when it is not set. Only a binary tape writes these records.

## Compressed tapes {#wrapper_tape_compressed}

- A file name that ends in `.gz` or `.zip`, in any case, compresses the tape, as QD compresses it; the option
  `compression` (`none`, `gzip` or `zip`, optionally with `[level=N]` of 0 to 9) wins over the name, e.g.
  `quotes.qds[compression=zip[level=1]]`. A zip file has one entry, named after the file without `.zip` (in lower
  case only, as QD names it).
- The file thread compresses the bytes and flushes them to the file within about a second, as QD does, so a reader
  that follows the file sees the data with that delay. dxfg_v4_qtp_writer_close() ends the file (the gzip trailer, or
  the central directory of the zip file); a file that is not closed is cut short, and readers that check the end of
  the file reject it. Writing the end may fail (a full disk), so the close returns that error too.
- The data of a compressed tape is the data that QD writes, and so are the fields of its gzip or zip file; the deflate
  stream depends on when its flushes come, so its bytes may differ from those of QD.

## Csv and blob tapes {#wrapper_tape_csv_blob}

- `format=csv` writes the tokens of the text format separated by commas, as QD writes it: a token with a comma, a
  space or nothing is quoted, the description lines start with `#=`, and the tape has no header, footer, heartbeats or
  line of the data message type. It is a text tape for all the rest: `time=field` by default, its times in the local
  time zone, and no records `Message` and `Configuration`. A reader of QD takes it with the option `format=csv` of the
  `file:` address only.
- `format=blob:<record>:<symbol>` (e.g. `quotes.qds[format=blob:Quote:IBM]`) writes the fields of the records of that
  record and symbol only, in the binary form, as QD writes it: no header, footer, descriptions or heartbeats, and of
  each record neither its event flags, its symbol nor its time. `time=none` is the default; `long` and `text` still
  write a time file, and the tape may be compressed. A blob tape cannot be split: QD fails a split blob tape at its
  first record, and dxfg_v4_qtp_writer_open() rejects it. A reader of QD takes it with the same option of the
  `file:` address.
- The writer skips the records of the other records and symbols of a blob tape; QD fails the batch instead. A blob tape
  takes `saveAs=raw_data` or `history_data` only. A blob tape of `Profile` writes the field `Shares` as it is, while a
  binary tape and a network part divide it by 1000, so it cannot share a writer with them.
- The name of the format is in any case, as QD takes it (`CSV`, `Blob:Quote:IBM`); the record and the symbol are as
  written.

## The time file {#wrapper_tape_time_file}

- With `time=long` or `time=text` the tape has no times inside; the writer writes them to a time file next to it, as
  QD does: a line `<time>:<position>` for each new time, the time in milliseconds (`long`) or in the text format of
  QD in the local time zone (`text`), and the position of the first byte of the data of that time in the uncompressed
  tape. The lines end as on the platform (CR LF on Windows), as QD writes them.
- The time file is named after the tape, `.time` in place of its extension and before the extension of its compression:
  `quotes.qds` → `quotes.time`, `quotes.qds.gz` → `quotes.time.gz`. It is compressed as the tape, and a zip time file
  has one entry named after it without `.zip`. A tape whose own extension is `.time` is an error with these options.
- The time file is created by dxfg_v4_qtp_writer_open() with the tape, written by the file thread after the data of the
  tape, and closed by dxfg_v4_qtp_writer_close(); an error of either file fails the writer.

## Split tapes {#wrapper_tape_split}

- The option `split` (a time period of QD: `1h`, `15m`, `30s`, `1.5s`, `1d`, `P1DT12H`, or `inf`) writes a file for each
  period of the times of the records, as QD does. The file name has one timestamp marker `~`, which each file has
  replaced by its time in the local time zone: `quotes-~.qds[split=1h]` → `quotes-20261130-083000-0330.qds`. A `~`
  without `split` is an error, as in QD.
- The first file is created with the first record and named by its time; the next one starts with the first record at
  or after the next multiple of the period from the epoch and is named by that multiple. Each file is a whole tape: the
  header, the descriptions of its records and the time again (`time=message`), the footer. With `time=long` or
  `time=text` each file has its own time file. So dxfg_v4_qtp_writer_open() creates no file for a split tape, and a
  file that cannot be created or moved later fails the writer with a sticky #DXFG_V4_QTP_ERROR_IO; the close still
  ends the files it has.
- The writer closes a file that has been open for twice the period while no batch is in progress (after
  dxfg_v4_qtp_writer_end_batch() and before the next record), as QD closes an idle file, so a reader sees a whole file
  without waiting for the next record; the next record starts a new file named by its time. A writer whose batches
  are never ended keeps its file open until a period ends.
- `tmpDir` keeps the open files in a directory of their own (created if missing); each file moves to its place when it
  closes, so a reader of the directory of the tape sees whole files only. It works for a tape that is not split too.
- `storageTime` and `storageSize` (with `split` only) delete the oldest files of the tape whenever a file closes and at
  the close of the writer, as QD does: the newest files within the time before now or within the size are kept, and
  the newest one always. A file that cannot be deleted stays.

## The batch call {#wrapper_tape_batch}

- Zero each #dxfg_v4_qtp_record_t and set `struct_size` to its size (56 bytes on the 64-bit platforms): the reserved
  members must be 0. `struct_size` is the stride of the array, the same in every record of a call.
- A value is a number when its `string` pointer is NULL. An empty string needs a non-NULL pointer: NULL with the
  length 0 is the null string of QD. Languages whose empty buffers may have no address (a Go slice of length 0, an
  empty .NET span) need a pointer to a static byte for the empty string.
- The records, the symbols, the value arrays and the strings are read during the call only; the writer copies what it
  keeps. Each must stay in place until the call returns:
  - Go: the records hold pointers, and cgo forbids passing Go memory that holds unpinned Go pointers. Pin the buffers
    with `runtime.Pinner` (Go 1.21 and later) for the call, or build the records in C memory.
  - Python (`ctypes`): keep the `bytes` objects of the symbols and strings referenced until the call returns.
  - Node.js: build the records in the native code of the addon, which owns the memory.
- The call gives a code for each record (`errors`) and the number of failed records. A failed record is not written and
  the next ones are. Check the result of the call too: an error of the file thread may come only when the batch is
  ended, after codes that all say the records were written.

## Threads and lifetime {#wrapper_tape_lifetime}

- One thread at a time uses a writer; different writers are independent. A wrapper whose writer object can be shared
  locks around a whole record (from dxfg_v4_qtp_writer_begin_record() to dxfg_v4_qtp_writer_end_record()) or around
  a batch call, not around each call: the calls of two records must not interleave.
- A call may wait: each tape is written on a thread of its own through two buffers, and a call waits when both are full.
  That thread also formats a text tape. A network part never makes a call wait. A host with an event loop writes from a
  thread of its own, not from the loop.
- dxfg_v4_qtp_writer_close() writes the rest and the end of each tape, gives the network parts up to a second in all to
  send what they hold, and returns the last error of a file thread; call it explicitly and report its result.
  dxfg_v4_qtp_writer_release() frees the writer and closes it first when it is open, losing the error of that close, so
  a finalizer that releases a writer the application forgot to close loses that error too. The handle is invalid after
  the release.
- An error of the file thread is sticky: every later call returns it. It is an error of the file
  (#DXFG_V4_QTP_ERROR_IO) or, for a text tape, no memory to format it (#DXFG_V4_QTP_ERROR_OUT_OF_MEMORY). An error of
  an argument or of the order of the calls is not sticky: inside a record it makes that record fail at its end, and
  the writer goes on.
- Close every writer before the library is unloaded.

## Network parts {#wrapper_tape_network}

- A part `host:port` connects to a peer, and a part `:port` listens for one. Several parts, each in parentheses, make
  one writer, which encodes each record once and gives it to every part: `(tape:quotes.qds)(hub.example.com:7400)`.
  dxfg_v4_qtp_writer_open() lists the options of a network part and tells how a QD hub or a dxFeed endpoint takes the
  records.
- A network part never makes a call wait and never fails one, so the result of a call says nothing about the network.
  What a part cannot send it drops and counts: the records written while it has no peer, those that do not fit its
  buffer, and those of the symbols its peer has not subscribed to (a new subscription gets no snapshot).
- A peer that reads slower than the writer writes puts a network part under pressure once its buffer is full. Until
  the peer catches up, the part keeps only the latest record of each symbol of the records without a time whose events
  are published to the ticker contract (`Quote`, `Trade`, `Summary`, `Profile` and the like), and drops the other
  records that do not fit. The peer gets the older records of a symbol before its kept one, and the latest record of
  each such symbol in the end. The status counts the replaced records in `conflated` and the symbols kept in
  `conflation_table_size`.
- A wrapper exposes the state of the parts for the application to poll: dxfg_v4_qtp_writer_get_part_count(),
  dxfg_v4_qtp_writer_get_part_status() (the kind, the state, the port and the counters of a part, in a
  #dxfg_v4_qtp_part_status_t) and dxfg_v4_qtp_writer_get_part_error() (the last network error of a part, such as a
  refused connection). They may be called from any thread until the writer is released, while another thread writes.
  They do not touch the error of the writer. The status has no `struct_size`: the group is experimental, and a later
  version may add members, so a wrapper binds the layout of the SDK version it is built with.
- `:0` listens on a free port, which the `port` of the status tells after the open.
- A text tape may be one of the parts, next to binary tapes and network parts:
  `(tape:quotes.txt[format=text,time=none])(:7400)`. Each text tape and each other part gets what it would get alone.
  The writer then encodes each record twice, as text for the text tapes and in the binary form for the others, so it
  writes slower than a writer without a text tape. A text tape writes `time=field` by default, and the tapes of a
  writer agree on `time=field`, so next to a binary tape give `time` to the text tape. A writer with a text tape fails
  the records `Message` and `Configuration` for all its parts.
- A port that cannot be listened on fails the open before any tape creates its file; a host is looked up later, by
  the part. A tape is the part that can fail the writer: one that cannot be created fails the open, and a later error of
  any tape fails the writer with a sticky error, as for a writer of one tape.
- Each network part runs two or three threads of its own, which dxfg_v4_qtp_writer_close() stops. The close gives the
  parts up to a second in all, not a second each, to send what they hold; dxfg_v4_qtp_writer_release() of a writer
  that is still open does the same.

## Moving from the tape functions {#wrapper_tape_migration}

- Each function of `dxfg_v4_tape.h` has a twin with the same arguments: `dxfg_v4_tape_writer_` becomes
  `dxfg_v4_qtp_writer_`, the other `dxfg_v4_tape_` functions become `dxfg_v4_qtp_`, the types `dxfg_v4_tape_` become
  `dxfg_v4_qtp_` with the same layout, and the codes `DXFG_V4_TAPE_` become `DXFG_V4_QTP_` with the same values.
- The tape functions are deprecated since 3.21.0 and will be removed in a later version; a C or C++ compiler warns
  about each call (`DXFG_DEPRECATED`). They call the same writer, so a tape written by either group has the same
  bytes. Only the QTP group has the parts and their state.
- The handles of the two groups are different types: a wrapper moves all its calls of a writer at once.

## Not supported {#wrapper_tape_unsupported}

- The records `Message` and `Configuration` in a text tape: their `SERIAL_OBJECT` fields are serialized Java objects,
  which QD writes there as the text of the object; dxfg_v4_qtp_writer_begin_record() of a writer with a text tape
  rejects them, also for its other parts.
- The `dxscheme.` properties of QD other than `dxscheme.bat` (`dxscheme.price`, `dxscheme.size`, `dxscheme.wide`,
  `dxscheme.fob` and the others) as options of the address: dxfg_v4_qtp_writer_open() rejects them. A scheme with them
  is built at run time (@ref wrapper_tape_fields); the library has no function that builds such a scheme from the
  properties, which only QD can apply.
- Reading tapes: a tape is read and published with an endpoint, as any QD tape.
- A tape writer that does not wait when its buffers are full.
- On a network part: a snapshot of the last values when a peer subscribes, several peers on one listening part, the
  login or authorization of QD, TLS, and the text format or compression on the wire. Network parts on iOS.

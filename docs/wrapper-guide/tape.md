# Tape writer {#wrapper_tape}

The tape writer (@ref V4_Tape, `dxfg_v4_tape.h`) writes QD tapes, binary or text, from data the application already
has: the same bytes that QD writes for the same records, without an isolate and without the QD pipeline. It is
experimental (@ref experimental). The revision check of @ref wrapper_versioning needs an isolate: a wrapper that
creates one binds the writer under that check, as any experimental function; a wrapper that only writes tapes either
creates an isolate once for the check or binds the writer only to the SDK version it was built and tested with. This
page says how a wrapper binds the writer; the reference of each function is in the group.

## Binding {#wrapper_tape_binding}

- The writer is C++ code of the library. Its functions take no `graal_isolatethread_t`, enter no isolate and run no
  Java code, so they need no attached thread (@ref wrapper_threads does not apply to them) and can be called before
  the isolate is created.
- dxfg_v4_tape_is_available() tells whether the library has the writer, without an isolate. With an isolate,
  dxfg_v4_system_is_feature_supported() with #DXFG_V4_FEATURE_TAPE_WRITER tells the same. The iOS builds of the library
  have no writer: none of its functions, dxfg_v4_tape_is_available() included, and no feature. A wrapper reports the
  writer as not available there instead of binding its functions.
- Every function returns #DXFG_EXECUTE_SUCCESSFULLY (0), #DXFG_EXECUTE_FAIL (-1), or a documented positive code
  (#DXFG_V4_TAPE_RECORD_DISCARDED from dxfg_v4_tape_writer_close()). The writer keeps the code and the message of its
  last error: dxfg_v4_tape_writer_get_error() copies them into the wrapper's buffer, which a wrapper turns into its
  own exception or error value (@ref wrapper_outcomes). dxfg_v4_tape_writer_open() has no writer yet, so it takes a
  buffer for its message.
- The scheme functions (dxfg_v4_tape_get_record_count(), dxfg_v4_tape_get_field_name() and the others) can be called
  from any thread, and the strings they return stay valid while the library is loaded: a wrapper may keep them.

## Which way of writing {#wrapper_tape_ways}

A record is written either by a call per record and per field (dxfg_v4_tape_writer_begin_record(), the setters,
dxfg_v4_tape_writer_end_record()) or in a batch: dxfg_v4_tape_writer_write_batch() takes an array of
#dxfg_v4_tape_record_t filled in the memory of the caller. A call of the writer costs a few nanoseconds; one thread
writes about 12 million records per second into a binary tape with the file write on Linux and Windows x64 (the
OPRA-like records of the `TapeBench` app of the SDK). So the cost of crossing into C decides the way:

| Language | Way | Why |
|----------|-----|-----|
| C, C++, Rust, Swift | Per record | A call into C costs as much as a call of the language |
| .NET | Per record | A P/Invoke with blittable arguments (`LibraryImport`, no marshalling) costs nanoseconds, far less than cgo or `ctypes` |
| Go (cgo), Node.js, Python | Batch | A call into C costs tens of nanoseconds or more, as much as the writer's work for a record or more |

The two ways make the same bytes: a batch call is the same as the calls of each of its records followed by
dxfg_v4_tape_writer_end_batch(), and the two can be mixed on a writer. A wrapper may offer both, with the way of its
language as the default.

## Records and fields {#wrapper_tape_fields}

- Find a record by name with dxfg_v4_tape_find_record() once; its number does not depend on the writer.
- The numbers of the fields depend on the writer: with `time=field` the fields `EventTime` and `EventSequence` come
  first. Look them up after dxfg_v4_tape_writer_open(), with dxfg_v4_tape_writer_find_fields() for all the fields of a
  record in one call, and keep them with the writer. A batch record gives its values in this order, from field 0.
- A field that is not set is 0, or the null string. A decimal field (`WIDE_DECIMAL`, such as `BidPrice`) takes either
  the raw value of QD's `WideDecimal` (dxfg_v4_tape_writer_set_wide_decimal()) or a double, which
  dxfg_v4_tape_writer_set_double() rounds as QD rounds it. A slot of a batch record (#dxfg_v4_tape_value_t) takes the
  raw value only.
- The writer does not convert between types: each setter takes the serial types its reference lists, and another type
  fails the record. dxfg_v4_tape_writer_get_field_serial_type() tells the type of each field as the writer writes it,
  numbered as the writer numbers it; dxfg_v4_tape_get_field_serial_type() tells the type of the default scheme, numbered
  as the scheme numbers it, without `EventTime` and `EventSequence`: with `time=field` the field i of the scheme is the
  field i + 2 of the writer.
- The option `dxscheme.bat=millis` of the address writes the times `BidTime` and `AskTime` of `Quote`, of its regional
  records (`Quote&A` to `Quote&Z`) and of `MarketMaker` in milliseconds (`TIME_MILLIS`, set as a long), as QD writes
  them with the property `dxscheme.bat=millis`; `seconds` (`TIME_SECONDS`) is the default. A wrapper that offers the
  option takes the types from dxfg_v4_tape_writer_get_field_serial_type(), not from the default scheme. The numbers of
  the records and the fields are the same with either value.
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
  (dxfg_v4_tape_writer_set_bytes(), or a batch slot with the pointer and the size). The writer does not read the
  bytes; a reader of QD deserializes them when it gets the object. NULL with the size 0 is the null object, the value
  of the field when it is not set. Only a binary tape writes these records.

## Compressed tapes {#wrapper_tape_compressed}

- A file name that ends in `.gz` or `.zip`, in any case, compresses the tape, as QD compresses it; the option
  `compression` (`none`, `gzip` or `zip`, optionally with `[level=N]` of 0 to 9) wins over the name, e.g.
  `quotes.qds[compression=zip[level=1]]`. A zip file has one entry, named after the file without `.zip` (in lower
  case only, as QD names it).
- The file thread compresses the bytes and flushes them to the file within about a second, as QD does, so a reader
  that follows the file sees the data with that delay. dxfg_v4_tape_writer_close() ends the file (the gzip trailer, or
  the central directory of the zip file); a file that is not closed is cut short, and readers that check the end of
  the file reject it. Writing the end may fail (a full disk), so the close returns that error too.
- The data of a compressed tape is the data that QD writes, and so are the fields of its gzip or zip file; the deflate
  stream depends on when its flushes come, so its bytes may differ from those of QD.

## The time file {#wrapper_tape_time_file}

- With `time=long` or `time=text` the tape has no times inside; the writer writes them to a time file next to it, as
  QD does: a line `<time>:<position>` for each new time, the time in milliseconds (`long`) or in the text format of
  QD in the local time zone (`text`), and the position of the first byte of the data of that time in the uncompressed
  tape. The lines end as on the platform (CR LF on Windows), as QD writes them.
- The time file is named after the tape, `.time` in place of its extension and before the extension of its compression:
  `quotes.qds` → `quotes.time`, `quotes.qds.gz` → `quotes.time.gz`. It is compressed as the tape, and a zip time file
  has one entry named after it without `.zip`. A tape whose own extension is `.time` is an error with these options.
- The time file is created by dxfg_v4_tape_writer_open() with the tape, written by the file thread after the data of the
  tape, and closed by dxfg_v4_tape_writer_close(); an error of either file fails the writer.

## Split tapes {#wrapper_tape_split}

- The option `split` (a time period of QD: `1h`, `15m`, `30s`, `1.5s`, `1d`, `P1DT12H`, or `inf`) writes a file for each
  period of the times of the records, as QD does. The file name has one timestamp marker `~`, which each file has
  replaced by its time in the local time zone: `quotes-~.qds[split=1h]` → `quotes-20261130-083000-0330.qds`. A `~`
  without `split` is an error, as in QD.
- The first file is created with the first record and named by its time; the next one starts with the first record at
  or after the next multiple of the period from the epoch and is named by that multiple. Each file is a whole tape: the
  header, the descriptions of its records and the time again (`time=message`), the footer. With `time=long` or
  `time=text` each file has its own time file. So dxfg_v4_tape_writer_open() creates no file for a split tape, and a
  file that cannot be created or moved later fails the writer with a sticky #DXFG_V4_TAPE_ERROR_IO; the close still
  ends the files it has.
- The writer closes a file that has been open for twice the period while no batch is in progress (after
  dxfg_v4_tape_writer_end_batch() and before the next record), as QD closes an idle file, so a reader sees a whole file
  without waiting for the next record; the next record starts a new file named by its time. A writer whose batches
  are never ended keeps its file open until a period ends.
- `tmpDir` keeps the open files in a directory of their own (created if missing); each file moves to its place when it
  closes, so a reader of the directory of the tape sees whole files only. It works for a tape that is not split too.
- `storageTime` and `storageSize` (with `split` only) delete the oldest files of the tape whenever a file closes and at
  the close of the writer, as QD does: the newest files within the time before now or within the size are kept, and
  the newest one always. A file that cannot be deleted stays.

## The batch call {#wrapper_tape_batch}

- Zero each #dxfg_v4_tape_record_t and set `struct_size` to its size (56 bytes on the 64-bit platforms): the reserved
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
  locks around a whole record (from dxfg_v4_tape_writer_begin_record() to dxfg_v4_tape_writer_end_record()) or around
  a batch call, not around each call: the calls of two records must not interleave.
- A call may wait: the writer writes the file on a thread of its own through two buffers, and a call waits when both
  are full. That thread also formats a text tape. A host with an event loop writes from a thread of its own, not from
  the loop.
- dxfg_v4_tape_writer_close() writes the rest and the end of the tape and returns the last error of the file thread;
  call it explicitly and report its result. dxfg_v4_tape_writer_release() frees the writer and closes it first when
  it is open, losing the error of that close, so a finalizer that releases a writer the application forgot to close
  loses that error too. The handle is invalid after the release.
- An error of the file thread is sticky: every later call returns it. It is an error of the file
  (#DXFG_V4_TAPE_ERROR_IO) or, for a text tape, no memory to format it (#DXFG_V4_TAPE_ERROR_OUT_OF_MEMORY). An error of
  an argument or of the order of the calls is not sticky: inside a record it makes that record fail at its end, and
  the writer goes on.
- Close every writer before the library is unloaded.

## Not supported {#wrapper_tape_unsupported}

- The records `Message` and `Configuration` in a text tape: their `SERIAL_OBJECT` fields are serialized Java objects,
  which QD writes there as the text of the object; dxfg_v4_tape_writer_begin_record() of a text tape rejects them.
- A scheme other than the default dxFeed scheme of the QD version of the library (dxfg_v4_tape_get_qd_version()), and
  the `dxscheme.` properties of QD other than `dxscheme.bat` (`dxscheme.price`, `dxscheme.size`, `dxscheme.wide`,
  `dxscheme.fob` and the others): dxfg_v4_tape_writer_open() rejects them.
- Reading tapes, and publishing the records to a feed: a tape is read and published with an endpoint, as any QD tape.
- A writer that does not wait when its buffers are full.

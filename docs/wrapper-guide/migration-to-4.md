# Migrating to 4.0.0 {#wrapper_migration_4}

4.0.0 removes every function that 3.21 marks `DXFG_DEPRECATED`: the older functions of the C API, whose names have no
`dxfg_v4_` prefix, and a few `dxfg_v4_` functions replaced within the generation. The remaining functions have one form,
described in @ref V4_Conventions. This page names the replacement of every removed function.

A wrapper or an application that builds against 3.21 without deprecation warnings calls none of them, so it moves to
4.0.0 without changes in its calls. Otherwise migrate on 3.21, where both generations are there and can be mixed, and
switch to 4.0.0 when no warnings are left.

## Take the replacement, not the name {#wrapper_migration_4_names}

Migrate a call to the function that the deprecation message names, which is the one of the table below; never by the
name. A `dxfg_v4_` function has no digit suffix, since an overload is named by what it takes (@ref V4_Conventions), so
the same name may stand for another overload in the two generations. A migration by the name then compiles, or binds, and
calls another function:

<!-- dxfg-deprecated:begin -->
- Without the digit suffix, the `dxfg_v4_` name of an older function may be its replacement
  (dxfg_v4_AdditionalUnderlyings_getSPC() replaces dxfg_AdditionalUnderlyings_getSPC2()) or another function:
  dxfg_DXEndpoint_getInstance2() is replaced by dxfg_v4_DXEndpoint_createWithRole(), while
  dxfg_v4_DXEndpoint_getInstance() replaces dxfg_DXEndpoint_getInstance().
- An older function without a digit suffix may have a `dxfg_v4_` function of the same name that is another overload.
  These are all of them, each with its replacement and the older function that the `dxfg_v4_` function of the same
  name replaces:
<!-- dxfg-deprecated:end -->

<!-- dxfg-renamed:begin -->
- dxfg_AdditionalUnderlyings_getSPC() -> dxfg_v4_AdditionalUnderlyings_getSPCFromText();
  dxfg_v4_AdditionalUnderlyings_getSPC() replaces dxfg_AdditionalUnderlyings_getSPC2().
- dxfg_InstrumentProfileCollector_updateInstrumentProfile() ->
  dxfg_v4_InstrumentProfileCollector_updateInstrumentProfileHandle();
  dxfg_v4_InstrumentProfileCollector_updateInstrumentProfile() replaces
  dxfg_InstrumentProfileCollector_updateInstrumentProfile2().
- dxfg_InstrumentProfileCollector_updateInstrumentProfiles() ->
  dxfg_v4_InstrumentProfileCollector_updateInstrumentProfileHandles();
  dxfg_v4_InstrumentProfileCollector_updateInstrumentProfiles() replaces
  dxfg_InstrumentProfileCollector_updateInstrumentProfiles2() and
  dxfg_InstrumentProfileCollector_updateInstrumentProfiles3().
- dxfg_InstrumentProfileReader_read() -> dxfg_v4_InstrumentProfileReader_readAsHandles();
  dxfg_v4_InstrumentProfileReader_read() replaces dxfg_InstrumentProfileReader_read3() and
  dxfg_InstrumentProfileReader_read5().
- dxfg_InstrumentProfileReader_readCompressed() -> dxfg_v4_InstrumentProfileReader_readCompressedAsHandles();
  dxfg_v4_InstrumentProfileReader_readCompressed() replaces dxfg_InstrumentProfileReader_readCompressed2() and
  dxfg_InstrumentProfileReader_readCompressed3().
- dxfg_InstrumentProfileReader_readFromFile() -> dxfg_v4_InstrumentProfileReader_readFromFileAsHandles();
  dxfg_v4_InstrumentProfileReader_readFromFile() replaces dxfg_InstrumentProfileReader_readFromFile4() and
  dxfg_InstrumentProfileReader_readFromFile7().
- dxfg_Iterable_InstrumentProfile_next() -> dxfg_v4_Iterable_InstrumentProfile_nextHandle();
  dxfg_v4_Iterable_InstrumentProfile_next() replaces dxfg_Iterable_InstrumentProfile_next2().
- dxfg_PriceLevelService_getOrders() -> dxfg_v4_PriceLevelService_getOrdersWithCaller();
  dxfg_v4_PriceLevelService_getOrders() replaces dxfg_PriceLevelService_getOrders2().
- dxfg_PriceLevelService_getQuotes() -> dxfg_v4_PriceLevelService_getQuotesWithCaller();
  dxfg_v4_PriceLevelService_getQuotes() replaces dxfg_PriceLevelService_getQuotes2().
- dxfg_Schedule_getInstance() -> dxfg_v4_Schedule_getInstanceByProfileHandle();
  dxfg_v4_Schedule_getInstance() replaces dxfg_Schedule_getInstance4().
- dxfg_Schedule_getTradingVenues() -> dxfg_v4_Schedule_getTradingVenuesByProfileHandle();
  dxfg_v4_Schedule_getTradingVenues() replaces dxfg_Schedule_getTradingVenues2().
<!-- dxfg-renamed:end -->

The replacements of a few older functions are alternatives of another shape rather than twins, so no `dxfg_v4_`
function has their names:

<!-- dxfg-alternatives:begin -->
- dxfg_DXEndpoint_executor() -> dxfg_v4_DXEndpoint_Builder_withExecutor(): the executor is set on the builder,
  before the endpoint is built, not on an endpoint.
- dxfg_InstrumentProfileCustomFields_addNonEmptyFieldNames() ->
  dxfg_v4_InstrumentProfileCustomFields_getNonEmptyFieldNames(): the same list, without the `updated` flag.
- dxfg_free_strings() -> dxfg_v4_string_list_release(): the v4 functions return lists instead of arrays and sizes.
- dxfg_free_string_to_double_map_entries() -> dxfg_v4_string_to_double_map_entry_list_release(): the same, for the
  entries of a map.
<!-- dxfg-alternatives:end -->

A wrapper generator follows the rule by construction when it takes the `replacements` of every deprecated function from
the `dxfg-api.json` of 3.21 and never derives a `dxfg_v4_` name from an older one. The description of 4.0.0 does not
have the removed functions.

## The removed headers {#wrapper_migration_4_headers}

<!-- dxfg-deprecated:begin -->
A program that includes `dxfg_api.h` has nothing to change: it includes every header that is left. The headers
`dxfg_<area>.h` stay with the types and the enumerations; the functions are in the `dxfg_v4_<area>.h` headers. Three
headers had nothing but removed functions and their types, and are removed:

| Header of 3.x | Include instead |
| --- | --- |
| dxfg_qds.h | dxfg_v4_qds.h |
| dxfg_system.h | dxfg_v4_system.h |
| dxfg_v4_tape.h | dxfg_v4_qtp_writer.h, see @ref wrapper_tape_migration |
<!-- dxfg-deprecated:end -->

The advanced revision (#DXFG_V4_ADVANCED_REVISION) is 2, since experimental functions are removed: a wrapper that is
built with the headers of 3.x treats the experimental functions of 4.0.0 as missing (@ref wrapper_versioning_check), so
build it with the headers of 4.0.0.

## The removed functions {#wrapper_migration_4_table}

The functions are grouped by the header that declares them in 3.21. The notes mark the replacements that a migration by
the name would miss: another overload or another shape, see @ref wrapper_migration_4_names.

<!-- dxfg-migration:begin -->
### dxfg_candlewebservice.h

| Function of 3.x | Function of 4.0.0 | Note |
| --- | --- | --- |
| `dxfg_HistoryEndpoint_Builder_build` | dxfg_v4_HistoryEndpoint_Builder_build() | |
| `dxfg_HistoryEndpoint_Builder_withAddress` | dxfg_v4_HistoryEndpoint_Builder_withAddress() | |
| `dxfg_HistoryEndpoint_Builder_withAuthToken` | dxfg_v4_HistoryEndpoint_Builder_withAuthToken() | |
| `dxfg_HistoryEndpoint_Builder_withCompression` | dxfg_v4_HistoryEndpoint_Builder_withCompression() | |
| `dxfg_HistoryEndpoint_Builder_withFormat` | dxfg_v4_HistoryEndpoint_Builder_withFormat() | |
| `dxfg_HistoryEndpoint_Builder_withPassword` | dxfg_v4_HistoryEndpoint_Builder_withPassword() | |
| `dxfg_HistoryEndpoint_Builder_withUserName` | dxfg_v4_HistoryEndpoint_Builder_withUserName() | |
| `dxfg_HistoryEndpoint_getTimeSeries` | dxfg_v4_HistoryEndpoint_getTimeSeries() | |
| `dxfg_HistoryEndpoint_newBuilder` | dxfg_v4_HistoryEndpoint_newBuilder() | |

### dxfg_catch_exception.h

| Function of 3.x | Function of 4.0.0 | Note |
| --- | --- | --- |
| `dxfg_Exception_release` | dxfg_v4_Exception_release() | |
| `dxfg_get_and_clear_thread_exception_t` | dxfg_v4_get_and_clear_thread_exception() | |

### dxfg_common.h

| Function of 3.x | Function of 4.0.0 | Note |
| --- | --- | --- |
| `dxfg_free` | dxfg_v4_free() | |
| `dxfg_free_string_to_double_map_entries` | dxfg_v4_string_to_double_map_entry_list_release() | another shape |
| `dxfg_free_strings` | dxfg_v4_string_list_release() | another shape |

### dxfg_endpoint.h

| Function of 3.x | Function of 4.0.0 | Note |
| --- | --- | --- |
| `dxfg_DXEndpoint_Builder_build` | dxfg_v4_DXEndpoint_Builder_build() | |
| `dxfg_DXEndpoint_Builder_supportsProperty` | dxfg_v4_DXEndpoint_Builder_supportsProperty() | |
| `dxfg_DXEndpoint_Builder_withExecutor` | dxfg_v4_DXEndpoint_Builder_withExecutor() | |
| `dxfg_DXEndpoint_Builder_withName` | dxfg_v4_DXEndpoint_Builder_withName() | |
| `dxfg_DXEndpoint_Builder_withProperties` | dxfg_v4_DXEndpoint_Builder_withProperties() | |
| `dxfg_DXEndpoint_Builder_withProperty` | dxfg_v4_DXEndpoint_Builder_withProperty() | |
| `dxfg_DXEndpoint_Builder_withRole` | dxfg_v4_DXEndpoint_Builder_withRole() | |
| `dxfg_DXEndpoint_addStateChangeListener` | dxfg_v4_DXEndpoint_addStateChangeListener() | |
| `dxfg_DXEndpoint_awaitNotConnected` | dxfg_v4_DXEndpoint_awaitNotConnected() | |
| `dxfg_DXEndpoint_awaitProcessed` | dxfg_v4_DXEndpoint_awaitProcessed() | |
| `dxfg_DXEndpoint_close` | dxfg_v4_DXEndpoint_close() | |
| `dxfg_DXEndpoint_closeAndAwaitTermination` | dxfg_v4_DXEndpoint_closeAndAwaitTermination() | |
| `dxfg_DXEndpoint_connect` | dxfg_v4_DXEndpoint_connect() | |
| `dxfg_DXEndpoint_create` | dxfg_v4_DXEndpoint_create() | |
| `dxfg_DXEndpoint_create2` | dxfg_v4_DXEndpoint_createWithRole() | another overload than dxfg_v4_DXEndpoint_create() |
| `dxfg_DXEndpoint_disconnect` | dxfg_v4_DXEndpoint_disconnect() | |
| `dxfg_DXEndpoint_disconnectAndClear` | dxfg_v4_DXEndpoint_disconnectAndClear() | |
| `dxfg_DXEndpoint_executor` | dxfg_v4_DXEndpoint_Builder_withExecutor() | another shape |
| `dxfg_DXEndpoint_getAggregationPeriodInfo` | dxfg_v4_DXEndpoint_getAggregationPeriodInfo() | |
| `dxfg_DXEndpoint_getEventTypes` | dxfg_v4_DXEndpoint_getEventTypes() | |
| `dxfg_DXEndpoint_getFeed` | dxfg_v4_DXEndpoint_getFeed() | |
| `dxfg_DXEndpoint_getInstance` | dxfg_v4_DXEndpoint_getInstance() | |
| `dxfg_DXEndpoint_getInstance2` | dxfg_v4_DXEndpoint_createWithRole() | another overload than dxfg_v4_DXEndpoint_getInstance() |
| `dxfg_DXEndpoint_getPublisher` | dxfg_v4_DXEndpoint_getPublisher() | |
| `dxfg_DXEndpoint_getRequestedAggregationPeriod` | dxfg_v4_DXEndpoint_getRequestedAggregationPeriod() | |
| `dxfg_DXEndpoint_getRequestedAggregationPeriodMillis` | dxfg_v4_DXEndpoint_getRequestedAggregationPeriodMillis() | |
| `dxfg_DXEndpoint_getRole` | dxfg_v4_DXEndpoint_getRole() | |
| `dxfg_DXEndpoint_getState` | dxfg_v4_DXEndpoint_getState() | |
| `dxfg_DXEndpoint_newBuilder` | dxfg_v4_DXEndpoint_newBuilder() | |
| `dxfg_DXEndpoint_password` | dxfg_v4_DXEndpoint_password() | |
| `dxfg_DXEndpoint_reconnect` | dxfg_v4_DXEndpoint_reconnect() | |
| `dxfg_DXEndpoint_removeStateChangeListener` | dxfg_v4_DXEndpoint_removeStateChangeListener() | |
| `dxfg_DXEndpoint_setRequestedAggregationPeriod` | dxfg_v4_DXEndpoint_setRequestedAggregationPeriod() | |
| `dxfg_DXEndpoint_setRequestedAggregationPeriodMillis` | dxfg_v4_DXEndpoint_setRequestedAggregationPeriodMillis() | |
| `dxfg_DXEndpoint_user` | dxfg_v4_DXEndpoint_user() | |
| `dxfg_PropertyChangeListener_new` | dxfg_v4_PropertyChangeListener_new() | |

### dxfg_event_model.h

| Function of 3.x | Function of 4.0.0 | Note |
| --- | --- | --- |
| `dxfg_IndexedEventModel_attach` | dxfg_v4_IndexedEventModel_attach() | |
| `dxfg_IndexedEventModel_clear` | dxfg_v4_IndexedEventModel_clear() | |
| `dxfg_IndexedEventModel_close` | dxfg_v4_IndexedEventModel_close() | |
| `dxfg_IndexedEventModel_detach` | dxfg_v4_IndexedEventModel_detach() | |
| `dxfg_IndexedEventModel_getEventsList` | dxfg_v4_IndexedEventModel_getEventsList() | |
| `dxfg_IndexedEventModel_getExecutor` | dxfg_v4_IndexedEventModel_getExecutor() | |
| `dxfg_IndexedEventModel_getSizeLimit` | dxfg_v4_IndexedEventModel_getSizeLimit() | |
| `dxfg_IndexedEventModel_getSymbol` | dxfg_v4_IndexedEventModel_getSymbol() | |
| `dxfg_IndexedEventModel_new` | dxfg_v4_IndexedEventModel_new() | |
| `dxfg_IndexedEventModel_setExecutor` | dxfg_v4_IndexedEventModel_setExecutor() | |
| `dxfg_IndexedEventModel_setSizeLimit` | dxfg_v4_IndexedEventModel_setSizeLimit() | |
| `dxfg_IndexedEventModel_setSymbol` | dxfg_v4_IndexedEventModel_setSymbol() | |
| `dxfg_IndexedTxModel_Builder_build` | dxfg_v4_IndexedTxModel_Builder_build() | |
| `dxfg_IndexedTxModel_Builder_withAggregationPeriod` | dxfg_v4_IndexedTxModel_Builder_withAggregationPeriod() | |
| `dxfg_IndexedTxModel_Builder_withBatchProcessing` | dxfg_v4_IndexedTxModel_Builder_withBatchProcessing() | |
| `dxfg_IndexedTxModel_Builder_withExecutor` | dxfg_v4_IndexedTxModel_Builder_withExecutor() | |
| `dxfg_IndexedTxModel_Builder_withFeed` | dxfg_v4_IndexedTxModel_Builder_withFeed() | |
| `dxfg_IndexedTxModel_Builder_withListener` | dxfg_v4_IndexedTxModel_Builder_withListener() | |
| `dxfg_IndexedTxModel_Builder_withSnapshotProcessing` | dxfg_v4_IndexedTxModel_Builder_withSnapshotProcessing() | |
| `dxfg_IndexedTxModel_Builder_withSources` | dxfg_v4_IndexedTxModel_Builder_withSources() | |
| `dxfg_IndexedTxModel_Builder_withSymbol` | dxfg_v4_IndexedTxModel_Builder_withSymbol() | |
| `dxfg_IndexedTxModel_attach` | dxfg_v4_IndexedTxModel_attach() | |
| `dxfg_IndexedTxModel_close` | dxfg_v4_IndexedTxModel_close() | |
| `dxfg_IndexedTxModel_detach` | dxfg_v4_IndexedTxModel_detach() | |
| `dxfg_IndexedTxModel_getSources` | dxfg_v4_IndexedTxModel_getSources() | |
| `dxfg_IndexedTxModel_isBatchProcessing` | dxfg_v4_IndexedTxModel_isBatchProcessing() | |
| `dxfg_IndexedTxModel_isSnapshotProcessing` | dxfg_v4_IndexedTxModel_isSnapshotProcessing() | |
| `dxfg_IndexedTxModel_newBuilder` | dxfg_v4_IndexedTxModel_newBuilder() | |
| `dxfg_IndexedTxModel_setAggregationPeriod` | dxfg_v4_IndexedTxModel_setAggregationPeriod() | |
| `dxfg_IndexedTxModel_setSources` | dxfg_v4_IndexedTxModel_setSources() | |
| `dxfg_ObservableListModelListener_new` | dxfg_v4_ObservableListModelListener_new() | |
| `dxfg_ObservableListModel_addListener` | dxfg_v4_ObservableListModel_addListener() | |
| `dxfg_ObservableListModel_removeListener` | dxfg_v4_ObservableListModel_removeListener() | |
| `dxfg_ObservableListModel_toArray` | dxfg_v4_ObservableListModel_toArray() | |
| `dxfg_OrderBookModelListener_new` | dxfg_v4_OrderBookModelListener_new() | |
| `dxfg_OrderBookModel_addListener` | dxfg_v4_OrderBookModel_addListener() | |
| `dxfg_OrderBookModel_attach` | dxfg_v4_OrderBookModel_attach() | |
| `dxfg_OrderBookModel_clear` | dxfg_v4_OrderBookModel_clear() | |
| `dxfg_OrderBookModel_close` | dxfg_v4_OrderBookModel_close() | |
| `dxfg_OrderBookModel_detach` | dxfg_v4_OrderBookModel_detach() | |
| `dxfg_OrderBookModel_getBuyOrders` | dxfg_v4_OrderBookModel_getBuyOrders() | |
| `dxfg_OrderBookModel_getExecutor` | dxfg_v4_OrderBookModel_getExecutor() | |
| `dxfg_OrderBookModel_getFilter` | dxfg_v4_OrderBookModel_getFilter() | |
| `dxfg_OrderBookModel_getLotSize` | dxfg_v4_OrderBookModel_getLotSize() | |
| `dxfg_OrderBookModel_getSellOrders` | dxfg_v4_OrderBookModel_getSellOrders() | |
| `dxfg_OrderBookModel_getSymbol` | dxfg_v4_OrderBookModel_getSymbol() | |
| `dxfg_OrderBookModel_new` | dxfg_v4_OrderBookModel_new() | |
| `dxfg_OrderBookModel_removeListener` | dxfg_v4_OrderBookModel_removeListener() | |
| `dxfg_OrderBookModel_setExecutor` | dxfg_v4_OrderBookModel_setExecutor() | |
| `dxfg_OrderBookModel_setFilter` | dxfg_v4_OrderBookModel_setFilter() | |
| `dxfg_OrderBookModel_setLotSize` | dxfg_v4_OrderBookModel_setLotSize() | |
| `dxfg_OrderBookModel_setSymbol` | dxfg_v4_OrderBookModel_setSymbol() | |
| `dxfg_TimeSeriesEventModel_attach` | dxfg_v4_TimeSeriesEventModel_attach() | |
| `dxfg_TimeSeriesEventModel_clear` | dxfg_v4_TimeSeriesEventModel_clear() | |
| `dxfg_TimeSeriesEventModel_close` | dxfg_v4_TimeSeriesEventModel_close() | |
| `dxfg_TimeSeriesEventModel_detach` | dxfg_v4_TimeSeriesEventModel_detach() | |
| `dxfg_TimeSeriesEventModel_getEventsList` | dxfg_v4_TimeSeriesEventModel_getEventsList() | |
| `dxfg_TimeSeriesEventModel_getExecutor` | dxfg_v4_TimeSeriesEventModel_getExecutor() | |
| `dxfg_TimeSeriesEventModel_getFromTime` | dxfg_v4_TimeSeriesEventModel_getFromTime() | |
| `dxfg_TimeSeriesEventModel_getSizeLimit` | dxfg_v4_TimeSeriesEventModel_getSizeLimit() | |
| `dxfg_TimeSeriesEventModel_getSymbol` | dxfg_v4_TimeSeriesEventModel_getSymbol() | |
| `dxfg_TimeSeriesEventModel_new` | dxfg_v4_TimeSeriesEventModel_new() | |
| `dxfg_TimeSeriesEventModel_setExecutor` | dxfg_v4_TimeSeriesEventModel_setExecutor() | |
| `dxfg_TimeSeriesEventModel_setFromTime` | dxfg_v4_TimeSeriesEventModel_setFromTime() | |
| `dxfg_TimeSeriesEventModel_setSizeLimit` | dxfg_v4_TimeSeriesEventModel_setSizeLimit() | |
| `dxfg_TimeSeriesEventModel_setSymbol` | dxfg_v4_TimeSeriesEventModel_setSymbol() | |
| `dxfg_TimeSeriesTxModel_Builder_build` | dxfg_v4_TimeSeriesTxModel_Builder_build() | |
| `dxfg_TimeSeriesTxModel_Builder_ignoreEventsFromPast` | dxfg_v4_TimeSeriesTxModel_Builder_ignoreEventsFromPast() | |
| `dxfg_TimeSeriesTxModel_Builder_ignoreRemoveEvents` | dxfg_v4_TimeSeriesTxModel_Builder_ignoreRemoveEvents() | |
| `dxfg_TimeSeriesTxModel_Builder_withAggregationPeriod` | dxfg_v4_TimeSeriesTxModel_Builder_withAggregationPeriod() | |
| `dxfg_TimeSeriesTxModel_Builder_withBatchProcessing` | dxfg_v4_TimeSeriesTxModel_Builder_withBatchProcessing() | |
| `dxfg_TimeSeriesTxModel_Builder_withConfirmationTick` | dxfg_v4_TimeSeriesTxModel_Builder_withConfirmationTick() | |
| `dxfg_TimeSeriesTxModel_Builder_withEventPeek` | dxfg_v4_TimeSeriesTxModel_Builder_withEventPeek() | |
| `dxfg_TimeSeriesTxModel_Builder_withExecutor` | dxfg_v4_TimeSeriesTxModel_Builder_withExecutor() | |
| `dxfg_TimeSeriesTxModel_Builder_withFeed` | dxfg_v4_TimeSeriesTxModel_Builder_withFeed() | |
| `dxfg_TimeSeriesTxModel_Builder_withFromTime` | dxfg_v4_TimeSeriesTxModel_Builder_withFromTime() | |
| `dxfg_TimeSeriesTxModel_Builder_withListener` | dxfg_v4_TimeSeriesTxModel_Builder_withListener() | |
| `dxfg_TimeSeriesTxModel_Builder_withSnapshotProcessing` | dxfg_v4_TimeSeriesTxModel_Builder_withSnapshotProcessing() | |
| `dxfg_TimeSeriesTxModel_Builder_withSorting` | dxfg_v4_TimeSeriesTxModel_Builder_withSorting() | |
| `dxfg_TimeSeriesTxModel_Builder_withSymbol` | dxfg_v4_TimeSeriesTxModel_Builder_withSymbol() | |
| `dxfg_TimeSeriesTxModel_attach` | dxfg_v4_TimeSeriesTxModel_attach() | |
| `dxfg_TimeSeriesTxModel_close` | dxfg_v4_TimeSeriesTxModel_close() | |
| `dxfg_TimeSeriesTxModel_detach` | dxfg_v4_TimeSeriesTxModel_detach() | |
| `dxfg_TimeSeriesTxModel_getFromTime` | dxfg_v4_TimeSeriesTxModel_getFromTime() | |
| `dxfg_TimeSeriesTxModel_isBatchProcessing` | dxfg_v4_TimeSeriesTxModel_isBatchProcessing() | |
| `dxfg_TimeSeriesTxModel_isSnapshotProcessing` | dxfg_v4_TimeSeriesTxModel_isSnapshotProcessing() | |
| `dxfg_TimeSeriesTxModel_newBuilder` | dxfg_v4_TimeSeriesTxModel_newBuilder() | |
| `dxfg_TimeSeriesTxModel_setAggregationPeriod` | dxfg_v4_TimeSeriesTxModel_setAggregationPeriod() | |
| `dxfg_TimeSeriesTxModel_setFromTime` | dxfg_v4_TimeSeriesTxModel_setFromTime() | |
| `dxfg_TxModelListener_new` | dxfg_v4_TxModelListener_new() | |

### dxfg_events.h

| Function of 3.x | Function of 4.0.0 | Note |
| --- | --- | --- |
| `dxfg_CList_EventClazz_release` | dxfg_v4_event_clazz_list_release() | |
| `dxfg_CList_EventType_release` | dxfg_v4_event_type_list_release() | |
| `dxfg_CList_IndexedEventSource_release` | dxfg_v4_indexed_event_source_list_release() | |
| `dxfg_CList_symbol_release` | dxfg_v4_symbol_list_release() | |
| `dxfg_EventType_new` | dxfg_v4_EventType_new() | |
| `dxfg_EventType_release` | dxfg_v4_EventType_release() | |
| `dxfg_IndexedEventSource_new` | dxfg_v4_IndexedEventSource_new() | |
| `dxfg_IndexedEventSource_new2` | dxfg_v4_IndexedEventSource_newWithId() | another overload than dxfg_v4_IndexedEventSource_new() |
| `dxfg_IndexedEventSource_release` | dxfg_v4_IndexedEventSource_release() | |
| `dxfg_IndexedEvent_getSource` | dxfg_v4_IndexedEvent_getSource() | |
| `dxfg_ObservableSubscriptionChangeListener_new` | dxfg_v4_ObservableSubscriptionChangeListener_new() | |
| `dxfg_Symbol_new` | dxfg_v4_Symbol_new() | |
| `dxfg_Symbol_release` | dxfg_v4_Symbol_release() | |

### dxfg_feed.h

| Function of 3.x | Function of 4.0.0 | Note |
| --- | --- | --- |
| `dxfg_DXFeedTimeSeriesSubscription_setFromTime` | dxfg_v4_DXFeedTimeSeriesSubscription_setFromTime() | |
| `dxfg_DXFeed_attachSubscription` | dxfg_v4_DXFeed_attachSubscription() | |
| `dxfg_DXFeed_createSubscription` | dxfg_v4_DXFeed_createSubscription() | |
| `dxfg_DXFeed_createSubscription2` | dxfg_v4_DXFeed_createSubscriptionWithEventTypes() | another overload than dxfg_v4_DXFeed_createSubscription() |
| `dxfg_DXFeed_createTimeSeriesSubscription` | dxfg_v4_DXFeed_createTimeSeriesSubscription() | |
| `dxfg_DXFeed_createTimeSeriesSubscription2` | dxfg_v4_DXFeed_createTimeSeriesSubscriptionWithEventTypes() | another overload than dxfg_v4_DXFeed_createTimeSeriesSubscription() |
| `dxfg_DXFeed_detachSubscription` | dxfg_v4_DXFeed_detachSubscription() | |
| `dxfg_DXFeed_detachSubscriptionAndClear` | dxfg_v4_DXFeed_detachSubscriptionAndClear() | |
| `dxfg_DXFeed_getIndexedEventsIfSubscribed` | dxfg_v4_DXFeed_getIndexedEventsIfSubscribed() | |
| `dxfg_DXFeed_getIndexedEventsPromise` | dxfg_v4_DXFeed_getIndexedEventsPromise() | |
| `dxfg_DXFeed_getInstance` | dxfg_v4_DXFeed_getInstance() | |
| `dxfg_DXFeed_getLastEvent` | dxfg_v4_DXFeed_getLastEvent() | |
| `dxfg_DXFeed_getLastEvent2` | dxfg_v4_DXFeed_getLastEvent() | |
| `dxfg_DXFeed_getLastEventIfSubscribed` | dxfg_v4_DXFeed_getLastEventIfSubscribed() | |
| `dxfg_DXFeed_getLastEventPromise` | dxfg_v4_DXFeed_getLastEventPromise() | |
| `dxfg_DXFeed_getLastEvents` | dxfg_v4_DXFeed_getLastEvents() | |
| `dxfg_DXFeed_getLastEvents2` | dxfg_v4_DXFeed_getLastEvents() | |
| `dxfg_DXFeed_getLastEventsPromises` | dxfg_v4_DXFeed_getLastEventsPromises() | |
| `dxfg_DXFeed_getTimeSeriesIfSubscribed` | dxfg_v4_DXFeed_getTimeSeriesIfSubscribed() | |
| `dxfg_DXFeed_getTimeSeriesPromise` | dxfg_v4_DXFeed_getTimeSeriesPromise() | |
| `dxfg_Promise_EventType_complete` | dxfg_v4_Promise_EventType_complete() | |
| `dxfg_Promise_EventType_getResult` | dxfg_v4_Promise_EventType_getResult() | |
| `dxfg_Promise_List_EventType_complete` | dxfg_v4_Promise_List_EventType_complete() | |
| `dxfg_Promise_List_EventType_getResult` | dxfg_v4_Promise_List_EventType_getResult() | |
| `dxfg_Promise_await` | dxfg_v4_Promise_await() | |
| `dxfg_Promise_await2` | dxfg_v4_Promise_awaitWithTimeout() | another overload than dxfg_v4_Promise_await() |
| `dxfg_Promise_awaitWithoutException` | dxfg_v4_Promise_awaitWithoutException() | |
| `dxfg_Promise_cancel` | dxfg_v4_Promise_cancel() | |
| `dxfg_Promise_completeExceptionally` | dxfg_v4_Promise_completeExceptionally() | |
| `dxfg_Promise_completed` | dxfg_v4_Promise_completed() | |
| `dxfg_Promise_failed` | dxfg_v4_Promise_failed() | |
| `dxfg_Promise_getException` | dxfg_v4_Promise_getException() | |
| `dxfg_Promise_hasException` | dxfg_v4_Promise_hasException() | |
| `dxfg_Promise_hasResult` | dxfg_v4_Promise_hasResult() | |
| `dxfg_Promise_isCancelled` | dxfg_v4_Promise_isCancelled() | |
| `dxfg_Promise_isDone` | dxfg_v4_Promise_isDone() | |
| `dxfg_Promise_whenDone` | dxfg_v4_Promise_whenDone() | |
| `dxfg_Promise_whenDoneAsync` | dxfg_v4_Promise_whenDoneAsync() | |
| `dxfg_Promises_allOf` | dxfg_v4_Promises_allOf() | |

### dxfg_glossary.h

| Function of 3.x | Function of 4.0.0 | Note |
| --- | --- | --- |
| `dxfg_AdditionalUnderlyings_EMPTY` | dxfg_v4_AdditionalUnderlyings_EMPTY() | |
| `dxfg_AdditionalUnderlyings_getMap` | dxfg_v4_AdditionalUnderlyings_getMap() | |
| `dxfg_AdditionalUnderlyings_getSPC` | dxfg_v4_AdditionalUnderlyings_getSPCFromText() | another overload than dxfg_v4_AdditionalUnderlyings_getSPC() |
| `dxfg_AdditionalUnderlyings_getSPC2` | dxfg_v4_AdditionalUnderlyings_getSPC() | |
| `dxfg_AdditionalUnderlyings_getText` | dxfg_v4_AdditionalUnderlyings_getText() | |
| `dxfg_AdditionalUnderlyings_valueOf` | dxfg_v4_AdditionalUnderlyings_valueOf() | |
| `dxfg_AdditionalUnderlyings_valueOf2` | dxfg_v4_AdditionalUnderlyings_valueOfMap() | another overload than dxfg_v4_AdditionalUnderlyings_valueOf() |
| `dxfg_CFI_Attribute_getDescription` | dxfg_v4_CFI_Attribute_getDescription() | |
| `dxfg_CFI_Attribute_getName` | dxfg_v4_CFI_Attribute_getName() | |
| `dxfg_CFI_Attribute_getValues` | dxfg_v4_CFI_Attribute_getValues() | |
| `dxfg_CFI_EMPTY` | dxfg_v4_CFI_EMPTY() | |
| `dxfg_CFI_Value_getAttribute` | dxfg_v4_CFI_Value_getAttribute() | |
| `dxfg_CFI_Value_getCode` | dxfg_v4_CFI_Value_getCode() | |
| `dxfg_CFI_Value_getDescription` | dxfg_v4_CFI_Value_getDescription() | |
| `dxfg_CFI_Value_getName` | dxfg_v4_CFI_Value_getName() | |
| `dxfg_CFI_decipher` | dxfg_v4_CFI_decipher() | |
| `dxfg_CFI_describe` | dxfg_v4_CFI_describe() | |
| `dxfg_CFI_getCategory` | dxfg_v4_CFI_getCategory() | |
| `dxfg_CFI_getCode` | dxfg_v4_CFI_getCode() | |
| `dxfg_CFI_getGroup` | dxfg_v4_CFI_getGroup() | |
| `dxfg_CFI_getIntCode` | dxfg_v4_CFI_getIntCode() | |
| `dxfg_CFI_isDebtInstrument` | dxfg_v4_CFI_isDebtInstrument() | |
| `dxfg_CFI_isEntitlement` | dxfg_v4_CFI_isEntitlement() | |
| `dxfg_CFI_isEquity` | dxfg_v4_CFI_isEquity() | |
| `dxfg_CFI_isFuture` | dxfg_v4_CFI_isFuture() | |
| `dxfg_CFI_isOption` | dxfg_v4_CFI_isOption() | |
| `dxfg_CFI_isOther` | dxfg_v4_CFI_isOther() | |
| `dxfg_CFI_valueOf` | dxfg_v4_CFI_valueOf() | |
| `dxfg_CFI_valueOf2` | dxfg_v4_CFI_valueOfIntCode() | another overload than dxfg_v4_CFI_valueOf() |
| `dxfg_PriceIncrements_EMPTY` | dxfg_v4_PriceIncrements_EMPTY() | |
| `dxfg_PriceIncrements_getPriceIncrement` | dxfg_v4_PriceIncrements_getPriceIncrement() | |
| `dxfg_PriceIncrements_getPriceIncrement2` | dxfg_v4_PriceIncrements_getPriceIncrementForPrice() | another overload than dxfg_v4_PriceIncrements_getPriceIncrement() |
| `dxfg_PriceIncrements_getPriceIncrement3` | dxfg_v4_PriceIncrements_getPriceIncrementForPriceAndDirection() | another overload than dxfg_v4_PriceIncrements_getPriceIncrement() |
| `dxfg_PriceIncrements_getPriceIncrements` | dxfg_v4_PriceIncrements_getPriceIncrements() | |
| `dxfg_PriceIncrements_getPricePrecision` | dxfg_v4_PriceIncrements_getPricePrecision() | |
| `dxfg_PriceIncrements_getPricePrecision2` | dxfg_v4_PriceIncrements_getPricePrecisionForPrice() | another overload than dxfg_v4_PriceIncrements_getPricePrecision() |
| `dxfg_PriceIncrements_getText` | dxfg_v4_PriceIncrements_getText() | |
| `dxfg_PriceIncrements_incrementPrice` | dxfg_v4_PriceIncrements_incrementPrice() | |
| `dxfg_PriceIncrements_incrementPrice2` | dxfg_v4_PriceIncrements_incrementPriceWithStep() | another overload than dxfg_v4_PriceIncrements_incrementPrice() |
| `dxfg_PriceIncrements_roundPrice` | dxfg_v4_PriceIncrements_roundPrice() | |
| `dxfg_PriceIncrements_roundPrice2` | dxfg_v4_PriceIncrements_roundPriceWithDirection() | another overload than dxfg_v4_PriceIncrements_roundPrice() |
| `dxfg_PriceIncrements_roundPrice3` | dxfg_v4_PriceIncrements_roundPriceWithRoundingMode() | another overload than dxfg_v4_PriceIncrements_roundPrice() |
| `dxfg_PriceIncrements_valueOf` | dxfg_v4_PriceIncrements_valueOf() | |
| `dxfg_PriceIncrements_valueOf2` | dxfg_v4_PriceIncrements_valueOfIncrement() | another overload than dxfg_v4_PriceIncrements_valueOf() |
| `dxfg_PriceIncrements_valueOf3` | dxfg_v4_PriceIncrements_valueOfIncrements() | another overload than dxfg_v4_PriceIncrements_valueOf() |

### dxfg_indexed_event_tx_model.h

| Function of 3.x | Function of 4.0.0 | Note |
| --- | --- | --- |
| `dxfg_IndexedEventTxModel_Builder_build` | dxfg_v4_IndexedEventTxModel_Builder_build() | |
| `dxfg_IndexedEventTxModel_Builder_new` | dxfg_v4_IndexedEventTxModel_Builder_new() | |
| `dxfg_IndexedEventTxModel_Builder_withAggregationPeriod` | dxfg_v4_IndexedEventTxModel_Builder_withAggregationPeriod() | |
| `dxfg_IndexedEventTxModel_Builder_withAggregationPeriodMillis` | dxfg_v4_IndexedEventTxModel_Builder_withAggregationPeriodMillis() | |
| `dxfg_IndexedEventTxModel_Builder_withEventsBatchLimit` | dxfg_v4_IndexedEventTxModel_Builder_withEventsBatchLimit() | |
| `dxfg_IndexedEventTxModel_Builder_withExecutor` | dxfg_v4_IndexedEventTxModel_Builder_withExecutor() | |
| `dxfg_IndexedEventTxModel_Builder_withFeed` | dxfg_v4_IndexedEventTxModel_Builder_withFeed() | |
| `dxfg_IndexedEventTxModel_Builder_withListener` | dxfg_v4_IndexedEventTxModel_Builder_withListener() | |
| `dxfg_IndexedEventTxModel_Builder_withSource` | dxfg_v4_IndexedEventTxModel_Builder_withSource() | |
| `dxfg_IndexedEventTxModel_Builder_withSymbol` | dxfg_v4_IndexedEventTxModel_Builder_withSymbol() | |
| `dxfg_IndexedEventTxModel_Builder_withSymbol2` | dxfg_v4_IndexedEventTxModel_Builder_withStringSymbol() | another overload than dxfg_v4_IndexedEventTxModel_Builder_withSymbol() |
| `dxfg_IndexedEventTxModel_Listener_new` | dxfg_v4_IndexedEventTxModel_Listener_new() | |
| `dxfg_IndexedEventTxModel_close` | dxfg_v4_IndexedEventTxModel_close() | |
| `dxfg_IndexedEventTxModel_getIndexedEventSubscriptionSymbol` | dxfg_v4_IndexedEventTxModel_getIndexedEventSubscriptionSymbol() | |
| `dxfg_IndexedEventTxModel_getSource` | dxfg_v4_IndexedEventTxModel_getSource() | |
| `dxfg_IndexedEventTxModel_getSubscriptionController` | dxfg_v4_IndexedEventTxModel_getSubscriptionController() | |
| `dxfg_IndexedEventTxModel_getSymbol` | dxfg_v4_IndexedEventTxModel_getSymbol() | |
| `dxfg_IndexedEventTxModel_isClosed` | dxfg_v4_IndexedEventTxModel_isClosed() | |
| `dxfg_IndexedEventTxModel_newBuilder` | dxfg_v4_IndexedEventTxModel_newBuilder() | |

### dxfg_ipf.h

| Function of 3.x | Function of 4.0.0 | Note |
| --- | --- | --- |
| `dxfg_CList_InstrumentProfile_release` | dxfg_v4_instrument_profile_list_release() | |
| `dxfg_CList_InstrumentProfile_wrapper_release` | dxfg_v4_instrument_profile_list_wrapper_release() | |
| `dxfg_InstrumentProfileCollector_addUpdateListener` | dxfg_v4_InstrumentProfileCollector_addUpdateListener() | |
| `dxfg_InstrumentProfileCollector_getExecutor` | dxfg_v4_InstrumentProfileCollector_getExecutor() | |
| `dxfg_InstrumentProfileCollector_getLastUpdateTime` | dxfg_v4_InstrumentProfileCollector_getLastUpdateTime() | |
| `dxfg_InstrumentProfileCollector_new` | dxfg_v4_InstrumentProfileCollector_new() | |
| `dxfg_InstrumentProfileCollector_removeGenerations` | dxfg_v4_InstrumentProfileCollector_removeGenerations() | |
| `dxfg_InstrumentProfileCollector_removeUpdateListener` | dxfg_v4_InstrumentProfileCollector_removeUpdateListener() | |
| `dxfg_InstrumentProfileCollector_setExecutor` | dxfg_v4_InstrumentProfileCollector_setExecutor() | |
| `dxfg_InstrumentProfileCollector_updateInstrumentProfile` | dxfg_v4_InstrumentProfileCollector_updateInstrumentProfileHandle() | another overload than dxfg_v4_InstrumentProfileCollector_updateInstrumentProfile() |
| `dxfg_InstrumentProfileCollector_updateInstrumentProfile2` | dxfg_v4_InstrumentProfileCollector_updateInstrumentProfile() | |
| `dxfg_InstrumentProfileCollector_updateInstrumentProfiles` | dxfg_v4_InstrumentProfileCollector_updateInstrumentProfileHandles() | another overload than dxfg_v4_InstrumentProfileCollector_updateInstrumentProfiles() |
| `dxfg_InstrumentProfileCollector_updateInstrumentProfiles2` | dxfg_v4_InstrumentProfileCollector_updateInstrumentProfiles() | |
| `dxfg_InstrumentProfileCollector_updateInstrumentProfiles3` | dxfg_v4_InstrumentProfileCollector_updateInstrumentProfiles() | |
| `dxfg_InstrumentProfileCollector_view` | dxfg_v4_InstrumentProfileCollector_view() | |
| `dxfg_InstrumentProfileConnection_addStateChangeListener` | dxfg_v4_InstrumentProfileConnection_addStateChangeListener() | |
| `dxfg_InstrumentProfileConnection_close` | dxfg_v4_InstrumentProfileConnection_close() | |
| `dxfg_InstrumentProfileConnection_createConnection` | dxfg_v4_InstrumentProfileConnection_createConnection() | |
| `dxfg_InstrumentProfileConnection_getAddress` | dxfg_v4_InstrumentProfileConnection_getAddress() | |
| `dxfg_InstrumentProfileConnection_getLastModified` | dxfg_v4_InstrumentProfileConnection_getLastModified() | |
| `dxfg_InstrumentProfileConnection_getState` | dxfg_v4_InstrumentProfileConnection_getState() | |
| `dxfg_InstrumentProfileConnection_getUpdatePeriod` | dxfg_v4_InstrumentProfileConnection_getUpdatePeriod() | |
| `dxfg_InstrumentProfileConnection_removeStateChangeListener` | dxfg_v4_InstrumentProfileConnection_removeStateChangeListener() | |
| `dxfg_InstrumentProfileConnection_setUpdatePeriod` | dxfg_v4_InstrumentProfileConnection_setUpdatePeriod() | |
| `dxfg_InstrumentProfileConnection_start` | dxfg_v4_InstrumentProfileConnection_start() | |
| `dxfg_InstrumentProfileConnection_waitUntilCompleted` | dxfg_v4_InstrumentProfileConnection_waitUntilCompleted() | |
| `dxfg_InstrumentProfileCustomFields_addNonEmptyFieldNames` | dxfg_v4_InstrumentProfileCustomFields_getNonEmptyFieldNames() | another shape |
| `dxfg_InstrumentProfileCustomFields_getDateField` | dxfg_v4_InstrumentProfileCustomFields_getDateField() | |
| `dxfg_InstrumentProfileCustomFields_getField` | dxfg_v4_InstrumentProfileCustomFields_getField() | |
| `dxfg_InstrumentProfileCustomFields_getNonEmptyFieldNames` | dxfg_v4_InstrumentProfileCustomFields_getNonEmptyFieldNames() | |
| `dxfg_InstrumentProfileCustomFields_getNumericField` | dxfg_v4_InstrumentProfileCustomFields_getNumericField() | |
| `dxfg_InstrumentProfileCustomFields_new` | dxfg_v4_InstrumentProfileCustomFields_new() | |
| `dxfg_InstrumentProfileCustomFields_new2` | dxfg_v4_InstrumentProfileCustomFields_newWithNamesAndValues() | another overload than dxfg_v4_InstrumentProfileCustomFields_new() |
| `dxfg_InstrumentProfileCustomFields_new3` | dxfg_v4_InstrumentProfileCustomFields_newCopy() | another overload than dxfg_v4_InstrumentProfileCustomFields_new() |
| `dxfg_InstrumentProfileCustomFields_new4` | dxfg_v4_InstrumentProfileCustomFields_newWithNamesAndValues() | another overload than dxfg_v4_InstrumentProfileCustomFields_new() |
| `dxfg_InstrumentProfileCustomFields_setDateField` | dxfg_v4_InstrumentProfileCustomFields_setDateField() | |
| `dxfg_InstrumentProfileCustomFields_setField` | dxfg_v4_InstrumentProfileCustomFields_setField() | |
| `dxfg_InstrumentProfileCustomFields_setNumericField` | dxfg_v4_InstrumentProfileCustomFields_setNumericField() | |
| `dxfg_InstrumentProfileField_formatDate` | dxfg_v4_InstrumentProfileField_formatDate() | |
| `dxfg_InstrumentProfileField_formatNumber` | dxfg_v4_InstrumentProfileField_formatNumber() | |
| `dxfg_InstrumentProfileField_parseDate` | dxfg_v4_InstrumentProfileField_parseDate() | |
| `dxfg_InstrumentProfileField_parseNumber` | dxfg_v4_InstrumentProfileField_parseNumber() | |
| `dxfg_InstrumentProfileReader_getLastModified` | dxfg_v4_InstrumentProfileReader_getLastModified() | |
| `dxfg_InstrumentProfileReader_new` | dxfg_v4_InstrumentProfileReader_new() | |
| `dxfg_InstrumentProfileReader_read` | dxfg_v4_InstrumentProfileReader_readAsHandles() | another overload than dxfg_v4_InstrumentProfileReader_read() |
| `dxfg_InstrumentProfileReader_read2` | dxfg_v4_InstrumentProfileReader_readWithAddressAsHandles() | another overload than dxfg_v4_InstrumentProfileReader_read() |
| `dxfg_InstrumentProfileReader_read3` | dxfg_v4_InstrumentProfileReader_read() | |
| `dxfg_InstrumentProfileReader_read4` | dxfg_v4_InstrumentProfileReader_readWithAddress() | another overload than dxfg_v4_InstrumentProfileReader_read() |
| `dxfg_InstrumentProfileReader_read5` | dxfg_v4_InstrumentProfileReader_read() | |
| `dxfg_InstrumentProfileReader_read6` | dxfg_v4_InstrumentProfileReader_readWithAddress() | another overload than dxfg_v4_InstrumentProfileReader_read() |
| `dxfg_InstrumentProfileReader_readCompressed` | dxfg_v4_InstrumentProfileReader_readCompressedAsHandles() | another overload than dxfg_v4_InstrumentProfileReader_readCompressed() |
| `dxfg_InstrumentProfileReader_readCompressed2` | dxfg_v4_InstrumentProfileReader_readCompressed() | |
| `dxfg_InstrumentProfileReader_readCompressed3` | dxfg_v4_InstrumentProfileReader_readCompressed() | |
| `dxfg_InstrumentProfileReader_readFromFile` | dxfg_v4_InstrumentProfileReader_readFromFileAsHandles() | another overload than dxfg_v4_InstrumentProfileReader_readFromFile() |
| `dxfg_InstrumentProfileReader_readFromFile2` | dxfg_v4_InstrumentProfileReader_readFromFileWithUserAndPasswordAsHandles() | another overload than dxfg_v4_InstrumentProfileReader_readFromFile() |
| `dxfg_InstrumentProfileReader_readFromFile3` | dxfg_v4_InstrumentProfileReader_readFromFileWithTokenAsHandles() | another overload than dxfg_v4_InstrumentProfileReader_readFromFile() |
| `dxfg_InstrumentProfileReader_readFromFile4` | dxfg_v4_InstrumentProfileReader_readFromFile() | |
| `dxfg_InstrumentProfileReader_readFromFile5` | dxfg_v4_InstrumentProfileReader_readFromFileWithUserAndPassword() | another overload than dxfg_v4_InstrumentProfileReader_readFromFile() |
| `dxfg_InstrumentProfileReader_readFromFile6` | dxfg_v4_InstrumentProfileReader_readFromFileWithToken() | another overload than dxfg_v4_InstrumentProfileReader_readFromFile() |
| `dxfg_InstrumentProfileReader_readFromFile7` | dxfg_v4_InstrumentProfileReader_readFromFile() | |
| `dxfg_InstrumentProfileReader_readFromFile8` | dxfg_v4_InstrumentProfileReader_readFromFileWithUserAndPassword() | another overload than dxfg_v4_InstrumentProfileReader_readFromFile() |
| `dxfg_InstrumentProfileReader_readFromFile9` | dxfg_v4_InstrumentProfileReader_readFromFileWithToken() | another overload than dxfg_v4_InstrumentProfileReader_readFromFile() |
| `dxfg_InstrumentProfileReader_resolveSourceURL` | dxfg_v4_InstrumentProfileReader_resolveSourceURL() | |
| `dxfg_InstrumentProfileReader_wasComplete` | dxfg_v4_InstrumentProfileReader_wasComplete() | |
| `dxfg_InstrumentProfileUpdateListener_new` | dxfg_v4_InstrumentProfileUpdateListener_new() | |
| `dxfg_InstrumentProfile_getAdditionalUnderlyings` | dxfg_v4_InstrumentProfile_getAdditionalUnderlyings() | |
| `dxfg_InstrumentProfile_getBaseCurrency` | dxfg_v4_InstrumentProfile_getBaseCurrency() | |
| `dxfg_InstrumentProfile_getCFI` | dxfg_v4_InstrumentProfile_getCFI() | |
| `dxfg_InstrumentProfile_getCUSIP` | dxfg_v4_InstrumentProfile_getCUSIP() | |
| `dxfg_InstrumentProfile_getCountry` | dxfg_v4_InstrumentProfile_getCountry() | |
| `dxfg_InstrumentProfile_getCurrency` | dxfg_v4_InstrumentProfile_getCurrency() | |
| `dxfg_InstrumentProfile_getDateField` | dxfg_v4_InstrumentProfile_getDateField() | |
| `dxfg_InstrumentProfile_getDescription` | dxfg_v4_InstrumentProfile_getDescription() | |
| `dxfg_InstrumentProfile_getExchangeData` | dxfg_v4_InstrumentProfile_getExchangeData() | |
| `dxfg_InstrumentProfile_getExchanges` | dxfg_v4_InstrumentProfile_getExchanges() | |
| `dxfg_InstrumentProfile_getExpiration` | dxfg_v4_InstrumentProfile_getExpiration() | |
| `dxfg_InstrumentProfile_getExpirationStyle` | dxfg_v4_InstrumentProfile_getExpirationStyle() | |
| `dxfg_InstrumentProfile_getField` | dxfg_v4_InstrumentProfile_getField() | |
| `dxfg_InstrumentProfile_getICB` | dxfg_v4_InstrumentProfile_getICB() | |
| `dxfg_InstrumentProfile_getISIN` | dxfg_v4_InstrumentProfile_getISIN() | |
| `dxfg_InstrumentProfile_getLastTrade` | dxfg_v4_InstrumentProfile_getLastTrade() | |
| `dxfg_InstrumentProfile_getLocalDescription` | dxfg_v4_InstrumentProfile_getLocalDescription() | |
| `dxfg_InstrumentProfile_getLocalSymbol` | dxfg_v4_InstrumentProfile_getLocalSymbol() | |
| `dxfg_InstrumentProfile_getMMY` | dxfg_v4_InstrumentProfile_getMMY() | |
| `dxfg_InstrumentProfile_getMultiplier` | dxfg_v4_InstrumentProfile_getMultiplier() | |
| `dxfg_InstrumentProfile_getNonEmptyCustomFieldNames` | dxfg_v4_InstrumentProfile_getNonEmptyCustomFieldNames() | |
| `dxfg_InstrumentProfile_getNumericField` | dxfg_v4_InstrumentProfile_getNumericField() | |
| `dxfg_InstrumentProfile_getOPOL` | dxfg_v4_InstrumentProfile_getOPOL() | |
| `dxfg_InstrumentProfile_getOptionType` | dxfg_v4_InstrumentProfile_getOptionType() | |
| `dxfg_InstrumentProfile_getPriceIncrements` | dxfg_v4_InstrumentProfile_getPriceIncrements() | |
| `dxfg_InstrumentProfile_getProduct` | dxfg_v4_InstrumentProfile_getProduct() | |
| `dxfg_InstrumentProfile_getSEDOL` | dxfg_v4_InstrumentProfile_getSEDOL() | |
| `dxfg_InstrumentProfile_getSIC` | dxfg_v4_InstrumentProfile_getSIC() | |
| `dxfg_InstrumentProfile_getSPC` | dxfg_v4_InstrumentProfile_getSPC() | |
| `dxfg_InstrumentProfile_getSettlementStyle` | dxfg_v4_InstrumentProfile_getSettlementStyle() | |
| `dxfg_InstrumentProfile_getStrike` | dxfg_v4_InstrumentProfile_getStrike() | |
| `dxfg_InstrumentProfile_getSymbol` | dxfg_v4_InstrumentProfile_getSymbol() | |
| `dxfg_InstrumentProfile_getTradingHours` | dxfg_v4_InstrumentProfile_getTradingHours() | |
| `dxfg_InstrumentProfile_getType` | dxfg_v4_InstrumentProfile_getType() | |
| `dxfg_InstrumentProfile_getUnderlying` | dxfg_v4_InstrumentProfile_getUnderlying() | |
| `dxfg_InstrumentProfile_new` | dxfg_v4_InstrumentProfile_new() | |
| `dxfg_InstrumentProfile_new2` | dxfg_v4_InstrumentProfile_newCopy() | another overload than dxfg_v4_InstrumentProfile_new() |
| `dxfg_InstrumentProfile_release` | dxfg_v4_InstrumentProfile_release() | |
| `dxfg_InstrumentProfile_setAdditionalUnderlyings` | dxfg_v4_InstrumentProfile_setAdditionalUnderlyings() | |
| `dxfg_InstrumentProfile_setBaseCurrency` | dxfg_v4_InstrumentProfile_setBaseCurrency() | |
| `dxfg_InstrumentProfile_setCFI` | dxfg_v4_InstrumentProfile_setCFI() | |
| `dxfg_InstrumentProfile_setCUSIP` | dxfg_v4_InstrumentProfile_setCUSIP() | |
| `dxfg_InstrumentProfile_setCountry` | dxfg_v4_InstrumentProfile_setCountry() | |
| `dxfg_InstrumentProfile_setCurrency` | dxfg_v4_InstrumentProfile_setCurrency() | |
| `dxfg_InstrumentProfile_setDateField` | dxfg_v4_InstrumentProfile_setDateField() | |
| `dxfg_InstrumentProfile_setDescription` | dxfg_v4_InstrumentProfile_setDescription() | |
| `dxfg_InstrumentProfile_setExchangeData` | dxfg_v4_InstrumentProfile_setExchangeData() | |
| `dxfg_InstrumentProfile_setExchanges` | dxfg_v4_InstrumentProfile_setExchanges() | |
| `dxfg_InstrumentProfile_setExpiration` | dxfg_v4_InstrumentProfile_setExpiration() | |
| `dxfg_InstrumentProfile_setExpirationStyle` | dxfg_v4_InstrumentProfile_setExpirationStyle() | |
| `dxfg_InstrumentProfile_setField` | dxfg_v4_InstrumentProfile_setField() | |
| `dxfg_InstrumentProfile_setICB` | dxfg_v4_InstrumentProfile_setICB() | |
| `dxfg_InstrumentProfile_setISIN` | dxfg_v4_InstrumentProfile_setISIN() | |
| `dxfg_InstrumentProfile_setLastTrade` | dxfg_v4_InstrumentProfile_setLastTrade() | |
| `dxfg_InstrumentProfile_setLocalDescription` | dxfg_v4_InstrumentProfile_setLocalDescription() | |
| `dxfg_InstrumentProfile_setLocalSymbol` | dxfg_v4_InstrumentProfile_setLocalSymbol() | |
| `dxfg_InstrumentProfile_setMMY` | dxfg_v4_InstrumentProfile_setMMY() | |
| `dxfg_InstrumentProfile_setMultiplier` | dxfg_v4_InstrumentProfile_setMultiplier() | |
| `dxfg_InstrumentProfile_setNumericField` | dxfg_v4_InstrumentProfile_setNumericField() | |
| `dxfg_InstrumentProfile_setOPOL` | dxfg_v4_InstrumentProfile_setOPOL() | |
| `dxfg_InstrumentProfile_setOptionType` | dxfg_v4_InstrumentProfile_setOptionType() | |
| `dxfg_InstrumentProfile_setPriceIncrements` | dxfg_v4_InstrumentProfile_setPriceIncrements() | |
| `dxfg_InstrumentProfile_setProduct` | dxfg_v4_InstrumentProfile_setProduct() | |
| `dxfg_InstrumentProfile_setSEDOL` | dxfg_v4_InstrumentProfile_setSEDOL() | |
| `dxfg_InstrumentProfile_setSIC` | dxfg_v4_InstrumentProfile_setSIC() | |
| `dxfg_InstrumentProfile_setSPC` | dxfg_v4_InstrumentProfile_setSPC() | |
| `dxfg_InstrumentProfile_setSettlementStyle` | dxfg_v4_InstrumentProfile_setSettlementStyle() | |
| `dxfg_InstrumentProfile_setStrike` | dxfg_v4_InstrumentProfile_setStrike() | |
| `dxfg_InstrumentProfile_setSymbol` | dxfg_v4_InstrumentProfile_setSymbol() | |
| `dxfg_InstrumentProfile_setTradingHours` | dxfg_v4_InstrumentProfile_setTradingHours() | |
| `dxfg_InstrumentProfile_setType` | dxfg_v4_InstrumentProfile_setType() | |
| `dxfg_InstrumentProfile_setUnderlying` | dxfg_v4_InstrumentProfile_setUnderlying() | |
| `dxfg_IpfPropertyChangeListener_new` | dxfg_v4_IpfPropertyChangeListener_new() | |
| `dxfg_Iterable_InstrumentProfile_hasNext` | dxfg_v4_Iterable_InstrumentProfile_hasNext() | |
| `dxfg_Iterable_InstrumentProfile_next` | dxfg_v4_Iterable_InstrumentProfile_nextHandle() | another overload than dxfg_v4_Iterable_InstrumentProfile_next() |
| `dxfg_Iterable_InstrumentProfile_next2` | dxfg_v4_Iterable_InstrumentProfile_next() | |
| `dxfg_instrument_profile2_list_free` | dxfg_v4_instrument_profile_data_list_release() | |
| `dxfg_instrument_profile_free` | dxfg_v4_instrument_profile_data_release() | |
| `dxfg_instrument_profiles_array_free` | dxfg_v4_instrument_profile_data_list_release() | |

### dxfg_javac.h

| Function of 3.x | Function of 4.0.0 | Note |
| --- | --- | --- |
| `dxfg_AuthToken_createBasicToken` | dxfg_v4_AuthToken_createBasicToken() | |
| `dxfg_AuthToken_createBasicToken2` | dxfg_v4_AuthToken_createBasicTokenWithUserAndPassword() | another overload than dxfg_v4_AuthToken_createBasicToken() |
| `dxfg_AuthToken_createBasicTokenOrNull` | dxfg_v4_AuthToken_createBasicTokenOrNull() | |
| `dxfg_AuthToken_createBearerToken` | dxfg_v4_AuthToken_createBearerToken() | |
| `dxfg_AuthToken_createBearerTokenOrNull` | dxfg_v4_AuthToken_createBearerTokenOrNull() | |
| `dxfg_AuthToken_createCustomToken` | dxfg_v4_AuthToken_createCustomToken() | |
| `dxfg_AuthToken_getHttpAuthorization` | dxfg_v4_AuthToken_getHttpAuthorization() | |
| `dxfg_AuthToken_getPassword` | dxfg_v4_AuthToken_getPassword() | |
| `dxfg_AuthToken_getScheme` | dxfg_v4_AuthToken_getScheme() | |
| `dxfg_AuthToken_getUser` | dxfg_v4_AuthToken_getUser() | |
| `dxfg_AuthToken_getValue` | dxfg_v4_AuthToken_getValue() | |
| `dxfg_AuthToken_valueOf` | dxfg_v4_AuthToken_valueOf() | |
| `dxfg_ByteArrayInputStream_new` | dxfg_v4_ByteArrayInputStream_new() | |
| `dxfg_CList_JavaObjectHandler_release` | dxfg_v4_java_object_handler_list_release() | |
| `dxfg_CList_String_release` | dxfg_v4_string_list_release() | |
| `dxfg_Comparable_compareTo` | dxfg_v4_Comparable_compareTo() | |
| `dxfg_ExecutorBaseOnConcurrentLinkedQueue_new` | dxfg_v4_ExecutorBaseOnConcurrentLinkedQueue_new() | |
| `dxfg_ExecutorBaseOnConcurrentLinkedQueue_processAllPendingTasks` | dxfg_v4_ExecutorBaseOnConcurrentLinkedQueue_processAllPendingTasks() | |
| `dxfg_Executors_newFixedThreadPool` | dxfg_v4_Executors_newFixedThreadPool() | |
| `dxfg_Executors_newScheduledThreadPool` | dxfg_v4_Executors_newScheduledThreadPool() | |
| `dxfg_JavaObjectHandler_array_release` | dxfg_v4_JavaObjectHandler_array_release() | |
| `dxfg_JavaObjectHandler_clone` | dxfg_v4_JavaObjectHandler_clone() | |
| `dxfg_JavaObjectHandler_release` | dxfg_v4_JavaObjectHandler_release() | |
| `dxfg_NativeListener_deactivate` | dxfg_v4_NativeListener_deactivate() | |
| `dxfg_Object_equals` | dxfg_v4_Object_equals() | |
| `dxfg_Object_finalize` | dxfg_v4_Object_finalize() | |
| `dxfg_Object_hashCode` | dxfg_v4_Object_hashCode() | |
| `dxfg_Object_new` | dxfg_v4_Object_new() | |
| `dxfg_Object_toString` | dxfg_v4_Object_toString() | |
| `dxfg_String_release` | dxfg_v4_String_release() | |
| `dxfg_TimeFormat_DEFAULT` | dxfg_v4_TimeFormat_DEFAULT() | |
| `dxfg_TimeFormat_GMT` | dxfg_v4_TimeFormat_GMT() | |
| `dxfg_TimeFormat_asFullIso` | dxfg_v4_TimeFormat_asFullIso() | |
| `dxfg_TimeFormat_format` | dxfg_v4_TimeFormat_format() | |
| `dxfg_TimeFormat_getInstance` | dxfg_v4_TimeFormat_getInstance() | |
| `dxfg_TimeFormat_getTimeZone` | dxfg_v4_TimeFormat_getTimeZone() | |
| `dxfg_TimeFormat_parse` | dxfg_v4_TimeFormat_parse() | |
| `dxfg_TimeFormat_withMillis` | dxfg_v4_TimeFormat_withMillis() | |
| `dxfg_TimeFormat_withTimeZone` | dxfg_v4_TimeFormat_withTimeZone() | |
| `dxfg_TimePeriod_UNLIMITED` | dxfg_v4_TimePeriod_UNLIMITED() | |
| `dxfg_TimePeriod_ZERO` | dxfg_v4_TimePeriod_ZERO() | |
| `dxfg_TimePeriod_getNanos` | dxfg_v4_TimePeriod_getNanos() | |
| `dxfg_TimePeriod_getSeconds` | dxfg_v4_TimePeriod_getSeconds() | |
| `dxfg_TimePeriod_getTime` | dxfg_v4_TimePeriod_getTime() | |
| `dxfg_TimePeriod_valueOf` | dxfg_v4_TimePeriod_valueOf() | |
| `dxfg_TimePeriod_valueOf2` | dxfg_v4_TimePeriod_valueOfString() | another overload than dxfg_v4_TimePeriod_valueOf() |
| `dxfg_TimeZone_getDSTSavings` | dxfg_v4_TimeZone_getDSTSavings() | |
| `dxfg_TimeZone_getDefault` | dxfg_v4_TimeZone_getDefault() | |
| `dxfg_TimeZone_getDisplayName` | dxfg_v4_TimeZone_getDisplayName() | |
| `dxfg_TimeZone_getDisplayName2` | dxfg_v4_TimeZone_getDisplayNameWithStyle() | another overload than dxfg_v4_TimeZone_getDisplayName() |
| `dxfg_TimeZone_getID` | dxfg_v4_TimeZone_getID() | |
| `dxfg_TimeZone_getOffset` | dxfg_v4_TimeZone_getOffset() | |
| `dxfg_TimeZone_getOffset2` | dxfg_v4_TimeZone_getOffsetByCalendarFields() | another overload than dxfg_v4_TimeZone_getOffset() |
| `dxfg_TimeZone_getRawOffset` | dxfg_v4_TimeZone_getRawOffset() | |
| `dxfg_TimeZone_getTimeZone` | dxfg_v4_TimeZone_getTimeZone() | |
| `dxfg_TimeZone_hasSameRules` | dxfg_v4_TimeZone_hasSameRules() | |
| `dxfg_TimeZone_inDaylightTime` | dxfg_v4_TimeZone_inDaylightTime() | |
| `dxfg_TimeZone_observesDaylightTime` | dxfg_v4_TimeZone_observesDaylightTime() | |
| `dxfg_TimeZone_setID` | dxfg_v4_TimeZone_setID() | |
| `dxfg_TimeZone_setRawOffset` | dxfg_v4_TimeZone_setRawOffset() | |
| `dxfg_TimeZone_useDaylightTime` | dxfg_v4_TimeZone_useDaylightTime() | |
| `dxfg_gc` | dxfg_v4_gc() | |
| `dxfg_throw_exception` | dxfg_v4_throw_exception() | |

### dxfg_logging.h

| Function of 3.x | Function of 4.0.0 | Note |
| --- | --- | --- |
| `dxfg_logging_listener_new` | dxfg_v4_logging_listener_new() | |
| `dxfg_logging_set_err_level` | dxfg_v4_logging_set_err_level() | |
| `dxfg_logging_set_listener` | dxfg_v4_logging_set_listener() | |
| `dxfg_logging_set_log_level` | dxfg_v4_logging_set_log_level() | |

### dxfg_ondemand.h

| Function of 3.x | Function of 4.0.0 | Note |
| --- | --- | --- |
| `dxfg_OnDemandService_getEndpoint` | dxfg_v4_OnDemandService_getEndpoint() | |
| `dxfg_OnDemandService_getInstance` | dxfg_v4_OnDemandService_getInstance() | |
| `dxfg_OnDemandService_getInstance2` | dxfg_v4_OnDemandService_getInstanceByEndpoint() | another overload than dxfg_v4_OnDemandService_getInstance() |
| `dxfg_OnDemandService_getSpeed` | dxfg_v4_OnDemandService_getSpeed() | |
| `dxfg_OnDemandService_getTime` | dxfg_v4_OnDemandService_getTime() | |
| `dxfg_OnDemandService_isClear` | dxfg_v4_OnDemandService_isClear() | |
| `dxfg_OnDemandService_isReplay` | dxfg_v4_OnDemandService_isReplay() | |
| `dxfg_OnDemandService_isReplaySupported` | dxfg_v4_OnDemandService_isReplaySupported() | |
| `dxfg_OnDemandService_pause` | dxfg_v4_OnDemandService_pause() | |
| `dxfg_OnDemandService_replay` | dxfg_v4_OnDemandService_replay() | |
| `dxfg_OnDemandService_replay2` | dxfg_v4_OnDemandService_replayWithSpeed() | another overload than dxfg_v4_OnDemandService_replay() |
| `dxfg_OnDemandService_setSpeed` | dxfg_v4_OnDemandService_setSpeed() | |
| `dxfg_OnDemandService_stopAndClear` | dxfg_v4_OnDemandService_stopAndClear() | |
| `dxfg_OnDemandService_stopAndResume` | dxfg_v4_OnDemandService_stopAndResume() | |

### dxfg_orcs.h

| Function of 3.x | Function of 4.0.0 | Note |
| --- | --- | --- |
| `dxfg_AuthOrderSource_getByIds` | dxfg_v4_AuthOrderSource_getByIds() | |
| `dxfg_AuthOrderSource_getByOrderSources` | dxfg_v4_AuthOrderSource_getByOrderSources() | |
| `dxfg_PriceLevelChecker_validate` | dxfg_v4_PriceLevelChecker_validate() | |
| `dxfg_PriceLevelService_close` | dxfg_v4_PriceLevelService_close() | |
| `dxfg_PriceLevelService_getAuthOrderSource` | dxfg_v4_PriceLevelService_getAuthOrderSource() | |
| `dxfg_PriceLevelService_getOrders` | dxfg_v4_PriceLevelService_getOrdersWithCaller() | another overload than dxfg_v4_PriceLevelService_getOrders() |
| `dxfg_PriceLevelService_getOrders2` | dxfg_v4_PriceLevelService_getOrders() | |
| `dxfg_PriceLevelService_getQuotes` | dxfg_v4_PriceLevelService_getQuotesWithCaller() | another overload than dxfg_v4_PriceLevelService_getQuotes() |
| `dxfg_PriceLevelService_getQuotes2` | dxfg_v4_PriceLevelService_getQuotes() | |
| `dxfg_PriceLevelService_new` | dxfg_v4_PriceLevelService_new() | |
| `dxfg_symbols_by_order_source_id_map_entry_list_free` | dxfg_v4_symbols_by_order_source_id_map_entry_list_release() | |
| `dxfg_symbols_by_order_source_map_entry_list_free` | dxfg_v4_symbols_by_order_source_map_entry_list_release() | |

### dxfg_publisher.h

| Function of 3.x | Function of 4.0.0 | Note |
| --- | --- | --- |
| `dxfg_DXPublisher_getInstance` | dxfg_v4_DXPublisher_getInstance() | |
| `dxfg_DXPublisher_getSubscription` | dxfg_v4_DXPublisher_getSubscription() | |
| `dxfg_DXPublisher_publishEvents` | dxfg_v4_DXPublisher_publishEvents() | |
| `dxfg_ObservableSubscription_addChangeListener` | dxfg_v4_ObservableSubscription_addChangeListener() | |
| `dxfg_ObservableSubscription_containsEventType` | dxfg_v4_ObservableSubscription_containsEventType() | |
| `dxfg_ObservableSubscription_getEventTypes` | dxfg_v4_ObservableSubscription_getEventTypes() | |
| `dxfg_ObservableSubscription_isClosed` | dxfg_v4_ObservableSubscription_isClosed() | |
| `dxfg_ObservableSubscription_removeChangeListener` | dxfg_v4_ObservableSubscription_removeChangeListener() | |

### dxfg_qds.h

| Function of 3.x | Function of 4.0.0 | Note |
| --- | --- | --- |
| `dxfg_Tools_main` | dxfg_v4_Tools_main() | |
| `dxfg_Tools_parseSymbols` | dxfg_v4_Tools_parseSymbols() | |

### dxfg_schedule.h

| Function of 3.x | Function of 4.0.0 | Note |
| --- | --- | --- |
| `dxfg_DayFilter_getInstance` | dxfg_v4_DayFilter_getInstance() | |
| `dxfg_DayFilter_new` | dxfg_v4_DayFilter_new() | |
| `dxfg_Day_containsTime` | dxfg_v4_Day_containsTime() | |
| `dxfg_Day_equals` | dxfg_v4_Day_equals() | |
| `dxfg_Day_findFirstSession` | dxfg_v4_Day_findFirstSession() | |
| `dxfg_Day_findLastSession` | dxfg_v4_Day_findLastSession() | |
| `dxfg_Day_findNextDay` | dxfg_v4_Day_findNextDay() | |
| `dxfg_Day_findPrevDay` | dxfg_v4_Day_findPrevDay() | |
| `dxfg_Day_getDayId` | dxfg_v4_Day_getDayId() | |
| `dxfg_Day_getDayOfMonth` | dxfg_v4_Day_getDayOfMonth() | |
| `dxfg_Day_getDayOfWeek` | dxfg_v4_Day_getDayOfWeek() | |
| `dxfg_Day_getEndTime` | dxfg_v4_Day_getEndTime() | |
| `dxfg_Day_getFirstSession` | dxfg_v4_Day_getFirstSession() | |
| `dxfg_Day_getLastSession` | dxfg_v4_Day_getLastSession() | |
| `dxfg_Day_getMonthOfYear` | dxfg_v4_Day_getMonthOfYear() | |
| `dxfg_Day_getNextDay` | dxfg_v4_Day_getNextDay() | |
| `dxfg_Day_getPrevDay` | dxfg_v4_Day_getPrevDay() | |
| `dxfg_Day_getResetTime` | dxfg_v4_Day_getResetTime() | |
| `dxfg_Day_getSchedule` | dxfg_v4_Day_getSchedule() | |
| `dxfg_Day_getSessionByTime` | dxfg_v4_Day_getSessionByTime() | |
| `dxfg_Day_getSessions` | dxfg_v4_Day_getSessions() | |
| `dxfg_Day_getStartTime` | dxfg_v4_Day_getStartTime() | |
| `dxfg_Day_getYear` | dxfg_v4_Day_getYear() | |
| `dxfg_Day_getYearMonthDay` | dxfg_v4_Day_getYearMonthDay() | |
| `dxfg_Day_hashCode` | dxfg_v4_Day_hashCode() | |
| `dxfg_Day_isHoliday` | dxfg_v4_Day_isHoliday() | |
| `dxfg_Day_isShortDay` | dxfg_v4_Day_isShortDay() | |
| `dxfg_Day_isTrading` | dxfg_v4_Day_isTrading() | |
| `dxfg_Day_release` | dxfg_v4_Day_release() | |
| `dxfg_Day_toString` | dxfg_v4_Day_toString() | |
| `dxfg_Schedule_downloadDefaults` | dxfg_v4_Schedule_downloadDefaults() | |
| `dxfg_Schedule_findNearestSessionByTime` | dxfg_v4_Schedule_findNearestSessionByTime() | |
| `dxfg_Schedule_getDayById` | dxfg_v4_Schedule_getDayById() | |
| `dxfg_Schedule_getDayByTime` | dxfg_v4_Schedule_getDayByTime() | |
| `dxfg_Schedule_getDayByYearMonthDay` | dxfg_v4_Schedule_getDayByYearMonthDay() | |
| `dxfg_Schedule_getDefinition` | dxfg_v4_Schedule_getDefinition() | |
| `dxfg_Schedule_getInstance` | dxfg_v4_Schedule_getInstanceByProfileHandle() | another overload than dxfg_v4_Schedule_getInstance() |
| `dxfg_Schedule_getInstance2` | dxfg_v4_Schedule_getInstanceByDefinition() | another overload than dxfg_v4_Schedule_getInstance() |
| `dxfg_Schedule_getInstance3` | dxfg_v4_Schedule_getInstanceByProfileHandleWithVenue() | another overload than dxfg_v4_Schedule_getInstance() |
| `dxfg_Schedule_getInstance4` | dxfg_v4_Schedule_getInstance() | |
| `dxfg_Schedule_getInstance5` | dxfg_v4_Schedule_getInstanceWithVenue() | another overload than dxfg_v4_Schedule_getInstance() |
| `dxfg_Schedule_getName` | dxfg_v4_Schedule_getName() | |
| `dxfg_Schedule_getNearestSessionByTime` | dxfg_v4_Schedule_getNearestSessionByTime() | |
| `dxfg_Schedule_getSessionByTime` | dxfg_v4_Schedule_getSessionByTime() | |
| `dxfg_Schedule_getTimeZone` | dxfg_v4_Schedule_getTimeZone() | |
| `dxfg_Schedule_getTimeZone_getID` | dxfg_v4_Schedule_getTimeZone_getID() | |
| `dxfg_Schedule_getTradingVenues` | dxfg_v4_Schedule_getTradingVenuesByProfileHandle() | another overload than dxfg_v4_Schedule_getTradingVenues() |
| `dxfg_Schedule_getTradingVenues2` | dxfg_v4_Schedule_getTradingVenues() | |
| `dxfg_Schedule_setDefaults` | dxfg_v4_Schedule_setDefaults() | |
| `dxfg_SessionFilter_getInstance` | dxfg_v4_SessionFilter_getInstance() | |
| `dxfg_SessionFilter_new` | dxfg_v4_SessionFilter_new() | |
| `dxfg_SessionList_wrapper_release` | dxfg_v4_session_list_wrapper_release() | |
| `dxfg_Session_containsTime` | dxfg_v4_Session_containsTime() | |
| `dxfg_Session_equals` | dxfg_v4_Session_equals() | |
| `dxfg_Session_findNextSession` | dxfg_v4_Session_findNextSession() | |
| `dxfg_Session_findPrevSession` | dxfg_v4_Session_findPrevSession() | |
| `dxfg_Session_getDay` | dxfg_v4_Session_getDay() | |
| `dxfg_Session_getEndTime` | dxfg_v4_Session_getEndTime() | |
| `dxfg_Session_getNextSession` | dxfg_v4_Session_getNextSession() | |
| `dxfg_Session_getPrevSession` | dxfg_v4_Session_getPrevSession() | |
| `dxfg_Session_getStartTime` | dxfg_v4_Session_getStartTime() | |
| `dxfg_Session_getType` | dxfg_v4_Session_getType() | |
| `dxfg_Session_hashCode` | dxfg_v4_Session_hashCode() | |
| `dxfg_Session_isEmpty` | dxfg_v4_Session_isEmpty() | |
| `dxfg_Session_isTrading` | dxfg_v4_Session_isTrading() | |
| `dxfg_Session_release` | dxfg_v4_Session_release() | |
| `dxfg_Session_toString` | dxfg_v4_Session_toString() | |

### dxfg_subscription_controller.h

| Function of 3.x | Function of 4.0.0 | Note |
| --- | --- | --- |
| `dxfg_SubscriptionController_attach` | dxfg_v4_SubscriptionController_attach() | |
| `dxfg_SubscriptionController_detach` | dxfg_v4_SubscriptionController_detach() | |
| `dxfg_SubscriptionController_getAggregationPeriod` | dxfg_v4_SubscriptionController_getAggregationPeriod() | |
| `dxfg_SubscriptionController_getAggregationPeriodMillis` | dxfg_v4_SubscriptionController_getAggregationPeriodMillis() | |
| `dxfg_SubscriptionController_getEventsBatchLimit` | dxfg_v4_SubscriptionController_getEventsBatchLimit() | |
| `dxfg_SubscriptionController_getExecutor` | dxfg_v4_SubscriptionController_getExecutor() | |
| `dxfg_SubscriptionController_setAggregationPeriod` | dxfg_v4_SubscriptionController_setAggregationPeriod() | |
| `dxfg_SubscriptionController_setAggregationPeriodMillis` | dxfg_v4_SubscriptionController_setAggregationPeriodMillis() | |
| `dxfg_SubscriptionController_setEventsBatchLimit` | dxfg_v4_SubscriptionController_setEventsBatchLimit() | |
| `dxfg_SubscriptionController_setExecutor` | dxfg_v4_SubscriptionController_setExecutor() | |

### dxfg_subscription.h

| Function of 3.x | Function of 4.0.0 | Note |
| --- | --- | --- |
| `dxfg_DXFeedEventListener_new` | dxfg_v4_DXFeedEventListener_new() | |
| `dxfg_DXFeedSubscription_addChangeListener` | dxfg_v4_DXFeedSubscription_addChangeListener() | |
| `dxfg_DXFeedSubscription_addEventListener` | dxfg_v4_DXFeedSubscription_addEventListener() | |
| `dxfg_DXFeedSubscription_addSymbol` | dxfg_v4_DXFeedSubscription_addSymbol() | |
| `dxfg_DXFeedSubscription_addSymbols` | dxfg_v4_DXFeedSubscription_addSymbols() | |
| `dxfg_DXFeedSubscription_attach` | dxfg_v4_DXFeedSubscription_attach() | |
| `dxfg_DXFeedSubscription_clear` | dxfg_v4_DXFeedSubscription_clear() | |
| `dxfg_DXFeedSubscription_close` | dxfg_v4_DXFeedSubscription_close() | |
| `dxfg_DXFeedSubscription_containsEventType` | dxfg_v4_DXFeedSubscription_containsEventType() | |
| `dxfg_DXFeedSubscription_detach` | dxfg_v4_DXFeedSubscription_detach() | |
| `dxfg_DXFeedSubscription_getAggregationPeriod` | dxfg_v4_DXFeedSubscription_getAggregationPeriod() | |
| `dxfg_DXFeedSubscription_getAggregationPeriodInfo` | dxfg_v4_DXFeedSubscription_getAggregationPeriodInfo() | |
| `dxfg_DXFeedSubscription_getAggregationPeriodMillis` | dxfg_v4_DXFeedSubscription_getAggregationPeriodMillis() | |
| `dxfg_DXFeedSubscription_getDecoratedSymbols` | dxfg_v4_DXFeedSubscription_getDecoratedSymbols() | |
| `dxfg_DXFeedSubscription_getEventTypes` | dxfg_v4_DXFeedSubscription_getEventTypes() | |
| `dxfg_DXFeedSubscription_getEventsBatchLimit` | dxfg_v4_DXFeedSubscription_getEventsBatchLimit() | |
| `dxfg_DXFeedSubscription_getExecutor` | dxfg_v4_DXFeedSubscription_getExecutor() | |
| `dxfg_DXFeedSubscription_getSubscriptionController` | dxfg_v4_DXFeedSubscription_getSubscriptionController() | |
| `dxfg_DXFeedSubscription_getSymbols` | dxfg_v4_DXFeedSubscription_getSymbols() | |
| `dxfg_DXFeedSubscription_getTotalDroppedEvents` | dxfg_v4_DXFeedSubscription_getTotalDroppedEvents() | |
| `dxfg_DXFeedSubscription_isClosed` | dxfg_v4_DXFeedSubscription_isClosed() | |
| `dxfg_DXFeedSubscription_new` | dxfg_v4_DXFeedSubscription_new() | |
| `dxfg_DXFeedSubscription_new2` | dxfg_v4_DXFeedSubscription_newWithEventTypes() | another overload than dxfg_v4_DXFeedSubscription_new() |
| `dxfg_DXFeedSubscription_removeChangeListener` | dxfg_v4_DXFeedSubscription_removeChangeListener() | |
| `dxfg_DXFeedSubscription_removeEventListener` | dxfg_v4_DXFeedSubscription_removeEventListener() | |
| `dxfg_DXFeedSubscription_removeSymbol` | dxfg_v4_DXFeedSubscription_removeSymbol() | |
| `dxfg_DXFeedSubscription_removeSymbols` | dxfg_v4_DXFeedSubscription_removeSymbols() | |
| `dxfg_DXFeedSubscription_setAggregationPeriod` | dxfg_v4_DXFeedSubscription_setAggregationPeriod() | |
| `dxfg_DXFeedSubscription_setAggregationPeriodMillis` | dxfg_v4_DXFeedSubscription_setAggregationPeriodMillis() | |
| `dxfg_DXFeedSubscription_setEventsBatchLimit` | dxfg_v4_DXFeedSubscription_setEventsBatchLimit() | |
| `dxfg_DXFeedSubscription_setExecutor` | dxfg_v4_DXFeedSubscription_setExecutor() | |
| `dxfg_DXFeedSubscription_setSymbol` | dxfg_v4_DXFeedSubscription_setSymbol() | |
| `dxfg_DXFeedSubscription_setSymbols` | dxfg_v4_DXFeedSubscription_setSymbols() | |

### dxfg_system.h

| Function of 3.x | Function of 4.0.0 | Note |
| --- | --- | --- |
| `dxfg_system_close_all_and_await_termination` | dxfg_v4_system_close_all_and_await_termination() | |
| `dxfg_system_get_property` | dxfg_v4_system_get_property() | |
| `dxfg_system_release_property` | dxfg_v4_system_release_property() | |
| `dxfg_system_set_property` | dxfg_v4_system_set_property() | |

### dxfg_v4_endpoint.h

| Function of 3.x | Function of 4.0.0 | Note |
| --- | --- | --- |
| `dxfg_v4_DXEndpoint_getInstanceWithRole` | dxfg_v4_DXEndpoint_createWithRole() | |

### dxfg_v4_tape.h

| Function of 3.x | Function of 4.0.0 | Note |
| --- | --- | --- |
| `dxfg_v4_tape_find_record` | dxfg_v4_qtp_find_record() | |
| `dxfg_v4_tape_get_field_count` | dxfg_v4_qtp_get_field_count() | |
| `dxfg_v4_tape_get_field_name` | dxfg_v4_qtp_get_field_name() | |
| `dxfg_v4_tape_get_field_serial_type` | dxfg_v4_qtp_get_field_serial_type() | |
| `dxfg_v4_tape_get_qd_version` | dxfg_v4_qtp_get_qd_version() | |
| `dxfg_v4_tape_get_record_count` | dxfg_v4_qtp_get_record_count() | |
| `dxfg_v4_tape_get_record_name` | dxfg_v4_qtp_get_record_name() | |
| `dxfg_v4_tape_is_available` | dxfg_v4_qtp_is_available() | |
| `dxfg_v4_tape_writer_begin_record` | dxfg_v4_qtp_writer_begin_record() | |
| `dxfg_v4_tape_writer_close` | dxfg_v4_qtp_writer_close() | |
| `dxfg_v4_tape_writer_end_batch` | dxfg_v4_qtp_writer_end_batch() | |
| `dxfg_v4_tape_writer_end_record` | dxfg_v4_qtp_writer_end_record() | |
| `dxfg_v4_tape_writer_find_field` | dxfg_v4_qtp_writer_find_field() | |
| `dxfg_v4_tape_writer_find_fields` | dxfg_v4_qtp_writer_find_fields() | |
| `dxfg_v4_tape_writer_get_error` | dxfg_v4_qtp_writer_get_error() | |
| `dxfg_v4_tape_writer_get_field_serial_type` | dxfg_v4_qtp_writer_get_field_serial_type() | |
| `dxfg_v4_tape_writer_open` | dxfg_v4_qtp_writer_open() | |
| `dxfg_v4_tape_writer_release` | dxfg_v4_qtp_writer_release() | |
| `dxfg_v4_tape_writer_set_bytes` | dxfg_v4_qtp_writer_set_bytes() | |
| `dxfg_v4_tape_writer_set_double` | dxfg_v4_qtp_writer_set_double() | |
| `dxfg_v4_tape_writer_set_int` | dxfg_v4_qtp_writer_set_int() | |
| `dxfg_v4_tape_writer_set_long` | dxfg_v4_qtp_writer_set_long() | |
| `dxfg_v4_tape_writer_set_string` | dxfg_v4_qtp_writer_set_string() | |
| `dxfg_v4_tape_writer_set_wide_decimal` | dxfg_v4_qtp_writer_set_wide_decimal() | |
| `dxfg_v4_tape_writer_write_batch` | dxfg_v4_qtp_writer_write_batch() | |
<!-- dxfg-migration:end -->

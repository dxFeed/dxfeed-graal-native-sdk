add_subdirectory(SystemNativeTest)
add_subdirectory(EventAttachmentTest)
add_subdirectory(MemoryReleaseTest)
add_subdirectory(LastEventTest)
add_subdirectory(EndpointExecutorTest)
add_subdirectory(EndpointBuilderPropertiesTest)
add_subdirectory(TxModelTest)
add_subdirectory(AggregationPeriodTest)
add_subdirectory(ScheduleDefinitionTest)
add_subdirectory(ScheduleVerificationTest)
add_subdirectory(V4ApiTest)
add_subdirectory(ShutdownTest)
add_subdirectory(EventQueueTest)
add_subdirectory(EventQueueTeardownTest)
add_subdirectory(EventQueueReadySignalTest)
add_subdirectory(FeedFilterTest)
add_subdirectory(MessageConnectorTest)
add_subdirectory(LoginHandlerTest)
add_subdirectory(ConnectionErrorLoggingTest)
add_subdirectory(CredentialMaskingTest)
add_subdirectory(LoggingListenerLevelsTest)
add_subdirectory(ApiDescriptionTest)
add_subdirectory(PromiseTest)
add_subdirectory(SmallExportsTest)
add_subdirectory(SubscriptionSymbolsTest)
add_subdirectory(ScheduleFilterTest)
add_subdirectory(CallbackHandleTest)
add_subdirectory(IpfCloseTest)
add_subdirectory(IpfReadPromiseTest)
add_subdirectory(IpfSymbolFilterTest)
add_subdirectory(HistoryEndpointTest)
add_subdirectory(OrcsTimeoutTest)
add_subdirectory(SignalHandlersTest)
add_subdirectory(KitTest)
add_subdirectory(NetTestTest)
# The zlib of the tape writer (src/main/cpp/tape/zlib) for the tests that compress tapes and inflate them: the deflate
# side of the library and the inflate side, with the global names prefixed (Z_PREFIX) as in the library.
set(tape_zlib_path "${CMAKE_CURRENT_SOURCE_DIR}/../../cpp/tape/zlib")
add_library(TapeZlib STATIC
        "${tape_zlib_path}/adler32.c"
        "${tape_zlib_path}/crc32.c"
        "${tape_zlib_path}/deflate.c"
        "${tape_zlib_path}/trees.c"
        "${tape_zlib_path}/zutil.c"
        "${tape_zlib_path}/inflate.c"
        "${tape_zlib_path}/inftrees.c"
        "${tape_zlib_path}/inffast.c"
        )
target_include_directories(TapeZlib PUBLIC "${tape_zlib_path}")
target_compile_definitions(TapeZlib PUBLIC Z_PREFIX PRIVATE _CRT_SECURE_NO_DEPRECATE _CRT_NONSTDC_NO_DEPRECATE)
set_target_properties(TapeZlib PROPERTIES FOLDER "${IDE_FOLDER}" POSITION_INDEPENDENT_CODE ON)

add_subdirectory(TapeWriterTest)
add_subdirectory(TapeWriterUnitTest)
add_subdirectory(TapeWriterGoldenTest)
add_subdirectory(QtpWriterNetworkTest)
add_subdirectory(QdsRecordTest)

// Copyright (c) 2025 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

package com.dxfeed.sdk;

import static java.util.concurrent.TimeUnit.MILLISECONDS;

import com.devexperts.auth.AuthToken;
import com.devexperts.logging.InterceptableLoggingListener;
import com.devexperts.qd.qtp.MessageConnector;
import com.devexperts.util.TimeFormat;
import com.devexperts.util.TimePeriod;
import com.dxfeed.api.DXEndpoint;
import com.dxfeed.api.DXEndpoint.Builder;
import com.dxfeed.api.DXFeed;
import com.dxfeed.api.DXFeedEventListener;
import com.dxfeed.api.DXFeedFilter;
import com.dxfeed.api.DXFeedFilterListener;
import com.dxfeed.api.DXFeedFilterTracker;
import com.dxfeed.api.DXFeedSubscription;
import com.dxfeed.api.DXFeedTimeSeriesSubscription;
import com.dxfeed.api.DXPublisher;
import com.dxfeed.api.SubscriptionController;
import com.dxfeed.api.osub.ObservableSubscription;
import com.dxfeed.api.osub.ObservableSubscriptionChangeListener;
import com.dxfeed.event.EventMappers;
import com.dxfeed.event.EventType;
import com.dxfeed.event.IndexedEvent;
import com.dxfeed.event.IndexedEventSource;
import com.dxfeed.event.ListEventMapper;
import com.dxfeed.event.ListEventTypeMapper;
import com.dxfeed.event.ListIndexedEventSourceMapper;
import com.dxfeed.event.TimeSeriesEvent;
import com.dxfeed.glossary.AdditionalUnderlyings;
import com.dxfeed.glossary.CFI;
import com.dxfeed.glossary.PriceIncrements;
import com.dxfeed.ipf.InstrumentProfile;
import com.dxfeed.ipf.InstrumentProfileCustomFields;
import com.dxfeed.ipf.InstrumentProfileReader;
import com.dxfeed.ipf.live.InstrumentProfileCollector;
import com.dxfeed.ipf.live.InstrumentProfileConnection;
import com.dxfeed.ipf.live.InstrumentProfileUpdateListener;
import com.dxfeed.model.IndexedEventModel;
import com.dxfeed.model.IndexedEventTxModel;
import com.dxfeed.model.ObservableListModel;
import com.dxfeed.model.ObservableListModelListener;
import com.dxfeed.model.TimeSeriesEventModel;
import com.dxfeed.model.market.OrderBookModel;
import com.dxfeed.model.market.OrderBookModelListener;
import com.dxfeed.ondemand.OnDemandService;
import com.dxfeed.promise.Promise;
import com.dxfeed.schedule.Day;
import com.dxfeed.schedule.DayFilter;
import com.dxfeed.schedule.Schedule;
import com.dxfeed.schedule.Session;
import com.dxfeed.schedule.SessionFilter;
import com.dxfeed.sdk.candlewebservice.DxfgHistoryEndpointBuilderHandle;
import com.dxfeed.sdk.candlewebservice.DxfgHistoryEndpointHandle;
import com.dxfeed.sdk.candlewebservice.HistoryEndpoint;
import com.dxfeed.sdk.common.CredentialMasker;
import com.dxfeed.sdk.connector.ConnectorStateListener;
import com.dxfeed.sdk.connector.DxfgMessageConnectorHandle;
import com.dxfeed.sdk.connector.DxfgMessageConnectorListenerHandle;
import com.dxfeed.sdk.endpoint.DxfgEndpoint;
import com.dxfeed.sdk.feedfilter.DxfgFeedFilterBuilderHandle;
import com.dxfeed.sdk.feedfilter.DxfgFeedFilterHandle;
import com.dxfeed.sdk.feedfilter.DxfgFeedFilterListenerHandle;
import com.dxfeed.sdk.feedfilter.DxfgFeedFilterTrackerHandle;
import com.dxfeed.sdk.endpoint.DxfgEndpointBuilder;
import com.dxfeed.sdk.endpoint.DxfgEndpointStateChangeListener;
import com.dxfeed.sdk.events.DxfgEventClazzList;
import com.dxfeed.sdk.events.DxfgEventClazzPointer;
import com.dxfeed.sdk.events.DxfgEventType;
import com.dxfeed.sdk.events.DxfgEventTypeListPointer;
import com.dxfeed.sdk.events.DxfgEventTypePointer;
import com.dxfeed.sdk.events.DxfgIndexedEventSourceList;
import com.dxfeed.sdk.source.DxfgIndexedEventSourcePointer;
import com.dxfeed.sdk.source.DxfgIndexedEventSourcePointerPointer;
import com.dxfeed.sdk.events.DxfgObservableSubscriptionChangeListener;
import com.dxfeed.sdk.exception.DxfgException;
import com.dxfeed.sdk.exception.DxfgStackTraceElement;
import com.dxfeed.sdk.exception.DxfgStackTraceElementList;
import com.dxfeed.sdk.exception.DxfgStackTraceElementPointer;
import com.dxfeed.sdk.feed.DxfgFeed;
import com.dxfeed.sdk.feed.DxfgPromise;
import com.dxfeed.sdk.feed.DxfgPromiseList;
import com.dxfeed.sdk.feed.DxfgPromisePointer;
import com.dxfeed.sdk.glossary.DxfgAdditionalUnderlyingsHandle;
import com.dxfeed.sdk.glossary.DxfgCFIAttributeHandle;
import com.dxfeed.sdk.glossary.DxfgCFIHandle;
import com.dxfeed.sdk.glossary.DxfgCFIValueHandle;
import com.dxfeed.sdk.glossary.DxfgCFIValueHandlePointer;
import com.dxfeed.sdk.glossary.DxfgCFIValueList;
import com.dxfeed.sdk.glossary.DxfgPriceIncrementsHandle;
import com.dxfeed.sdk.glossary.mappers.AdditionalUnderlyingsMapper;
import com.dxfeed.sdk.glossary.mappers.CFIAttributeMapper;
import com.dxfeed.sdk.glossary.mappers.CFIMapper;
import com.dxfeed.sdk.glossary.mappers.CFIValueMapper;
import com.dxfeed.sdk.glossary.mappers.ListCFIValueMapper;
import com.dxfeed.sdk.glossary.mappers.PriceIncrementsMapper;
import com.dxfeed.sdk.indexedeventtxmodel.DxfgIndexedEventTxModelBuilderHandle;
import com.dxfeed.sdk.indexedeventtxmodel.DxfgIndexedEventTxModelHandle;
import com.dxfeed.sdk.indexedeventtxmodel.DxfgIndexedEventTxModelListenerHandle;
import com.dxfeed.sdk.indexedeventtxmodel.IndexedEventTxModelBuilderMapper;
import com.dxfeed.sdk.indexedeventtxmodel.IndexedEventTxModelListenerMapper;
import com.dxfeed.sdk.indexedeventtxmodel.IndexedEventTxModelMapper;
import com.dxfeed.sdk.ipf.DxfgInstrumentProfile;
import com.dxfeed.sdk.ipf.DxfgInstrumentProfile2ListPointer;
import com.dxfeed.sdk.ipf.DxfgInstrumentProfile2Pointer;
import com.dxfeed.sdk.ipf.DxfgInstrumentProfile2PointerPointer;
import com.dxfeed.sdk.ipf.DxfgInstrumentProfileCollector;
import com.dxfeed.sdk.ipf.DxfgInstrumentProfileConnection;
import com.dxfeed.sdk.ipf.DxfgInstrumentProfileCustomFieldsHandle;
import com.dxfeed.sdk.ipf.DxfgInstrumentProfileList;
import com.dxfeed.sdk.ipf.DxfgInstrumentProfilePointer;
import com.dxfeed.sdk.ipf.DxfgInstrumentProfileReader;
import com.dxfeed.sdk.ipf.DxfgInstrumentProfileUpdateListener;
import com.dxfeed.sdk.ipf.DxfgIpfConnectionStateChangeListener;
import com.dxfeed.sdk.ipf.DxfgIpfSymbolFilterHandle;
import com.dxfeed.sdk.ipf.DxfgIterableInstrumentProfile;
import com.dxfeed.sdk.ipf.IpfSymbolFilter;
import com.dxfeed.sdk.javac.DxfgAuthToken;
import com.dxfeed.sdk.javac.DxfgCStringListPointer;
import com.dxfeed.sdk.javac.DxfgCharPointerPointer;
import com.dxfeed.sdk.javac.DxfgExecutorHandle;
import com.dxfeed.sdk.javac.DxfgInputStream;
import com.dxfeed.sdk.javac.DxfgJavaObjectHandlerList;
import com.dxfeed.sdk.javac.DxfgJavaObjectHandlerPointer;
import com.dxfeed.sdk.javac.DxfgTimeFormat;
import com.dxfeed.sdk.javac.DxfgTimePeriodHandle;
import com.dxfeed.sdk.javac.DxfgTimeZone;
import com.dxfeed.sdk.javac.JavaObjectHandler;
import com.dxfeed.sdk.logging.DxfgInterceptableLoggingListenerHandle;
import com.dxfeed.sdk.logging.InterceptableLoggingListenerMapper;
import com.dxfeed.sdk.login.DxfgLoginHandlerHandle;
import com.dxfeed.sdk.login.DxfgLoginRequestHandle;
import com.dxfeed.sdk.login.NativeLoginHandler;
import com.dxfeed.sdk.login.NativeLoginRequest;
import com.dxfeed.sdk.mappers.AuthTokenMapper;
import com.dxfeed.sdk.mappers.DayFilterMapper;
import com.dxfeed.sdk.mappers.DayMapper;
import com.dxfeed.sdk.mappers.DxfgStackTraceElementMapper;
import com.dxfeed.sdk.mappers.EndpointBuilderMapper;
import com.dxfeed.sdk.mappers.EndpointMapper;
import com.dxfeed.sdk.mappers.EndpointStateChangeListenerMapper;
import com.dxfeed.sdk.mappers.ExceptionMapper;
import com.dxfeed.sdk.mappers.EventQueueMapper;
import com.dxfeed.sdk.mappers.ExecutorMapper;
import com.dxfeed.sdk.mappers.FeedEventListenerMapper;
import com.dxfeed.sdk.mappers.FeedMapper;
import com.dxfeed.sdk.mappers.HistoryEndpointBuilderMapper;
import com.dxfeed.sdk.mappers.HistoryEndpointMapper;
import com.dxfeed.sdk.mappers.IndexedEventModelMapper;
import com.dxfeed.sdk.mappers.IndexedTxModelBuilderMapper;
import com.dxfeed.sdk.mappers.IndexedTxModelMapper;
import com.dxfeed.sdk.mappers.InputStreamMapper;
import com.dxfeed.sdk.mappers.InstrumentProfile2ListMapper;
import com.dxfeed.sdk.mappers.InstrumentProfile2Mapper;
import com.dxfeed.sdk.mappers.InstrumentProfileCollectorMapper;
import com.dxfeed.sdk.mappers.InstrumentProfileConnectionMapper;
import com.dxfeed.sdk.mappers.InstrumentProfileCustomFieldsMapper;
import com.dxfeed.sdk.mappers.InstrumentProfileMapper;
import com.dxfeed.sdk.mappers.InstrumentProfileReaderMapper;
import com.dxfeed.sdk.mappers.InstrumentProfileUpdateListenerMapper;
import com.dxfeed.sdk.mappers.IpfConnectionStateChangeListenerMapper;
import com.dxfeed.sdk.mappers.IterableInstrumentProfileMapper;
import com.dxfeed.sdk.mappers.JavaObjectHandlerMapper;
import com.dxfeed.sdk.mappers.ListInstrumentProfileMapper;
import com.dxfeed.sdk.mappers.ListJavaObjectHandlerMapper;
import com.dxfeed.sdk.mappers.ListMapper;
import com.dxfeed.sdk.mappers.ListPromiseMapper;
import com.dxfeed.sdk.mappers.ListSessionMapper;
import com.dxfeed.sdk.mappers.ListStackTraceElementMapper;
import com.dxfeed.sdk.mappers.ListStringsMapper;
import com.dxfeed.sdk.mappers.Mapper;
import com.dxfeed.sdk.mappers.ObservableListModelListenerMapper;
import com.dxfeed.sdk.mappers.ObservableListModelMapper;
import com.dxfeed.sdk.mappers.ObservableSubscriptionChangeListenerMapper;
import com.dxfeed.sdk.mappers.ObservableSubscriptionMapper;
import com.dxfeed.sdk.mappers.OnDemandPropertyChangeListenerMapper;
import com.dxfeed.sdk.mappers.OnDemandServiceMapper;
import com.dxfeed.sdk.mappers.OrderBookModelListenerMapper;
import com.dxfeed.sdk.mappers.OrderBookModelMapper;
import com.dxfeed.sdk.mappers.PromiseMapper;
import com.dxfeed.sdk.mappers.PublisherMapper;
import com.dxfeed.sdk.mappers.ScheduleMapper;
import com.dxfeed.sdk.mappers.SessionFilterMapper;
import com.dxfeed.sdk.mappers.SessionMapper;
import com.dxfeed.sdk.mappers.StringMapper;
import com.dxfeed.sdk.mappers.SubscriptionMapper;
import com.dxfeed.sdk.mappers.TimeFormatMapper;
import com.dxfeed.sdk.mappers.TimePeriodMapper;
import com.dxfeed.sdk.mappers.TimeSeriesEventModelMapper;
import com.dxfeed.sdk.mappers.TimeSeriesSubscriptionMapper;
import com.dxfeed.sdk.mappers.TimeSeriesTxModelBuilderMapper;
import com.dxfeed.sdk.mappers.TimeSeriesTxModelMapper;
import com.dxfeed.sdk.mappers.TimeZoneMapper;
import com.dxfeed.sdk.mappers.TxModelListenerMapper;
import com.dxfeed.sdk.model.DxfgIndexedEventModel;
import com.dxfeed.sdk.model.DxfgIndexedTxModelBuilderHandle;
import com.dxfeed.sdk.model.DxfgIndexedTxModelHandle;
import com.dxfeed.sdk.model.DxfgObservableListModel;
import com.dxfeed.sdk.model.DxfgObservableListModelListener;
import com.dxfeed.sdk.model.DxfgOrderBookModel;
import com.dxfeed.sdk.model.DxfgOrderBookModelListener;
import com.dxfeed.sdk.model.DxfgTimeSeriesEventModel;
import com.dxfeed.sdk.model.DxfgTimeSeriesTxModelBuilderHandle;
import com.dxfeed.sdk.model.DxfgTimeSeriesTxModelHandle;
import com.dxfeed.sdk.model.DxfgTxModelListenerHandle;
import com.dxfeed.sdk.model.tx.IndexedTxModel;
import com.dxfeed.sdk.model.tx.TimeSeriesTxModel;
import com.dxfeed.sdk.model.tx.TxModelListener;
import com.dxfeed.sdk.ondemand.DxfgOnDemandPropertyChangeListener;
import com.dxfeed.sdk.ondemand.DxfgOnDemandService;
import com.dxfeed.sdk.publisher.DxfgObservableSubscription;
import com.dxfeed.sdk.publisher.DxfgPublisher;
import com.dxfeed.sdk.schedule.DxfgDay;
import com.dxfeed.sdk.schedule.DxfgDayFilter;
import com.dxfeed.sdk.schedule.DxfgScheduleHandle;
import com.dxfeed.sdk.schedule.DxfgSession;
import com.dxfeed.sdk.schedule.DxfgSessionFilter;
import com.dxfeed.sdk.schedule.DxfgSessionList;
import com.dxfeed.sdk.schedule.DxfgSessionPointer;
import com.dxfeed.sdk.source.IndexedEventSourceMapper;
import com.dxfeed.sdk.subscription.DxfgEventQueueHandle;
import com.dxfeed.sdk.subscription.DxfgFeedEventListener;
import com.dxfeed.sdk.subscription.DxfgSubscription;
import com.dxfeed.sdk.subscription.DxfgTimeSeriesSubscription;
import com.dxfeed.sdk.subscription.EventQueue;
import com.dxfeed.sdk.subscriptioncontroller.DxfgSubscriptionControllerHandle;
import com.dxfeed.sdk.subscriptioncontroller.SubscriptionControllerMapper;
import com.dxfeed.sdk.symbol.DxfgSymbol;
import com.dxfeed.sdk.symbol.DxfgSymbolList;
import com.dxfeed.sdk.symbol.DxfgSymbolPointer;
import com.dxfeed.sdk.symbol.ListSymbolMapper;
import com.dxfeed.sdk.symbol.SymbolMapper;
import java.beans.PropertyChangeListener;
import java.io.InputStream;
import java.lang.ref.PhantomReference;
import java.lang.ref.Reference;
import java.lang.ref.ReferenceQueue;
import java.util.Iterator;
import java.util.Set;
import java.util.TimeZone;
import java.util.concurrent.ConcurrentHashMap;
import java.util.concurrent.Executor;
import java.util.concurrent.Executors;
import java.util.concurrent.ScheduledExecutorService;
import org.graalvm.nativeimage.c.type.CCharPointer;
import org.graalvm.nativeimage.c.type.CIntPointer;

public final class NativeUtils {

    public static final Finalizer FINALIZER = new Finalizer();
    public static final Mapper<StackTraceElement, DxfgStackTraceElement> MAPPER_STACK_TRACE_ELEMENT;
    public static final ListMapper<StackTraceElement, DxfgStackTraceElement, DxfgStackTraceElementPointer, DxfgStackTraceElementList> MAPPER_STACK_TRACE_ELEMENTS;
    public static final Mapper<Throwable, DxfgException> MAPPER_EXCEPTION;
    public static final Mapper<EventType<?>, DxfgEventType> MAPPER_EVENT;
    public static final ListMapper<EventType<?>, DxfgEventType, DxfgEventTypePointer, DxfgEventTypeListPointer> MAPPER_EVENTS;
    public static final Mapper<String, CCharPointer> MAPPER_STRING;
    public static final ListMapper<String, CCharPointer, DxfgCharPointerPointer, DxfgCStringListPointer> MAPPER_STRINGS;
    public static final Mapper<Object, DxfgSymbol> MAPPER_SYMBOL;
    public static final ListMapper<Object, DxfgSymbol, DxfgSymbolPointer, DxfgSymbolList> MAPPER_SYMBOLS;
    public static final ListMapper<Class<? extends EventType<?>>, CIntPointer, DxfgEventClazzPointer, DxfgEventClazzList> MAPPER_EVENT_TYPES;
    public static final ExecutorMapper MAPPER_EXECUTOR;
    public static final Mapper<EventQueue, DxfgEventQueueHandle> MAPPER_EVENT_QUEUE;
    public static final Mapper<DXFeedFilter.Builder, DxfgFeedFilterBuilderHandle> MAPPER_FEED_FILTER_BUILDER;
    public static final Mapper<DXFeedFilter, DxfgFeedFilterHandle> MAPPER_FEED_FILTER;
    public static final Mapper<DXFeedFilterTracker, DxfgFeedFilterTrackerHandle> MAPPER_FEED_FILTER_TRACKER;
    public static final Mapper<DXFeedFilterListener, DxfgFeedFilterListenerHandle> MAPPER_FEED_FILTER_LISTENER;
    public static final Mapper<IpfSymbolFilter, DxfgIpfSymbolFilterHandle> MAPPER_IPF_SYMBOL_FILTER;
    public static final Mapper<MessageConnector, DxfgMessageConnectorHandle> MAPPER_MESSAGE_CONNECTOR;
    public static final Mapper<ConnectorStateListener, DxfgMessageConnectorListenerHandle> MAPPER_MESSAGE_CONNECTOR_LISTENER;
    public static final Mapper<NativeLoginHandler, DxfgLoginHandlerHandle> MAPPER_LOGIN_HANDLER;
    public static final Mapper<NativeLoginRequest, DxfgLoginRequestHandle> MAPPER_LOGIN_REQUEST;
    public static final Mapper<TimePeriod, DxfgTimePeriodHandle> MAPPER_TIME_PERIOD;
    public static final Mapper<TimeFormat, DxfgTimeFormat> MAPPER_TIME_FORMAT;
    public static final Mapper<TimeZone, DxfgTimeZone> MAPPER_TIME_ZONE;
    public static final Mapper<AuthToken, DxfgAuthToken> MAPPER_AUTH_TOKEN;
    public static final Mapper<InputStream, DxfgInputStream> MAPPER_INPUT_STREAM;
    public static final Mapper<Builder, DxfgEndpointBuilder> MAPPER_ENDPOINT_BUILDER;
    public static final Mapper<DXEndpoint, DxfgEndpoint> MAPPER_ENDPOINT;
    public static final Mapper<Promise<?>, DxfgPromise> MAPPER_PROMISE;
    public static final Mapper<DXPublisher, DxfgPublisher> MAPPER_PUBLISHER;
    public static final Mapper<OnDemandService, DxfgOnDemandService> MAPPER_ON_DEMAND_SERVICE;
    public static final Mapper<PropertyChangeListener, DxfgOnDemandPropertyChangeListener> MAPPER_ON_DEMAND_PROPERTY_CHANGE_LISTENER;
    public static final Mapper<PropertyChangeListener, DxfgEndpointStateChangeListener> MAPPER_ENDPOINT_STATE_CHANGE_LISTENER;
    public static final Mapper<OrderBookModel, DxfgOrderBookModel> MAPPER_ORDER_BOOK_MODEL;
    public static final Mapper<IndexedEventModel<?>, DxfgIndexedEventModel> MAPPER_INDEXED_EVENT_MODEL;
    public static final Mapper<TimeSeriesEventModel<?>, DxfgTimeSeriesEventModel> MAPPER_TIME_SERIES_EVENT_MODEL;
    public static final Mapper<ObservableListModel<? extends IndexedEvent<?>>, DxfgObservableListModel> MAPPER_OBSERVABLE_LIST_MODEL;
    public static final Mapper<OrderBookModelListener, DxfgOrderBookModelListener> MAPPER_ORDER_BOOK_MODEL_LISTENER;
    public static final Mapper<ObservableListModelListener<? super IndexedEvent<?>>, DxfgObservableListModelListener> MAPPER_OBSERVABLE_LIST_MODEL_LISTENER;
    public static final Mapper<ObservableSubscription<? extends EventType<?>>, DxfgObservableSubscription> MAPPER_OBSERVABLE_SUBSCRIPTION;
    public static final Mapper<ObservableSubscriptionChangeListener, DxfgObservableSubscriptionChangeListener> MAPPER_OBSERVABLE_SUBSCRIPTION_CHANGE_LISTENER;
    public static final Mapper<DXFeedSubscription<EventType<?>>, DxfgSubscription<DXFeedSubscription<EventType<?>>>> MAPPER_SUBSCRIPTION;
    public static final Mapper<DXFeedTimeSeriesSubscription<? extends TimeSeriesEvent<?>>, DxfgTimeSeriesSubscription> MAPPER_TIME_SERIES_SUBSCRIPTION;
    public static final Mapper<Object, JavaObjectHandler<Object>> MAPPER_JAVA_OBJECT_HANDLER;
    public static final ListMapper<Object, JavaObjectHandler<?>, DxfgJavaObjectHandlerPointer, DxfgJavaObjectHandlerList> MAPPER_JAVA_OBJECT_HANDLERS;
    public static final Mapper<IndexedEventSource, DxfgIndexedEventSourcePointer> MAPPER_INDEXED_EVENT_SOURCE;
    public static final ListMapper<IndexedEventSource, DxfgIndexedEventSourcePointer, DxfgIndexedEventSourcePointerPointer, DxfgIndexedEventSourceList> MAPPER_INDEXED_EVENT_SOURCES;
    public static final Mapper<DXFeed, DxfgFeed> MAPPER_FEED;
    public static final Mapper<DXFeedEventListener<EventType<?>>, DxfgFeedEventListener> MAPPER_FEED_EVENT_LISTENER;
    public static final ListMapper<Promise<?>, DxfgPromise, DxfgPromisePointer, DxfgPromiseList> MAPPER_PROMISES;
    public static final Mapper<InstrumentProfileConnection, DxfgInstrumentProfileConnection> MAPPER_INSTRUMENT_PROFILE_CONNECTION;
    public static final Mapper<InstrumentProfile, DxfgInstrumentProfile> MAPPER_INSTRUMENT_PROFILE;
    public static final ListMapper<InstrumentProfile, DxfgInstrumentProfile, DxfgInstrumentProfilePointer, DxfgInstrumentProfileList> MAPPER_INSTRUMENT_PROFILES;
    public static final Mapper<Iterator<InstrumentProfile>, DxfgIterableInstrumentProfile> MAPPER_ITERABLE_INSTRUMENT_PROFILE;
    public static final Mapper<InstrumentProfileCollector, DxfgInstrumentProfileCollector> MAPPER_INSTRUMENT_PROFILE_COLLECTOR;
    public static final Mapper<InstrumentProfileReader, DxfgInstrumentProfileReader> MAPPER_INSTRUMENT_PROFILE_READER;
    public static final Mapper<PropertyChangeListener, DxfgIpfConnectionStateChangeListener> MAPPER_IPF_CONNECTION_STATE_CHANGE_LISTENER;
    public static final Mapper<InstrumentProfileUpdateListener, DxfgInstrumentProfileUpdateListener> MAPPER_INSTRUMENT_PROFILE_UPDATE_LISTENER;
    public static final Mapper<Session, DxfgSession> MAPPER_SESSION;
    public static final ListMapper<Session, DxfgSession, DxfgSessionPointer, DxfgSessionList> MAPPER_SESSIONS;
    public static final Mapper<Day, DxfgDay> MAPPER_DAY;
    public static final Mapper<SessionFilter, DxfgSessionFilter> MAPPER_SESSION_FILTER;
    public static final Mapper<DayFilter, DxfgDayFilter> MAPPER_DAY_FILTER;
    public static final Mapper<Schedule, DxfgScheduleHandle> MAPPER_SCHEDULE;
    public static final Mapper<AdditionalUnderlyings, DxfgAdditionalUnderlyingsHandle> MAPPER_ADDITIONAL_UNDERLYINGS;
    public static final Mapper<CFI, DxfgCFIHandle> MAPPER_CFI;
    public static final Mapper<CFI.Attribute, DxfgCFIAttributeHandle> MAPPER_CFI_ATTRIBUTE;
    public static final Mapper<CFI.Value, DxfgCFIValueHandle> MAPPER_CFI_VALUE;
    public static final ListMapper<CFI.Value, DxfgCFIValueHandle, DxfgCFIValueHandlePointer, DxfgCFIValueList> MAPPER_CFI_VALUES;
    public static final Mapper<PriceIncrements, DxfgPriceIncrementsHandle> MAPPER_PRICE_INCREMENTS;
    public static final Mapper<InterceptableLoggingListener, DxfgInterceptableLoggingListenerHandle> MAPPER_INTERCEPTABLE_LOGGING_LISTENER;
    public static final Mapper<InstrumentProfileCustomFields, DxfgInstrumentProfileCustomFieldsHandle> MAPPER_INSTRUMENT_PROFILE_CUSTOM_FIELDS;
    public static final Mapper<InstrumentProfile, DxfgInstrumentProfile2Pointer> MAPPER_INSTRUMENT_PROFILE_2;
    public static final ListMapper<InstrumentProfile, DxfgInstrumentProfile2Pointer, DxfgInstrumentProfile2PointerPointer, DxfgInstrumentProfile2ListPointer> MAPPER_INSTRUMENT_PROFILES_2;
    public static final Mapper<HistoryEndpoint, DxfgHistoryEndpointHandle> MAPPER_HISTORY_ENDPOINT;
    public static final Mapper<HistoryEndpoint.Builder, DxfgHistoryEndpointBuilderHandle> MAPPER_HISTORY_ENDPOINT_BUILDER;
    public static final Mapper<SubscriptionController, DxfgSubscriptionControllerHandle> MAPPER_SUBSCRIPTION_CONTROLLER;
    public static final Mapper<IndexedEventTxModel<?>, DxfgIndexedEventTxModelHandle> MAPPER_INDEXED_EVENT_TX_MODEL;
    public static final Mapper<IndexedEventTxModel.Builder<?>, DxfgIndexedEventTxModelBuilderHandle> MAPPER_INDEXED_EVENT_TX_MODEL_BUILDER;
    public static final Mapper<IndexedEventTxModel.Listener<IndexedEvent<?>>, DxfgIndexedEventTxModelListenerHandle> MAPPER_INDEXED_EVENT_TX_MODEL_LISTENER;
    public static final Mapper<IndexedTxModel<?>, DxfgIndexedTxModelHandle> MAPPER_INDEXED_TX_MODEL;
    public static final Mapper<IndexedTxModel.Builder<?>, DxfgIndexedTxModelBuilderHandle> MAPPER_INDEXED_TX_MODEL_BUILDER;
    public static final Mapper<TimeSeriesTxModel<?>, DxfgTimeSeriesTxModelHandle> MAPPER_TIME_SERIES_TX_MODEL;
    public static final Mapper<TimeSeriesTxModel.Builder<?>, DxfgTimeSeriesTxModelBuilderHandle> MAPPER_TIME_SERIES_TX_MODEL_BUILDER;
    public static final Mapper<TxModelListener<IndexedEvent<?>>, DxfgTxModelListenerHandle> MAPPER_TX_MODEL_LISTENER;

    static {
        MAPPER_STRING = new StringMapper();
        MAPPER_STACK_TRACE_ELEMENT = new DxfgStackTraceElementMapper(MAPPER_STRING);
        MAPPER_STACK_TRACE_ELEMENTS = new ListStackTraceElementMapper(MAPPER_STACK_TRACE_ELEMENT);
        MAPPER_EXCEPTION = new ExceptionMapper(MAPPER_STRING, MAPPER_STACK_TRACE_ELEMENTS);
        MAPPER_STRINGS = new ListStringsMapper(MAPPER_STRING);
        SingletonScheduledExecutorService.start(
                "clean cache & finalize native",
                () -> {
                    try {
                        FINALIZER.finalizeResources();
                    } catch (final Throwable throwable) {
                        System.err.print(CredentialMasker.maskedStackTrace(throwable));
                    }
                },
                1000
        );
        MAPPER_INDEXED_EVENT_SOURCE = new IndexedEventSourceMapper(MAPPER_STRING);
        MAPPER_SYMBOL = new SymbolMapper(MAPPER_STRING, MAPPER_INDEXED_EVENT_SOURCE);
        MAPPER_EVENT = EventMappers.createDefault(MAPPER_STRING, MAPPER_SYMBOL);
        MAPPER_EVENTS = new ListEventMapper(MAPPER_EVENT);
        MAPPER_INDEXED_EVENT_SOURCES = new ListIndexedEventSourceMapper(MAPPER_INDEXED_EVENT_SOURCE);
        MAPPER_SYMBOLS = new ListSymbolMapper(MAPPER_SYMBOL);
        MAPPER_EVENT_TYPES = new ListEventTypeMapper();
        MAPPER_EXECUTOR = new ExecutorMapper();
        MAPPER_EVENT_QUEUE = new EventQueueMapper();
        // The handles of the feed filter are plain handles (dxfg_v4_feed_filter.h): the size of a handle is enough.
        MAPPER_FEED_FILTER_BUILDER = new JavaObjectHandlerMapper<>();
        MAPPER_FEED_FILTER = new JavaObjectHandlerMapper<>();
        MAPPER_FEED_FILTER_TRACKER = new JavaObjectHandlerMapper<>();
        MAPPER_FEED_FILTER_LISTENER = new JavaObjectHandlerMapper<>();
        // The handle of the IPF symbol filter is a plain handle (dxfg_v4_ipf.h).
        MAPPER_IPF_SYMBOL_FILTER = new JavaObjectHandlerMapper<>();
        // The handles of the connectors and their listeners are plain handles (dxfg_v4_message_connector.h).
        MAPPER_MESSAGE_CONNECTOR = new JavaObjectHandlerMapper<>();
        MAPPER_MESSAGE_CONNECTOR_LISTENER = new JavaObjectHandlerMapper<>();
        // The handles of the login handlers and their requests are plain handles (dxfg_v4_endpoint.h).
        MAPPER_LOGIN_HANDLER = new JavaObjectHandlerMapper<>();
        MAPPER_LOGIN_REQUEST = new JavaObjectHandlerMapper<>();
        MAPPER_TIME_FORMAT = new TimeFormatMapper();
        MAPPER_TIME_PERIOD = new TimePeriodMapper();
        MAPPER_TIME_ZONE = new TimeZoneMapper();
        MAPPER_AUTH_TOKEN = new AuthTokenMapper();
        MAPPER_INPUT_STREAM = new InputStreamMapper();
        MAPPER_ENDPOINT_BUILDER = new EndpointBuilderMapper();
        MAPPER_ENDPOINT = new EndpointMapper();
        MAPPER_PROMISE = new PromiseMapper();
        MAPPER_PUBLISHER = new PublisherMapper();
        MAPPER_ON_DEMAND_SERVICE = new OnDemandServiceMapper();
        MAPPER_ON_DEMAND_PROPERTY_CHANGE_LISTENER = new OnDemandPropertyChangeListenerMapper();
        MAPPER_ENDPOINT_STATE_CHANGE_LISTENER = new EndpointStateChangeListenerMapper();
        MAPPER_ORDER_BOOK_MODEL = new OrderBookModelMapper();
        MAPPER_INDEXED_EVENT_MODEL = new IndexedEventModelMapper();
        MAPPER_TIME_SERIES_EVENT_MODEL = new TimeSeriesEventModelMapper();
        MAPPER_OBSERVABLE_LIST_MODEL = new ObservableListModelMapper();
        MAPPER_ORDER_BOOK_MODEL_LISTENER = new OrderBookModelListenerMapper();
        MAPPER_OBSERVABLE_LIST_MODEL_LISTENER = new ObservableListModelListenerMapper();
        MAPPER_OBSERVABLE_SUBSCRIPTION = new ObservableSubscriptionMapper();
        MAPPER_OBSERVABLE_SUBSCRIPTION_CHANGE_LISTENER = new ObservableSubscriptionChangeListenerMapper();
        MAPPER_SUBSCRIPTION = new SubscriptionMapper<>();
        MAPPER_TIME_SERIES_SUBSCRIPTION = new TimeSeriesSubscriptionMapper();
        MAPPER_JAVA_OBJECT_HANDLER = new JavaObjectHandlerMapper<>();
        MAPPER_JAVA_OBJECT_HANDLERS = new ListJavaObjectHandlerMapper(MAPPER_JAVA_OBJECT_HANDLER);
        MAPPER_FEED = new FeedMapper();
        MAPPER_FEED_EVENT_LISTENER = new FeedEventListenerMapper();
        MAPPER_PROMISES = new ListPromiseMapper(MAPPER_PROMISE);
        MAPPER_INSTRUMENT_PROFILE_CONNECTION = new InstrumentProfileConnectionMapper();
        MAPPER_INSTRUMENT_PROFILE = new InstrumentProfileMapper();
        MAPPER_INSTRUMENT_PROFILES = new ListInstrumentProfileMapper(MAPPER_INSTRUMENT_PROFILE);
        MAPPER_ITERABLE_INSTRUMENT_PROFILE = new IterableInstrumentProfileMapper();
        MAPPER_INSTRUMENT_PROFILE_COLLECTOR = new InstrumentProfileCollectorMapper();
        MAPPER_INSTRUMENT_PROFILE_READER = new InstrumentProfileReaderMapper();
        MAPPER_IPF_CONNECTION_STATE_CHANGE_LISTENER = new IpfConnectionStateChangeListenerMapper();
        MAPPER_INSTRUMENT_PROFILE_UPDATE_LISTENER = new InstrumentProfileUpdateListenerMapper();
        MAPPER_SESSION = new SessionMapper();
        MAPPER_SESSIONS = new ListSessionMapper(MAPPER_SESSION);
        MAPPER_DAY = new DayMapper();
        MAPPER_SESSION_FILTER = new SessionFilterMapper();
        MAPPER_DAY_FILTER = new DayFilterMapper();
        MAPPER_SCHEDULE = new ScheduleMapper();
        MAPPER_ADDITIONAL_UNDERLYINGS = new AdditionalUnderlyingsMapper();
        MAPPER_CFI = new CFIMapper();
        MAPPER_CFI_ATTRIBUTE = new CFIAttributeMapper();
        MAPPER_CFI_VALUE = new CFIValueMapper();
        MAPPER_CFI_VALUES = new ListCFIValueMapper(MAPPER_CFI_VALUE);
        MAPPER_PRICE_INCREMENTS = new PriceIncrementsMapper();
        MAPPER_INTERCEPTABLE_LOGGING_LISTENER = new InterceptableLoggingListenerMapper();
        MAPPER_INSTRUMENT_PROFILE_CUSTOM_FIELDS = new InstrumentProfileCustomFieldsMapper();
        MAPPER_INSTRUMENT_PROFILE_2 = new InstrumentProfile2Mapper(MAPPER_STRING);
        MAPPER_INSTRUMENT_PROFILES_2 = new InstrumentProfile2ListMapper(MAPPER_INSTRUMENT_PROFILE_2);
        MAPPER_HISTORY_ENDPOINT = new HistoryEndpointMapper();
        MAPPER_HISTORY_ENDPOINT_BUILDER = new HistoryEndpointBuilderMapper();
        MAPPER_SUBSCRIPTION_CONTROLLER = new SubscriptionControllerMapper();
        MAPPER_INDEXED_EVENT_TX_MODEL = new IndexedEventTxModelMapper();
        MAPPER_INDEXED_EVENT_TX_MODEL_BUILDER = new IndexedEventTxModelBuilderMapper();
        MAPPER_INDEXED_EVENT_TX_MODEL_LISTENER = new IndexedEventTxModelListenerMapper();
        MAPPER_INDEXED_TX_MODEL = new IndexedTxModelMapper();
        MAPPER_INDEXED_TX_MODEL_BUILDER = new IndexedTxModelBuilderMapper();
        MAPPER_TIME_SERIES_TX_MODEL = new TimeSeriesTxModelMapper();
        MAPPER_TIME_SERIES_TX_MODEL_BUILDER = new TimeSeriesTxModelBuilderMapper();
        MAPPER_TX_MODEL_LISTENER = new TxModelListenerMapper();
    }

    /**
     * Runs a task after an object is garbage collected: the collected objects are checked by
     * {@link #finalizeResources()}, which the SDK calls about once a second on a daemon thread.
     */
    public static class Finalizer {

        private final Set<Reference<Object>> holder = ConcurrentHashMap.newKeySet();
        private final ReferenceQueue<Object> queue = new ReferenceQueue<>();

        public void createFinalizer(final Object object, final Runnable finalizer) {
            register(object, finalizer);
        }

        /**
         * Registers a task that runs once after the object is garbage collected. The task must not refer to the object.
         *
         * @return The registration, which {@link #remove(Reference)} cancels.
         */
        public Reference<Object> register(final Object object, final Runnable finalizer) {
            final FinalizerReference reference = new FinalizerReference(object, queue, finalizer);
            holder.add(reference);
            return reference;
        }

        /**
         * Cancels a registration: its task does not start afterwards (a task that has already started keeps running).
         * Removing a registration that is already removed or done does nothing.
         */
        public void remove(final Reference<Object> registration) {
            holder.remove(registration);
        }

        /**
         * Runs the tasks of the registrations whose objects have been collected and that are not removed.
         */
        public void finalizeResources() {
            Reference<?> reference;
            while ((reference = queue.poll()) != null) {
                // A removed registration may already be in the queue: it was collected before the removal.
                if (holder.remove(reference)) {
                    ((FinalizerReference) reference).finalizeResources();
                }
            }
        }


        private static class FinalizerReference extends PhantomReference<Object> {

            private final Runnable finalize;

            public FinalizerReference(
                    final Object referent,
                    final ReferenceQueue<Object> q,
                    final Runnable finalize
            ) {
                super(referent, q);
                this.finalize = finalize;
            }

            public void finalizeResources() {
                this.finalize.run();
            }
        }
    }
}

class SingletonScheduledExecutorService {

    private static volatile ScheduledExecutorService instance;

    public static void start(final String name, final Runnable task, final int periodInMs) {
        if (instance == null) {
            synchronized (SingletonScheduledExecutorService.class) {
                if (instance == null) {
                    instance = Executors.newScheduledThreadPool(1, runnable -> {
                        final Thread thread = new Thread(runnable);
                        thread.setDaemon(true);
                        thread.setName(name);
                        return thread;
                    });
                    instance.scheduleAtFixedRate(task, periodInMs, periodInMs, MILLISECONDS);
                }
            }
        }
    }
}

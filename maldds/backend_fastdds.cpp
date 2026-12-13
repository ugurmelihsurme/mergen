/*
 * mo_backend_fastdds — Fast DDS backend for the MO transport layer (B-031).
 *
 * Wraps the vendored Fast DDS 3.6.3 C++ API in the mo_backend_ops vtable,
 * the same way backend_cyclone.c wraps Cyclone DDS (REQ-DEP-01). Direct
 * pub/sub, no broker: every endpoint owns a DDS reader; a writer toward the
 * destination topic is created lazily on first send. The wire payload is
 * the mo_dds_core v1 envelope (MODS) / chunk frame (MODC) inside an opaque
 * octet-sequence type.
 *
 * No idlc codegen (locked constraint): the sample type is a hand-written
 * TopicDataType whose wire format mirrors the generated sequence<octet>
 * layout (reference: vendored fastddsgen output,
 * third_party/fastdds/test/blackbox/types/Data100kbPubSubTypes.cxx):
 * encapsulation header + int32 length + raw bytes, XCDRv1/PLAIN_CDR. Both
 * ends of a channel run the same backend, so the data_representation
 * parameter is ignored (always the XCDRv1 default).
 *
 * Fast DDS API notes (they differ from Cyclone 0.10.5):
 *   - create_topic FAILS on a duplicate topic name (Cyclone's is a
 *     lookup-on-name), so endpoints and lazy writers share one registry
 *     (name -> fd_topic_entry) instead of creating per endpoint.
 *   - Teardown is strict, not cascading: delete_publisher refuses while
 *     DataWriters are alive, delete_subscriber while DataReaders are
 *     alive, delete_participant while topics/publishers/subscribers are
 *     alive. fd_teardown drains in dependency order.
 *   - take() fills a LoanableSequence; with an owned sequence the samples
 *     are deserialized directly into it and return_loan() is a no-op, but
 *     it is still called (the canonical DDS release).
 *   - Polling: WaitSet + per-reader StatusCondition (data_available).
 *
 * Domain selection: MO_DDS_DOMAIN env (decimal), else the "port" argument
 * (same rule as the Cyclone backend).
 *
 * MIT — mo_dds_app
 */
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <map>
#include <new>
#include <string>
#include <vector>

#include <fastcdr/Cdr.h>

#include <fastdds/dds/core/ReturnCode.hpp>
#include <fastdds/dds/core/condition/Condition.hpp>
#include <fastdds/dds/core/condition/StatusCondition.hpp>
#include <fastdds/dds/core/condition/WaitSet.hpp>
#include <fastdds/dds/core/policy/QosPolicies.hpp>
#include <fastdds/dds/core/status/StatusMask.hpp>
#include <fastdds/dds/domain/DomainParticipant.hpp>
#include <fastdds/dds/domain/DomainParticipantFactory.hpp>
#include <fastdds/dds/domain/qos/DomainParticipantQos.hpp>
#include <fastdds/dds/publisher/DataWriter.hpp>
#include <fastdds/dds/publisher/Publisher.hpp>
#include <fastdds/dds/publisher/qos/DataWriterQos.hpp>
#include <fastdds/dds/publisher/qos/PublisherQos.hpp>
#include <fastdds/dds/subscriber/DataReader.hpp>
#include <fastdds/dds/subscriber/Subscriber.hpp>
#include <fastdds/dds/subscriber/qos/DataReaderQos.hpp>
#include <fastdds/dds/subscriber/qos/SubscriberQos.hpp>
#include <fastdds/dds/topic/Topic.hpp>
#include <fastdds/dds/topic/TopicDataType.hpp>
#include <fastdds/dds/topic/TypeSupport.hpp>
#include <fastdds/dds/topic/qos/TopicQos.hpp>

extern "C" {
#include "mal.h"
#include "mal_ctx.h"
#include "mal_endpoint.h"
#include "mal_message.h"
#include "mal_poller.h"

#include "momaldds/backend_ops.h"
#include "momaldds/mo_dds_core.h"
}

namespace fd = eprosima::fastdds::dds;
namespace fd_rtps = eprosima::fastdds::rtps;

#define FD_TYPE_NAME "MoDDS_Payload"
#define FD_MAX_POLLERS 64

namespace {

/* Hand-written TopicDataType for the opaque mo_dds_core envelope (no idlc
 * codegen — locked constraint). Mirrors the generated sequence<octet> wire
 * layout: encapsulation (4) + int32 length (4) + raw bytes (alignment 1).
 * max_serialized_type_size is the writer-pool floor (Fast DDS 3.6.3 needs a
 * non-zero value — see the constructor comment); per-sample sizing still
 * comes from calculate_serialized_size. */
class MoPayloadType : public fd::TopicDataType {
public:
    std::vector<uint8_t> data;

    MoPayloadType() {
        set_name(FD_TYPE_NAME);
        /* Fast DDS 3.6.3 requires a NON-ZERO floor here, despite the
         * TopicDataType doc suggesting 0 for unbounded fields: the writer
         * pool config carries payload_initial_size = this value, and
         * TopicPayloadPool::get() returns nullptr when it is 0 — the
         * registry proxy then dereferences a null inner pool in
         * reserve_history() (SIGSEGV on the first writer whose topic has
         * no live reader pool; the reader side never hits it because it
         * adds +3). The codec bounds every MODS envelope at
         * MO_DDS_CHUNK_THRESHOLD (larger payloads go through MODC and are
         * one big sample), so the threshold is the principled floor;
         * PREALLOCATED_WITH_REALLOC grows past it on demand. Keep
         * is_bounded() at its false default: a true value would switch
         * the policy to bare PREALLOCATED and reject oversized samples. */
        max_serialized_type_size = MO_DDS_CHUNK_THRESHOLD;
        /* No @key: the framework falls back to MD5 (same as the generated
         * non-keyed types, e.g. Data100kbPubSubType). */
        is_compute_key_provided = false;
    }

    bool serialize(
            const void* const data,
            fd_rtps::SerializedPayload_t& payload,
            fd::DataRepresentationId_t) override {
        const MoPayloadType* p_type = static_cast<const MoPayloadType*>(data);
        try {
            /* Write into the pool-provided buffer; never allocate our own. */
            eprosima::fastcdr::FastBuffer fastbuffer(
                    reinterpret_cast<char*>(payload.data), payload.max_size);
            eprosima::fastcdr::Cdr ser(fastbuffer,
                    eprosima::fastcdr::Cdr::DEFAULT_ENDIAN,
                    eprosima::fastcdr::CdrVersion::XCDRv1);
            payload.encapsulation = ser.endianness() ==
                    eprosima::fastcdr::Cdr::BIG_ENDIANNESS ? CDR_BE : CDR_LE;
            ser.set_encoding_flag(
                    eprosima::fastcdr::EncodingAlgorithmFlag::PLAIN_CDR);
            ser.serialize_encapsulation();
            ser << p_type->data;
            ser.set_dds_cdr_options({0, 0});
            payload.length =
                    static_cast<uint32_t>(ser.get_serialized_data_length());
        } catch (const eprosima::fastcdr::exception::Exception&) {
            return false;
        }
        return true;
    }

    bool deserialize(
            fd_rtps::SerializedPayload_t& payload,
            void* data) override {
        MoPayloadType* p_type = static_cast<MoPayloadType*>(data);
        try {
            eprosima::fastcdr::FastBuffer fastbuffer(
                    reinterpret_cast<char*>(payload.data), payload.length);
            eprosima::fastcdr::Cdr deser(fastbuffer,
                    eprosima::fastcdr::Cdr::DEFAULT_ENDIAN);
            /* Adapts version + encoding to whatever the writer emitted. */
            deser.read_encapsulation();
            payload.encapsulation = deser.endianness() ==
                    eprosima::fastcdr::Cdr::BIG_ENDIANNESS ? CDR_BE : CDR_LE;
            deser >> p_type->data;
        } catch (const eprosima::fastcdr::exception::Exception&) {
            return false;
        }
        return true;
    }

    uint32_t calculate_serialized_size(
            const void* const data,
            fd::DataRepresentationId_t) override {
        const MoPayloadType* p_type = static_cast<const MoPayloadType*>(data);
        /* encapsulation (4) + int32 length (4) + octets (alignment 1). */
        return 4u + 4u + static_cast<uint32_t>(p_type->data.size());
    }

    void* create_data() override {
        return new MoPayloadType();
    }

    void delete_data(void* data) override {
        delete static_cast<MoPayloadType*>(data);
    }

    bool compute_key(
            fd_rtps::SerializedPayload_t& payload,
            fd_rtps::InstanceHandle_t& handle,
            bool force_md5) override {
        static_cast<void>(payload);
        static_cast<void>(handle);
        static_cast<void>(force_md5);
        return false;
    }

    bool compute_key(
            const void* const data,
            fd_rtps::InstanceHandle_t& handle,
            bool force_md5) override {
        static_cast<void>(data);
        static_cast<void>(handle);
        static_cast<void>(force_md5);
        return false;
    }
};

/* One registry entry per topic NAME. Fast DDS create_topic fails on a
 * duplicate name, so both the endpoint readers and the lazy writers go
 * through this single registry (the Cyclone backend gets this for free
 * from dds_create_topic's lookup-on-name semantics). */
struct fd_topic_entry {
    fd::Topic* topic;
    fd::DataWriter* writer; /* lazy: created on first send to this topic */
    std::vector<fd::DataReader*> readers; /* live endpoint readers */
};

struct fd_impl {
    mo_backend_t* backend;
    mal_ctx_t* mal_ctx;
    fd::DomainParticipant* participant;
    fd::Publisher* publisher;
    fd::Subscriber* subscriber;
    fd::DataWriterQos writer_qos;
    fd::DataReaderQos reader_qos;
    std::map<std::string, fd_topic_entry*> topics;
};

struct fd_endpoint {
    fd_topic_entry* entry;
    fd::DataReader* reader;
    mal_endpoint_t* mal_ep;
};

struct fd_poller_cond {
    fd::Condition* cond;
    fd_endpoint* epd;
};

struct fd_poller {
    fd::WaitSet* waitset;
    fd_poller_cond conds[FD_MAX_POLLERS];
    int n_conds;
};

/* The mal binding hooks receive the mo_backend_t* we hand to set_binding;
 * the impl (and all DDS state) lives in backend->impl. */
static fd_impl* fd_impl_of(void* backend) {
    return static_cast<fd_impl*>(static_cast<mo_backend_t*>(backend)->impl);
}

/* Registry lookup; creates the topic entry on first use. Unbounded by
 * design (map), unlike the Cyclone backend's fixed writer array. */
static fd_topic_entry* fd_topic_entry_for(fd_impl* impl, const std::string& name) {
    std::map<std::string, fd_topic_entry*>::iterator it = impl->topics.find(name);
    if (it != impl->topics.end()) {
        return it->second;
    }
    fd_topic_entry* entry = new (std::nothrow) fd_topic_entry();
    if (!entry) {
        return nullptr;
    }
    entry->topic = nullptr;
    entry->writer = nullptr;
    fd::TopicQos tqos;
    entry->topic = impl->participant->create_topic(name, FD_TYPE_NAME, tqos);
    if (!entry->topic) {
        delete entry;
        return nullptr;
    }
    impl->topics[name] = entry;
    return entry;
}

/* Fast DDS teardown is strict (see header): drain writers, then readers,
 * then publisher/subscriber, then topics, then the participant. Idempotent
 * and null-safe; used by fd_bind_destroy and by the create-fail path. */
static void fd_teardown(fd_impl* impl) {
    for (std::map<std::string, fd_topic_entry*>::iterator it = impl->topics.begin();
            it != impl->topics.end(); ++it) {
        fd_topic_entry* entry = it->second;
        if (entry->writer && impl->publisher) {
            impl->publisher->delete_datawriter(entry->writer);
            entry->writer = nullptr;
        }
        if (impl->subscriber) {
            for (size_t i = 0; i < entry->readers.size(); i++) {
                impl->subscriber->delete_datareader(entry->readers[i]);
            }
            entry->readers.clear();
        }
    }
    if (impl->publisher && impl->participant) {
        impl->participant->delete_publisher(impl->publisher);
        impl->publisher = nullptr;
    }
    if (impl->subscriber && impl->participant) {
        impl->participant->delete_subscriber(impl->subscriber);
        impl->subscriber = nullptr;
    }
    for (std::map<std::string, fd_topic_entry*>::iterator it = impl->topics.begin();
            it != impl->topics.end(); ++it) {
        fd_topic_entry* entry = it->second;
        if (entry->topic && impl->participant) {
            impl->participant->delete_topic(entry->topic);
        }
        delete entry;
    }
    impl->topics.clear();
    if (impl->participant) {
        fd::DomainParticipantFactory::get_instance()->delete_participant(
                impl->participant);
        impl->participant = nullptr;
    }
}

static mal_uri_t* fd_create_uri(void* backend, char* id) {
    (void) backend;
    size_t n = strlen(id) + 8;
    char* uri = (char*) malloc(n);
    if (uri) {
        snprintf(uri, n, "dds://%s", id);
    }
    return (mal_uri_t*) uri;
}

static void* fd_create_endpoint(void* backend, mal_endpoint_t* ep) {
    fd_impl* impl = fd_impl_of(backend);
    fd_endpoint* epd = new (std::nothrow) fd_endpoint();
    char* topic;
    if (!epd) {
        return nullptr;
    }
    topic = mo_dds_topic_from_uri(mal_endpoint_get_uri(ep));
    if (!topic) {
        delete epd;
        return nullptr;
    }
    fd_topic_entry* entry = fd_topic_entry_for(impl, topic);
    free(topic);
    if (!entry) {
        delete epd;
        return nullptr;
    }
    epd->reader = impl->subscriber->create_datareader(entry->topic, impl->reader_qos);
    if (!epd->reader) {
        delete epd;
        return nullptr;
    }
    epd->entry = entry;
    epd->mal_ep = ep;
    entry->readers.push_back(epd->reader);
    mal_endpoint_set_endpoint_data(ep, epd);
    return epd;
}

static void fd_destroy_endpoint(void* backend, void** endpoint_p) {
    fd_impl* impl = fd_impl_of(backend);
    fd_endpoint* epd = (fd_endpoint*) *endpoint_p;
    if (!epd) {
        return;
    }
    /* The reader belongs to this endpoint alone: delete it now. The topic
     * is NOT deleted here: the lazy writer (and possibly other endpoints)
     * may still reference it — Fast DDS delete_topic refuses while any
     * entity references it. Topics + writers are reclaimed in
     * fd_bind_destroy, in strict dependency order. (Same caller contract
     * as Cyclone: poller_del_endpoint must run before this, or the
     * WaitSet would hold a dangling condition.) */
    if (epd->reader && impl->subscriber) {
        impl->subscriber->delete_datareader(epd->reader);
    }
    if (epd->entry) {
        std::vector<fd::DataReader*>& readers = epd->entry->readers;
        for (size_t i = 0; i < readers.size(); i++) {
            if (readers[i] == epd->reader) {
                readers.erase(readers.begin() + static_cast<long>(i));
                break;
            }
        }
    }
    delete epd;
    *endpoint_p = nullptr;
}

static void* fd_create_poller(void* backend, mal_poller_t* poller) {
    fd_poller* pd = new (std::nothrow) fd_poller();
    (void) backend;
    if (!pd) {
        return nullptr;
    }
    pd->waitset = new (std::nothrow) fd::WaitSet();
    if (!pd->waitset) {
        delete pd;
        return nullptr;
    }
    pd->n_conds = 0;
    mal_poller_set_poller_data(poller, pd);
    return pd;
}

static void fd_destroy_poller(void* backend, void** poller_p) {
    fd_poller* pd = (fd_poller*) *poller_p;
    (void) backend;
    if (!pd) {
        return;
    }
    if (pd->waitset) {
        for (int i = 0; i < pd->n_conds; i++) {
            pd->waitset->detach_condition(*pd->conds[i].cond);
        }
        delete pd->waitset;
    }
    delete pd;
    *poller_p = nullptr;
}

static int fd_poller_add_endpoint(void* backend, mal_poller_t* poller,
                                  mal_endpoint_t* ep) {
    fd_poller* pd = (fd_poller*) mal_poller_get_poller_data(poller);
    fd_endpoint* epd = (fd_endpoint*) mal_endpoint_get_endpoint_data(ep);
    (void) backend;
    if (!pd || !epd || !epd->reader || pd->n_conds >= FD_MAX_POLLERS) {
        return -1;
    }
    fd::StatusCondition& sc = epd->reader->get_statuscondition();
    sc.set_enabled_statuses(fd::StatusMask::data_available());
    if (pd->waitset->attach_condition(sc) != fd::RETCODE_OK) {
        return -1;
    }
    pd->conds[pd->n_conds].cond = &sc;
    pd->conds[pd->n_conds].epd = epd;
    pd->n_conds++;
    return 0;
}

static int fd_poller_del_endpoint(void* backend, mal_poller_t* poller,
                                  mal_endpoint_t* ep) {
    fd_poller* pd = (fd_poller*) mal_poller_get_poller_data(poller);
    fd_endpoint* epd = (fd_endpoint*) mal_endpoint_get_endpoint_data(ep);
    int i;
    (void) backend;
    if (!pd || !epd) {
        return -1;
    }
    for (i = 0; i < pd->n_conds; i++) {
        if (pd->conds[i].epd == epd) {
            pd->waitset->detach_condition(*pd->conds[i].cond);
            pd->conds[i] = pd->conds[--pd->n_conds];
            break;
        }
    }
    return 0;
}

static int fd_send_message(void* backend, mal_endpoint_t* ep,
                           mal_message_t* msg) {
    fd_impl* impl = fd_impl_of(backend);
    mal_uri_t* uri_to = mal_message_get_uri_to(msg);
    fd_topic_entry* entry;
    char* topic;
    char* buf = nullptr;
    unsigned int len = 0;
    int rc;
    (void) ep;
    if (!uri_to) {
        return -1;
    }
    topic = mo_dds_topic_from_uri(uri_to);
    if (!topic) {
        return -1;
    }
    entry = fd_topic_entry_for(impl, topic);
    free(topic);
    if (!entry) {
        return -1;
    }
    if (!entry->writer) {
        entry->writer =
                impl->publisher->create_datawriter(entry->topic, impl->writer_qos);
        if (!entry->writer) {
            return -1;
        }
    }
    rc = mo_dds_payload_encode(msg, &buf, &len);
    if (rc) {
        return rc;
    }
    MoPayloadType sample;
    sample.data.assign(buf, buf + len);
    free(buf); /* Fast DDS copies into its own pool during write() */
    return entry->writer->write(&sample) == fd::RETCODE_OK ? 0 : -1;
}

static int fd_recv_message(void* backend, mal_endpoint_t* ep,
                           mal_message_t** msg) {
    fd_endpoint* epd = (fd_endpoint*) mal_endpoint_get_endpoint_data(ep);
    fd::LoanableSequence<MoPayloadType> samples(1);
    fd::SampleInfoSeq infos(1);
    fd::ReturnCode_t rc;
    int ret;
    (void) backend;
    if (!epd || !epd->reader || !msg) {
        return -1;
    }
    rc = epd->reader->take(samples, infos, 1);
    if (rc != fd::RETCODE_OK || samples.length() == 0 || !infos[0].valid_data) {
        return -1; /* no sample available (or DDS error) */
    }
    const MoPayloadType& sample = samples[0];
    ret = mo_dds_payload_decode(
            reinterpret_cast<const char*>(sample.data.data()),
            static_cast<unsigned int>(sample.data.size()), msg);
    /* Owned collections deserialize directly into their elements, so this
     * is a no-op here — but it is the canonical DDS release and keeps the
     * loan path correct if the sequence ever borrows from the pool. */
    epd->reader->return_loan(samples, infos);
    return ret;
}

static int fd_poller_wait(void* backend, mal_poller_t* poller,
                          mal_endpoint_t** ep, int timeout) {
    fd_poller* pd = (fd_poller*) mal_poller_get_poller_data(poller);
    fd::ConditionSeq active;
    fd::ReturnCode_t rc;
    int i;
    size_t j;
    (void) backend;
    if (!pd || !ep) {
        return -1;
    }
    /* The mal contract is milliseconds (Cyclone: timeout * 1000000 us). */
    fd::Duration_t dur(timeout / 1000,
            static_cast<uint32_t>((timeout % 1000) * 1000000));
    rc = pd->waitset->wait(active, dur);
    if (rc != fd::RETCODE_OK || active.empty()) {
        return -1; /* timeout (RETCODE_TIMEOUT) or error */
    }
    /* Match the triggered condition back to its endpoint; prefer the
     * recorded pairing, fall back to the first endpoint (defensive,
     * same as the Cyclone backend). */
    for (i = 0; i < pd->n_conds; i++) {
        for (j = 0; j < active.size(); j++) {
            if (active[j] == pd->conds[i].cond) {
                *ep = pd->conds[i].epd->mal_ep;
                return 0;
            }
        }
    }
    if (pd->n_conds > 0) {
        *ep = pd->conds[0].epd->mal_ep;
        return 0;
    }
    return -1;
}

static int fd_destroy_message(void* backend, mal_message_t* message) {
    (void) backend;
    mal_message_destroy(&message, nullptr);
    return 0;
}

/* Binding destroy: mal_ctx_destroy() dispatches here with &ctx->
 * mal_binding_ctx (== our backend). Release the DDS entities only; the
 * impl struct itself is freed by fd_destroy, same ownership split as zmq. */
static int fd_bind_destroy(void** backend_p) {
    mo_backend_t* backend = (mo_backend_t*) *backend_p;
    fd_impl* impl = backend ? (fd_impl*) backend->impl : nullptr;
    if (impl) {
        fd_teardown(impl);
    }
    *backend_p = nullptr;
    return 0;
}

static int fd_bind_start(void* backend) {
    (void) backend;
    return 0;
}

static int fd_bind_stop(void* backend) {
    (void) backend;
    return 0;
}

/* ---- mo_backend_ops lifecycle ------------------------------------------ */

static int fd_create(mo_backend_t* self, const char* hostname, const char* port,
                     mo_service_map_t service_map) {
    fd_impl* impl;
    const char* dom = getenv("MO_DDS_DOMAIN");
    long domain = dom ? strtol(dom, nullptr, 10) : (port ? strtol(port, nullptr, 10) : 0);
    bool ok;
    (void) hostname;
    (void) service_map;
    impl = new (std::nothrow) fd_impl();
    if (!impl) {
        return -1;
    }
    impl->backend = self;
    impl->participant = nullptr;
    impl->publisher = nullptr;
    impl->subscriber = nullptr;
    impl->mal_ctx = mal_ctx_new();
    ok = impl->mal_ctx != nullptr;
    if (ok) {
        fd::DomainParticipantQos pqos;
        impl->participant = fd::DomainParticipantFactory::get_instance()
                ->create_participant(static_cast<fd::DomainId_t>(domain), pqos);
        ok = impl->participant != nullptr;
    }
    if (ok) {
        /* TypeSupport is a shared_ptr<TopicDataType>: hand it ownership of
         * the raw type; register_type copies the handle into the
         * participant, so the local can go away afterwards. */
        fd::TypeSupport ts(new MoPayloadType());
        ok = impl->participant->register_type(ts, FD_TYPE_NAME) == fd::RETCODE_OK;
    }
    if (ok) {
        impl->publisher = impl->participant->create_publisher(fd::PublisherQos());
        ok = impl->publisher != nullptr;
    }
    if (ok) {
        impl->subscriber = impl->participant->create_subscriber(fd::SubscriberQos());
        ok = impl->subscriber != nullptr;
    }
    if (ok) {
        /* B-023 (same rationale as the Cyclone backend): reliable +
         * transient-local + keep-all. The CNES demo apps write their first
         * message from initialize(), which can run before DDS discovery
         * has matched the peer's reader; under the default
         * best-effort/volatile QoS such a sample is silently dropped and
         * the scenario stalls at the first hop. With these policies the
         * writer retains samples until a matched reader acknowledges them,
         * so delivery does not depend on discovery timing. KEEP_ALL is
         * unbounded — fine at demo scale; revisit with a depth limit if
         * production throughput ever needs it. */
        impl->writer_qos.reliability().kind = fd::RELIABLE_RELIABILITY_QOS;
        impl->writer_qos.durability().kind = fd::TRANSIENT_LOCAL_DURABILITY_QOS;
        impl->writer_qos.history().kind = fd::KEEP_ALL_HISTORY_QOS;
        impl->reader_qos.reliability().kind = fd::RELIABLE_RELIABILITY_QOS;
        impl->reader_qos.durability().kind = fd::TRANSIENT_LOCAL_DURABILITY_QOS;
        impl->reader_qos.history().kind = fd::KEEP_ALL_HISTORY_QOS;
        mal_ctx_set_binding(impl->mal_ctx, self, fd_create_uri,
                fd_create_endpoint, fd_destroy_endpoint,
                fd_create_poller, fd_destroy_poller,
                fd_poller_add_endpoint, fd_poller_del_endpoint,
                fd_send_message, fd_recv_message, fd_poller_wait,
                fd_destroy_message, fd_bind_start, fd_bind_stop,
                fd_bind_destroy);
        self->impl = impl;
        return 0;
    }
    /* Ownership (same rule as backend_cyclone.c): once the binding is
     * installed, mal_ctx_destroy() dispatches fd_bind_destroy, which
     * drains the DDS entities — do not release them again here. Before
     * the binding exists, release the pieces directly and skip
     * mal_ctx_destroy (it would dispatch through a NULL binding hook). */
    if (impl->mal_ctx && mal_ctx_get_binding(impl->mal_ctx)) {
        mal_ctx_destroy(&impl->mal_ctx);
        impl->mal_ctx = nullptr;
    } else {
        fd_teardown(impl);
        if (impl->mal_ctx) {
            /* No binding installed: mal_ctx_destroy() would dispatch
             * through a NULL hook, so release the struct directly. */
            free(impl->mal_ctx);
            impl->mal_ctx = nullptr;
        }
    }
    delete impl;
    self->impl = nullptr;
    return -1;
}

static int fd_start(mo_backend_t* self) {
    (void) self;
    return 0;
}

static int fd_stop(mo_backend_t* self) {
    (void) self;
    return 0;
}

static void fd_destroy(mo_backend_t* self) {
    fd_impl* impl = (fd_impl*) self->impl;
    if (!impl) {
        return;
    }
    /* mal_ctx_destroy() dispatches the binding destroy (fd_bind_destroy),
     * which drains the DDS entities in strict order; the impl owns the
     * rest. */
    if (impl->mal_ctx) {
        mal_ctx_destroy(&impl->mal_ctx);
        impl->mal_ctx = nullptr;
    }
    /* Defensive: idempotent no-op when the binding already drained
     * everything (the normal path); covers a missing binding. */
    fd_teardown(impl);
    delete impl;
    self->impl = nullptr;
}

static mal_ctx_t* fd_mal_ctx(mo_backend_t* self) {
    fd_impl* impl = (fd_impl*) self->impl;
    return impl ? impl->mal_ctx : nullptr;
}

} // namespace

extern "C" const mo_backend_ops_t mo_backend_fastdds_ops = {
        "fastdds", fd_create, fd_start, fd_stop, fd_destroy, fd_mal_ctx, nullptr};
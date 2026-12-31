#pragma once
#include <deep_ep/common/compiled.hpp>
#include <deep_ep/layout/ep/token.hpp>

namespace deep_ep::ep32_roce {
constexpr uint32_t qps = 8U;
// Forwarders 0..27 retain their original queue and Count assignments.
// Four quantizers join after releasing their inputs. Leave 28..35 free
// to publish the expert prefixes as soon as Count records arrive.
constexpr uint32_t forwarders = 32U;
constexpr uint32_t firstHelper = 36U;
constexpr uint32_t helpers = 4U;
constexpr __aicore__ __forceinline__ bool ForwardHelper(uint32_t core)
{
    return core >= firstHelper && core < firstHelper + helpers;
}
// Negative alias markers encode a row number and three K bits in FP32.
// Reserve two short stripes above the ordinary expert inbox indices.
constexpr uint32_t shortRows = 128U;
// A tagged task names one immutable (source,token) image and its original
// K slot. Untagged tasks retain the large-source expert/ordinal layout.
constexpr uint32_t frameTag = 1U << 31U, mixedTag = 1U << 30U;
constexpr uint32_t inlineHits = 12U;
// A local 512-byte publication carries a 32-byte header and compact
// source/token/K tasks. The upper tag is implicit for a pure short group.
constexpr uint32_t inlineRows = (512U - 32U) / sizeof(uint16_t);
constexpr __aicore__ __forceinline__ uint32_t FrameRow(uint32_t rank, uint32_t token)
{
    // Tile by 32 tokens so the first wave uses a compact region across
    // sources. XOR rotates the four tile positions without changing K.
    return ((token >> 5U) << 10U) | ((rank << 5U) ^ token);
}
constexpr __aicore__ __forceinline__ uint32_t FrameTask(uint32_t rank, uint32_t entry)
{
    return frameTag | (rank << 10U) | entry;
}
constexpr __aicore__ __forceinline__ bool IsFrame(uint32_t position)
{
    return (position & frameTag) != 0U;
}
// Signed int32 converts directly to FP32 on the vector core. The row
// bound guarantees an exact integer in [-2^24, -1].
constexpr __aicore__ __forceinline__ float RowAlias(uint32_t row, uint32_t slot)
{
    return float(-1 - int32_t((row << 3U) | slot));
}
constexpr __aicore__ __forceinline__ uint32_t AliasKey(float mark)
{
    return uint32_t(-1 - int32_t(mark));
}
constexpr __aicore__ __forceinline__ bool FrameAliases(uint64_t rows)
{
    return rows + 2U * shortRows <= (1U << 21U);
}
constexpr uint32_t bf16Hidden = 4096U;
constexpr uint32_t shortBytes = 6144U;
// Start primary stripes before mirror consumers even when AIVs are shared.
constexpr __aicore__ __forceinline__ uint32_t ExpandRole(uint32_t task)
{
    const uint32_t phase = task / qps;
    return phase < 2U ? 2U * phase : (phase == 2U ? 3U : 1U);
}
// The two generations are exactly representable in FP32. Their negative
// partners cancel in the expert receiver's eight-word frame sum.
constexpr __aicore__ __forceinline__ uint32_t GenerationWord(uint32_t half)
{
    return 0x47800000U | ((half & 65535U) << 7U);
}
constexpr __aicore__ __forceinline__ bool CurrentStripe(uint32_t low, uint32_t high, uint32_t epoch)
{
    return low == GenerationWord(epoch) && high == GenerationWord(epoch >> 16U);
}
constexpr __aicore__ __forceinline__ uint32_t OutputLane(uint32_t core, uint32_t groups, uint32_t lanes)
{
    return core + (core < groups ? lanes : 0U) - groups;
}
struct Stripe { uint32_t begin, end; };
constexpr __aicore__ __forceinline__ Stripe Partition(uint32_t tokens, uint32_t qp)
{
    return {uint32_t(uint64_t(tokens) * qp / qps), uint32_t(uint64_t(tokens) * (qp + 1U) / qps)};
}
constexpr __aicore__ __forceinline__ Stripe Producer(uint32_t b, uint32_t i, uint32_t n)
{
    const uint32_t extra = b % n;
    const uint32_t begin = i * (b / n) + (i < extra ? i : extra);
    return {begin, begin + b / n + (i < extra ? 1U : 0U)};
}
// Rotate alternate strips by half a team so neighbouring experts do not
// leave a single worker with most of the cross-host contributions.
constexpr __aicore__ __forceinline__ Stripe ScatterStrip(uint32_t rows, uint32_t worker,
                                                       uint32_t team, uint32_t strip, uint32_t strips)
{
    const uint32_t lane = (strip & 1U) ? (worker + team / 2U) % team : worker;
    return Producer(rows, strip * team + lane, strips * team);
}
// Six quantizers feed each paired QP. Keep logical rows consecutive per
// producer for the expert ordinal histogram. Store their three fragments in
// phase order so a whole phase is a single contiguous RDMA write.
constexpr uint32_t packLanes = 6U, phases = 3U;
constexpr __aicore__ __forceinline__ uint32_t PhaseLimit(uint32_t n, uint32_t phase)
{
    return !phase ? 0U : phase == 1U ? (n + 23U) / 24U :
           phase == 2U ? (5U * n + 47U) / 48U : (n + packLanes - 1U) / packLanes;
}
constexpr __aicore__ __forceinline__ uint32_t PhaseEnd(uint32_t n, uint32_t phase)
{
    const uint32_t stop = PhaseLimit(n, phase) * packLanes;
    return n < stop ? n : stop;
}
constexpr __aicore__ __forceinline__ Stripe Quantizer(uint32_t bs, uint32_t worker)
{
    const auto stripe = Partition(bs, worker / packLanes);
    const auto part = Producer(stripe.end - stripe.begin, worker % packLanes, packLanes);
    return {stripe.begin + part.begin, stripe.begin + part.end};
}
constexpr __aicore__ __forceinline__ uint32_t WireStart(uint32_t n, uint32_t lane, uint32_t phase)
{
    const uint32_t begin = Producer(n, lane, packLanes).begin;
    const uint32_t before = PhaseLimit(n, phase), limit = PhaseLimit(n, phase + 1U);
    return PhaseEnd(n, phase) + (begin < limit * lane ? begin : limit * lane) - before * lane;
}
// Invert the balanced Producer partition. Empty stripes depend on no core.
constexpr __aicore__ __forceinline__ uint32_t ProducerId(uint32_t t, uint32_t base, uint32_t extra)
{
    const uint32_t split = extra * (base + 1U);
    return t < split ? t / (base + 1U) : extra + (t - split) / base;
}
constexpr __aicore__ __forceinline__ Stripe Producers(Stripe s, uint32_t b, uint32_t n)
{
    if (s.begin == s.end) return {0U, 0U};
    if (b < n) return s;
    const uint32_t base = b / n, extra = b % n;
    return {ProducerId(s.begin, base, extra), ProducerId(s.end - 1U, base, extra) + 1U};
}
// Reserve AIV 0..7 for the paired QPs. Interleave remaining cores across
// stripes so each QP has producers from several parts of the chip.
constexpr __aicore__ __forceinline__ uint32_t PrepackWorker(uint32_t core, uint32_t workers)
{
    const uint32_t i = core - qps;
    return Producer(workers, i % qps, qps).end - 1U - i / qps;
}
// The first row of senders after the eight data QPs runs the last
// quantizer of each stripe. Borrow the last one only if it has no input.
constexpr __aicore__ __forceinline__ uint32_t DirectoryOwner(uint32_t tokens, uint32_t workers)
{
    return workers >= qps && tokens < workers ? 2U * qps - 1U : 0U;
}
struct PrepackLayout {
    uint64_t rx, done, tx, ready, mirror, mirrorDone, routeReady, routeTx, routeRx, routeMirror, end;
};
constexpr __aicore__ __forceinline__ PrepackLayout PlanPrepack(EpServerDedupDataLayout data, uint32_t capacity,
                                                                uint32_t senders)
{
    const uint64_t rx = data.relayOffset;
    // Short routes end with the common QP0 ticket. Long routes still
    // write disjoint segments from the front of routeRx.
    const uint64_t routeRx = rx + uint64_t(capacity) * data.tokenStride;
    const uint64_t size = DispatchDedupAlign(capacity * 32U + 32U, 512U);
    const uint64_t done = routeRx + size - 32U;
    const uint64_t tx = done + 32U + uint64_t(qps) * 512U;
    const uint64_t ready = tx + uint64_t(capacity) * data.tokenStride;
    const uint64_t mirror = DispatchDedupAlign(ready + uint64_t(senders) * phases * 32U, 512U) + qps * 512U;
    const uint64_t mirrorDone = mirror + 2ULL * capacity * data.tokenStride;
    const uint64_t routeReady = mirrorDone + 2U * qps * 512U;
    const uint64_t routeTx = DispatchDedupAlign(routeReady + senders * 32U, 512U);
    return {rx, done, tx, ready, mirror, mirrorDone, routeReady, routeTx, routeRx,
            routeTx + size, routeTx + size + capacity * 32U};
}
constexpr __aicore__ __forceinline__ uint32_t RouteEntry(uint32_t expert, uint32_t ordinal)
{
    return expert | (ordinal << 16U);
}
constexpr __aicore__ __forceinline__ uint32_t RouteExpert(uint32_t word) { return word & 0xffffU; }
constexpr __aicore__ __forceinline__ uint32_t RouteOrdinal(uint32_t word) { return word >> 16U; }
// Compare five rank bits for all eight K slots in parallel.
constexpr __aicore__ __forceinline__ uint32_t RankSlots(uint32_t low, uint32_t mask, uint32_t rank)
{
    const uint32_t want = ((rank & 1U) | ((rank & 2U) << 7U) | ((rank & 4U) << 14U) |
                           ((rank & 8U) << 21U)) * 255U;
    const uint32_t diff = low ^ want;
    const uint32_t halves = diff | (diff >> 16U);
    const uint32_t upper = (mask >> 8U) ^ (0U - (rank >> 4U));
    return mask & ~(halves | (halves >> 8U) | upper) & 255U;
}
// Match both expert and source-local ordinal. Distinct slots can target
// the same rank and a repeated expert can have multiple physical rows.
template <class Index>
__aicore__ __forceinline__ uint32_t SharedSlot(Index index, uint32_t mask, uint32_t position,
                                              uint32_t capacity, uint32_t localExperts, uint32_t rank)
{
    const uint32_t key = RouteEntry(rank * localExperts + (position / capacity) % localExperts, position % capacity);
    for (uint32_t i = 0U; mask; ++i, mask &= mask - 1U)
        if (index[2U * i] == key) return uint32_t(__builtin_ctz(mask));
    return UINT32_MAX;
}
constexpr __aicore__ __forceinline__ uint32_t WireCapacity(uint32_t world, uint32_t group, uint32_t bs, uint32_t capacity)
{
    return world == 32U && group == 8U ? capacity : bs;
}
// Each group of eight reduces to the lane with the source's low three bits.
// The two rank bits above the lane distinguish the four disjoint source sets.
constexpr __aicore__ __forceinline__ uint32_t Owner(uint32_t expertRank, uint32_t source)
{
    return (expertRank & ~7U) | (source & 7U);
}
constexpr __aicore__ __forceinline__ uint32_t Role(uint32_t rank, uint32_t source)
{
    return (rank ^ source) >> 3U;
}
constexpr __aicore__ __forceinline__ uint32_t LaneToken(uint32_t qp, uint32_t row)
{
    return (row / 8U) * 64U + qp * 8U + row % 8U;
}
constexpr __aicore__ __forceinline__ uint32_t LaneRows(uint32_t bs, uint32_t qp)
{
    const uint32_t tail = bs % 64U, first = qp * 8U;
    return bs / 64U * 8U + (tail <= first ? 0U : tail - first < 8U ? tail - first : 8U);
}
// Two remote waves prime the inter-host path. Interleave a local wave
// before the next remote wave so neither local half starves behind W7.
// Both the compressor and the SQ owner visit buckets in this order.
constexpr __aicore__ __forceinline__ uint32_t MemberOrder(uint32_t g)
{
    const uint32_t pair = g >> 1U;
    const uint32_t bucket = pair == 0U || pair == 15U ? pair :
                            (pair & 1U) ? pair + 1U : pair - 1U;
    return 2U * bucket + (g & 1U);
}
// Buckets 0..2 start directly from the expert tensor. After that,
// dedicate one helper to each remote half. The queue owner encodes
// only its share of local buckets while the remote rows are in flight.
constexpr __aicore__ __forceinline__ uint32_t EncoderBuckets(uint32_t helper)
{
    uint32_t mask = 0U;
    for (uint32_t g = 3U; g < 32U; ++g) {
        const uint32_t owner = (g & 2U) ? g % 3U : g & 1U;
        if (owner == helper) mask |= 1U << g;
    }
    return mask;
}
// A helper produces the bucket. The queue still has exactly one writer.
constexpr __aicore__ __forceinline__ bool Assisted(uint32_t group)
{
    constexpr uint32_t assisted = EncoderBuckets(0U) | EncoderBuckets(1U);
    return (assisted & (1U << group)) != 0U;
}
// Remote roles 2 and 3 need early visibility even when a helper staged
// every row. Only the local helper buckets may omit the in-band epoch.
constexpr __aicore__ __forceinline__ bool OrderedDense(uint32_t group)
{
    return (group & 2U) && Assisted(group);
}
constexpr __aicore__ __forceinline__ bool RemoteFrames(uint32_t group)
{
    return group >= 4U && !(group & 2U);
}
constexpr __aicore__ __forceinline__ uint32_t ReadyPrefix(uint32_t mask, uint32_t arrived)
{
    const uint32_t missing = mask & ~arrived;
    return mask & ((missing & (0U - missing)) - 1U);
}
constexpr __aicore__ __forceinline__ uint64_t LaneWave(uint32_t wave)
{
    return 255ULL << (wave * 8U);
}
// For up to two rows per lane, teams 2 and 3 can feed the other
// half while teams 0 and 1 accumulate the owner's rows. Only the
// producer changes. The lane, token and cross-host SQ stay fixed.
constexpr __aicore__ __forceinline__ uint32_t RelayTeam(uint32_t bs, uint32_t team)
{
    return bs <= 2U * qps ? team ^ 2U : team;
}
// All four teams can start on wave zero. Each owns a contiguous pair
// in every eight-row window, with its own payload reservation and QP.
constexpr __aicore__ __forceinline__ uint32_t ReturnStart(uint32_t n, uint32_t team)
{
    return team * (n <= 4U ? 1U : 2U);
}
constexpr __aicore__ __forceinline__ uint64_t ReturnRows(uint32_t n, uint32_t team)
{
    return (0x0101010101010101ULL * (n <= 4U ? 1U : 3U)) << ReturnStart(n, team);
}
// Short sources fit a single token on each of 16 owners. For <= 8 tokens
// use separate relay cores so the two halves can both start immediately.
constexpr __aicore__ __forceinline__ uint32_t ShortGatherMask(uint32_t owner, uint32_t relay)
{
    const uint32_t a = owner < 16U ? owner : 16U;
    const uint32_t b = relay < 16U ? relay : 16U;
    const uint32_t shift = owner <= 8U && relay <= 8U ? 8U : 0U;
    return ((1U << a) - 1U) | (((1U << b) - 1U) << shift);
}
constexpr __aicore__ __forceinline__ uint32_t ShortRelayTeam(uint32_t owner, uint32_t relay, uint32_t team)
{
    return owner <= 8U && relay <= 8U ? team ^ 1U : team;
}
// Cores 24..31 begin local output immediately. The unused prefix cores
// form a dense sender team with 32..55, without a task counter or barrier.
constexpr __aicore__ __forceinline__ uint32_t ShortSender(uint32_t core, uint32_t gather)
{
    if (core >= 32U) return core - 8U - __builtin_popcount(gather);
    return core - __builtin_popcount(gather & ((1U << core) - 1U));
}

// Local relays keep full windows for UDMA aggregation. Split early and
// late work between them instead of giving one team the entire tail.
constexpr __aicore__ __forceinline__ uint64_t LocalRelayRows(uint32_t team, uint32_t tokens = UINT32_MAX)
{
    // Short sources send one MTE row at a time. Stripe the four rows
    // of a lane over both teams without splitting any aggregated PUT.
    if (tokens <= 32U) return 5ULL << team;
    return 0x00ff00ff00ff00ffULL << (8U * team);
}
constexpr __aicore__ __forceinline__ uint32_t OutputRow(uint32_t team, bool compact)
{
    // On compact teams 24..31 have no preceding scatter. On full teams
    // 32..39 finish scatter without a relay. Both can start row zero.
    if (compact) return team == 3U ? 0U : team == 4U ? 1U : 4U;
    return team == 4U ? 0U : team + 1U;
}
// Keep four-row claims for throughput. In the second half of a full
// lane take one pair per claim, never splitting a shared return footer.
constexpr __aicore__ __forceinline__ uint32_t OutputStart(uint32_t job)
{
    return job < 8U ? 4U * job : 32U + 2U * (job - 8U);
}
constexpr __aicore__ __forceinline__ uint32_t OutputMask(uint32_t start)
{
    return (start < 32U ? 15U : 3U) << (start & 7U);
}
// After probing a younger wave, revisit the oldest pending one before
// looking farther ahead. Every live wave still gets a turn on a stall.
constexpr __aicore__ __forceinline__ uint64_t MissedWindow(uint64_t todo, uint64_t tried, uint32_t first)
{
    return (tried & ~LaneWave(uint32_t(__builtin_ctzll(todo)) >> 3U)) | LaneWave(first >> 3U);
}
// Four bits per K-reduced row. Zero means absent, one is uncompressed.
constexpr __aicore__ __forceinline__ uint32_t RunField(uint32_t j, uint32_t frames)
{
    return (frames ? frames : 1U) << (4U * (j & 7U));
}
constexpr __aicore__ __forceinline__ uint32_t RunFormat(uint32_t fields, uint32_t j)
{
    return (fields >> (4U * (j & 7U))) & 15U;
}
constexpr __aicore__ __forceinline__ uint32_t RunMask(uint32_t formats)
{
    const uint32_t pairs = formats | (formats >> 1U);
    const uint32_t bits = (pairs | (pairs >> 2U)) & 0x11111111U;
    const uint32_t byte = (bits | (bits >> 3U)) & 0x03030303U;
    const uint32_t half = (byte | (byte >> 6U)) & 0x000f000fU;
    return (half | (half >> 12U)) & 255U;
}

constexpr __aicore__ __forceinline__ uint32_t RowBytes(uint32_t format, uint32_t width)
{
    return format == 1U ? width * 2U : format * 512U;
}
constexpr __aicore__ __forceinline__ uint32_t FrameCount(uint32_t bytes)
{
    const uint32_t n = (bytes + 503U) / 504U;
    return n < 16U ? n : 17U;
}
// All offsets are relative to the selected symmetric window. Never use a
// rank's actual BS as a pitch. Keep immutable TX records until the SQ drains.
struct ReduceLayout {
    static constexpr uint32_t rows = 512U, slots = 8U, raw = bf16Hidden * 2U;
    static constexpr uint32_t planStride = 64U * 64U;
    static constexpr uint64_t base = 3ULL << 30U;
    static constexpr uint64_t member = base;
    static constexpr uint64_t memberFlag = member + 4ULL * rows * slots * raw;
    static constexpr uint64_t halfData = memberFlag + 4ULL * rows * slots * 32U;
    static constexpr uint64_t halfFlag = halfData + 2ULL * rows * raw;
    static constexpr uint64_t routes = halfFlag + 2ULL * rows * 32U;
    static constexpr uint64_t routeFlag = routes + 4ULL * qps * planStride;
    static constexpr uint64_t tx = routeFlag + 4ULL * qps * 32U;
    // Right-align each RoCE write so the final 512 B packet always
    // terminates in the same cache line, independent of compression.
    // A pair consumes two TX slots. Its first row needs no epoch pad.
    // RX reserves the worst case at every anchor, so an arriving body
    // can never overwrite another token's polled generation word.
    static constexpr uint32_t txStride = raw + 512U;
    static constexpr uint32_t returnStride = raw + txStride;
    static constexpr uint64_t rx = tx + rows * txStride;
    static constexpr __aicore__ __forceinline__ uint32_t ReturnBytes(uint32_t packed, uint32_t width)
    {
        return packed ? packed * 512U : (width / 256U + 1U) * 512U;
    }
    static constexpr __aicore__ __forceinline__ uint32_t ReturnOffset(uint32_t slot, uint32_t bytes)
    {
        return (slot + 1U) * returnStride - bytes;
    }
    static constexpr __aicore__ __forceinline__ bool CanPair(uint32_t j, uint32_t ready)
    {
        return !(j & 1U) && (ready & (2U << (j & 7U)));
    }
    // The last row is anchored at its own footer. A paired predecessor
    // is contiguous immediately before it, without padding for raw BF16.
    static constexpr __aicore__ __forceinline__ uint32_t ReadOffset(
        uint32_t slot, uint32_t j, uint32_t formats, uint32_t predecessors, uint32_t width)
    {
        const uint32_t format = RunFormat(formats, j);
        if (!(predecessors & (1U << (j & 7U)))) {
            return ReturnOffset(slot, ReturnBytes(format == 1U ? 0U : format, width));
        }
        const uint32_t tail = RunFormat(formats, j + 1U);
        return ReturnOffset(slot + 1U, RowBytes(format, width) + ReturnBytes(tail == 1U ? 0U : tail, width));
    }
    // Raw rows keep their original slot. The dense region contains only
    // encodable rows, in (token,K) order, for one producer and one wave.
    static constexpr uint32_t groups = 32U, denseRows = 128U;
    static constexpr uint32_t directories = 8U * groups, directoryBytes = 1024U;
    static constexpr uint64_t denseStride = uint64_t(denseRows) * 15U * 512U;
    static constexpr uint64_t txDirectory = rx + rows * returnStride;
    static constexpr uint64_t rxDirectory = txDirectory + directories * directoryBytes;
    static constexpr uint64_t stage = rxDirectory + directories * directoryBytes;
    static constexpr uint64_t dense = stage + directories * denseStride;
    // A compressed prefix has a private format map and SO record, both
    // immutable until Quiet. MTE frames never alias the raw or dense lanes.
    static constexpr uint32_t frameStride = 17U * 512U;
    static constexpr uint64_t frames = dense + directories * denseStride;
    static constexpr uint64_t halfTx = frames + 4ULL * rows * slots * frameStride;
    static constexpr uint64_t halfTxFlag = halfTx + 2ULL * rows * raw;
    static constexpr uint64_t sharedIndex = halfTxFlag + 2ULL * rows * 32U;
    // Per shard: 4096 jobs, two directory words per lane, up to
    // seven padding words per lane, and a private final ready record.
    static constexpr uint32_t shardRows = 4096U, shardStride = 16896U;
    static constexpr uint64_t soloTx = sharedIndex + 32ULL * shardStride;
    static constexpr uint64_t relayFrames = soloTx + 16ULL * rows * txStride;
    static constexpr uint64_t shortHalf = relayFrames + rows * frameStride;
    static constexpr __aicore__ __forceinline__ uint64_t RelayFrame(uint32_t token)
    {
        return relayFrames + token * frameStride;
    }
    static constexpr uint64_t end = shortHalf + 2ULL * 32U * frameStride;
    static constexpr __aicore__ __forceinline__ uint64_t HalfFrame(uint32_t role, uint32_t token)
    {
        return shortHalf + ((role >> 1U) * 32U + token) * frameStride;
    }
    static constexpr __aicore__ __forceinline__ uint32_t Slot(uint32_t role, uint32_t t, uint32_t k)
    {
        return (role * rows + t) * slots + k;
    }
    static constexpr __aicore__ __forceinline__ uint32_t Group(uint32_t role, uint32_t t)
    {
        return (t >> 6U) * 4U + (3U - role);
    }
    static constexpr __aicore__ __forceinline__ uint32_t Directory(uint32_t peer, uint32_t g)
    {
        return (peer & 7U) * groups + g;
    }
};
// Short sources interleave whole tokens across the eight lanes.
// A route header always carries the actual source length, even on empty lanes.
struct Lane {
    uint32_t first, count, slices, part, step;
    constexpr __aicore__ __forceinline__ uint32_t token(uint32_t j) const {
        return step ? first + step * j : LaneToken(first, j);
    }
    constexpr __aicore__ __forceinline__ uint32_t index(uint32_t j) const {
        return token(j) * slices + part;
    }
    // Keep each lane contiguous for a single strided footer snapshot.
    constexpr __aicore__ __forceinline__ uint32_t ReturnSlot(uint32_t j) const {
        return step == qps ? first * (32U / qps) + j : index(j);
    }
};
constexpr __aicore__ __forceinline__ Lane SourceLane(uint32_t n, uint32_t q)
{
    if (n > 32U) return {q, LaneRows(n, q), 1U, 0U, 0U};
    return {q, (n + 7U - q) / 8U, 1U, 0U, 8U};
}

// EP32 direct rows never need the legacy FIRST_HOP index. Keep the four
// source lengths and their immutable, lane-major folds in that handle tensor.
// Capacity sets the pitch even when a different source supplies every role.
// Each source has its own writer and a full DMA block, including empty sources.
constexpr uint32_t foldHeaderBytes = 4U * 32U;
constexpr __aicore__ __forceinline__ uint32_t FoldPitch(uint32_t capacity)
{
    const uint32_t rows = capacity <= 32U ? (capacity + 7U) / 8U : ((capacity + 63U) / 64U) * 8U;
    return (rows * 40U + 31U) & ~31U;
}
constexpr __aicore__ __forceinline__ uint32_t FoldLane(uint32_t capacity, uint32_t role, uint32_t q)
{
    return foldHeaderBytes + (role * (capacity < qps ? capacity : qps) + q) * FoldPitch(capacity);
}
constexpr __aicore__ __forceinline__ uint32_t FoldRow(uint32_t capacity, uint32_t role, uint32_t n, uint32_t t)
{
    const uint32_t lane = n <= 32U ? t & 7U : (t >> 3U) & 7U;
    const uint32_t row = n <= 32U ? t >> 3U : (t >> 6U) * 8U + (t & 7U);
    return FoldLane(capacity, role, lane) + 40U * row;
}
// Each of the original 28 bitmap lanes has two independent 16 B halves.
// The short team writes one half per AIV, the long team writes both.
// Interleave 32-byte blocks so the two Combine indexers can fetch the
// active prefix in one read. No atomics or cross-core publication.
constexpr uint32_t soloReceivers = 28U, soloBase = 768U, soloVersion = 1U << 30U;
constexpr uint32_t soloMin = 256U, soloFlag = 1U << 16U;
constexpr __aicore__ __forceinline__ uint32_t SoloBytes(uint32_t rows)
{
    return ((rows + soloReceivers * 256U - 1U) / (soloReceivers * 256U)) * soloReceivers * 32U;
}
constexpr __aicore__ __forceinline__ uint32_t SoloIndex(uint32_t j)
{
    return (j & ~255U) | ((j & 1U) << 7U) | ((j >> 1U) & 127U);
}
constexpr __aicore__ __forceinline__ uint32_t SoloWord(uint32_t row)
{
    const uint32_t j = row / soloReceivers;
    return ((j / 256U) * soloReceivers + row % soloReceivers) * 8U + ((SoloIndex(j) >> 5U) & 7U);
}
constexpr __aicore__ __forceinline__ uint32_t SoloBit(uint32_t row)
{
    return 1U << ((row / (2U * soloReceivers)) & 31U);
}
constexpr __aicore__ __forceinline__ bool SoloRow(uint32_t slots)
{
    const uint32_t remote = slots >> 16U;
    return remote && !(remote & (remote - 1U));
}
constexpr __aicore__ __forceinline__ uint32_t SoloHeader(uint32_t rank, uint32_t count, uint32_t mask, uint32_t high)
{
    const uint32_t remote = mask & ((high >> 8U) ^ (0U - (rank >> 4U)));
    return count >= soloMin && remote && !(remote & (remote - 1U)) ? soloFlag : 0U;
}
static_assert(ReduceLayout::end <= kEpServerDedupWindowUsableBytes, "EP32 paired reduction exceeds bank");
}  // namespace deep_ep::ep32_roce

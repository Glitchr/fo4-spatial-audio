#include "test_framework.h"
#include "core/filter_svf.h"
#include "core/submix_graph.h"

#include <algorithm>

using namespace fo4_spatial;

namespace {

bool HasTransition(
    const std::vector<PromotionTransition>& transitions,
    uint64_t voiceId,
    PromotionAction action) {
    return std::any_of(transitions.begin(), transitions.end(), [&](const PromotionTransition& t) {
        return t.voiceId == voiceId && t.action == action;
    });
}

} // namespace

TEST_CASE(SubmixGraph_FullGainChainAndLivePropagation) {
    SubmixGraph graph;
    std::vector<PromotionTransition> tr;

    constexpr uint64_t kMaster = 1;
    constexpr uint64_t kMasterSub = 2;
    constexpr uint64_t kCatSub = 3;
    constexpr uint64_t kSrc = 10;

    Seqlock<VoiceSnapshot> snapLock;
    graph.AddVoice(kMaster, VoiceKind::Mastering, 2);
    graph.AddVoice(kMasterSub, VoiceKind::Submix, 2);
    graph.AddVoice(kCatSub, VoiceKind::Submix, 2);
    graph.AddVoice(kSrc, VoiceKind::Source, 2, &snapLock);

    graph.SetOutputVoices(kMasterSub, {{kMaster, false}}, tr);
    graph.SetOutputVoices(kCatSub, {{kMasterSub, false}}, tr);
    graph.SetOutputVoices(kSrc, {{kCatSub, false}}, tr);

    graph.SetVolume(kSrc, 0.5f, kXAudio2CommitNow, tr);
    graph.SetChannelVolumes(kSrc, {0.8f, 0.8f}, kXAudio2CommitNow, tr);
    graph.SetVolume(kCatSub, 0.6f, kXAudio2CommitNow, tr);
    float catEdge[4] = {0.5f, 0.0f, 0.0f, 0.5f}; // L1 avg = 0.5
    graph.SetSubmixOutputMatrix(kCatSub, kMasterSub, catEdge, 2, 2, -1, kXAudio2CommitNow, tr);
    graph.SetVolume(kMasterSub, 0.8f, kXAudio2CommitNow, tr);
    graph.SetVolume(kMaster, 0.9f, kXAudio2CommitNow, tr);

    Vec3 pos[2] = {{1.0f, 2.0f, -3.0f}, {1.0f, 2.0f, -3.0f}};
    float dry[2] = {0.5f, 0.5f};
    graph.SetSource3DState(kSrc, kCatSub, pos, dry, kXAudio2CommitNow, tr);

    const float expected = (0.5f * 0.8f) * 0.5f * (0.6f * 0.5f * 0.8f * 0.9f);
    VoiceSnapshot snap = snapLock.Load();
    REQUIRE(snap.promoted);
    REQUIRE_NEAR(snap.channelGain[0], expected, 1e-6f);
    REQUIRE_NEAR(snap.channelGain[1], expected, 1e-6f);

    // Changing MasteringVoice volume immediately propagates to upstream SourceVoice snapshot
    graph.SetVolume(kMaster, 0.45f, kXAudio2CommitNow, tr);
    snap = snapLock.Load();
    REQUIRE_NEAR(snap.channelGain[0], expected * 0.5f, 1e-6f);

    // Changing CategorySubmix channelVolumes propagates immediately
    graph.SetChannelVolumes(kCatSub, {0.5f, 0.5f}, kXAudio2CommitNow, tr);
    snap = snapLock.Load();
    REQUIRE_NEAR(snap.channelGain[0], expected * 0.25f, 1e-6f);
}

TEST_CASE(SubmixGraph_EffectClassificationAndDisableEffect) {
    // VolumeMeter (2.7, 2.9, FriendlyName) -> non-blocking
    EffectGuid dummyGuid{1, 2, 3, {4, 5, 6, 7, 8, 9, 10, 11}};
    auto m27 = ClassifyEffect(kClsidAudioVolumeMeter27, L"");
    REQUIRE(m27.isMeter && !m27.isReverb && !m27.hasAudibleEffect);
    auto m29 = ClassifyEffect(kClsidAudioVolumeMeter29, L"");
    REQUIRE(m29.isMeter && !m29.isReverb && !m29.hasAudibleEffect);
    auto mName = ClassifyEffect(dummyGuid, L"XAudio2 VolumeMeter");
    REQUIRE(mName.isMeter && !mName.isReverb && !mName.hasAudibleEffect);

    // Reverb (CLSID + FriendlyName) -> isReverb = true
    auto revClsid = ClassifyEffect(kClsidAudioReverb27, L"");
    REQUIRE(revClsid.isReverb && revClsid.hasAudibleEffect);
    auto revName = ClassifyEffect(dummyGuid, L"Custom Reverb FX");
    REQUIRE(revName.isReverb && revName.hasAudibleEffect);

    // Unknown DSP -> audible non-reverb FX
    auto eqFx = ClassifyEffect(dummyGuid, L"PipBoyEQ");
    REQUIRE(!eqFx.isMeter && !eqFx.isReverb && eqFx.hasAudibleEffect);

    // Verify graph promotion behavior with each effect class
    SubmixGraph graph;
    std::vector<PromotionTransition> tr;
    Seqlock<VoiceSnapshot> snapLock;

    graph.AddVoice(1, VoiceKind::Mastering, 2);
    graph.AddVoice(2, VoiceKind::Submix, 2); // Meter-only submix
    graph.AddVoice(3, VoiceKind::Submix, 2); // Reverb submix
    graph.AddVoice(4, VoiceKind::Submix, 2); // Audible FX submix
    graph.AddVoice(10, VoiceKind::Source, 1, &snapLock);

    graph.SetEffectChain(2, {{true, m27}}, tr);
    graph.SetEffectChain(3, {{true, revClsid}}, tr);
    graph.SetEffectChain(4, {{true, eqFx}}, tr);

    Vec3 pos[2] = {{2.0f, 0.0f, -2.0f}, {2.0f, 0.0f, -2.0f}};
    float dry[2] = {0.8f, 0.8f};

    // Through meter-only submix -> promoted
    graph.SetOutputVoices(10, {{2, false}}, tr);
    graph.SetSource3DState(10, 2, pos, dry, kXAudio2CommitNow, tr);
    REQUIRE(snapLock.Load().promoted);

    // Through reverb submix -> ALWAYS blocked even if bypassEffectSubmixes == true
    graph.SetBypassEffectSubmixes(true, tr);
    graph.SetOutputVoices(10, {{3, false}}, tr);
    graph.SetSource3DState(10, 3, pos, dry, kXAudio2CommitNow, tr);
    REQUIRE(!snapLock.Load().promoted);

    // Through audible non-reverb FX submix -> blocked when bypass == false
    graph.SetBypassEffectSubmixes(false, tr);
    graph.SetOutputVoices(10, {{4, false}}, tr);
    graph.SetSource3DState(10, 4, pos, dry, kXAudio2CommitNow, tr);
    REQUIRE(!snapLock.Load().promoted);

    // bypass == true allows promotion through audible non-reverb FX
    graph.SetBypassEffectSubmixes(true, tr);
    REQUIRE(snapLock.Load().promoted);

    // DisableEffect clears audible FX cleanly even with bypass == false
    graph.SetBypassEffectSubmixes(false, tr);
    REQUIRE(!snapLock.Load().promoted);
    graph.DisableEffect(4, 0, kXAudio2CommitNow, tr);
    REQUIRE(snapLock.Load().promoted);
}

TEST_CASE(SubmixGraph_AllSixDeferredOpsAndCommitAll) {
    SubmixGraph graph;
    std::vector<PromotionTransition> tr;
    Seqlock<VoiceSnapshot> snapLock;

    graph.AddVoice(1, VoiceKind::Mastering, 2);
    graph.AddVoice(2, VoiceKind::Submix, 2);
    graph.AddVoice(10, VoiceKind::Source, 1, &snapLock);

    EffectGuid fxGuid{9, 9, 9, {1, 2, 3, 4, 5, 6, 7, 8}};
    auto fx = ClassifyEffect(fxGuid, L"HelmetFilter");
    graph.SetEffectChain(2, {{true, fx}}, tr); // starts enabled -> blocks promotion

    graph.SetOutputVoices(2, {{1, false}}, tr);
    graph.SetOutputVoices(10, {{2, true}}, tr);

    Vec3 pos0[2] = {{1.0f, 0.0f, -1.0f}, {1.0f, 0.0f, -1.0f}};
    float dry0[2] = {1.0f, 1.0f};
    graph.SetSource3DState(10, 2, pos0, dry0, kXAudio2CommitNow, tr);
    REQUIRE(!snapLock.Load().promoted);

    // Stage all 6 deferred ops across OperationSet 1 and OperationSet 2
    graph.DisableEffect(2, 0, /*opSet=*/1, tr);                                     // 1. DisableEffect
    graph.SetVolume(10, 0.5f, /*opSet=*/1, tr);                                     // 2. SetVolume
    graph.SetChannelVolumes(10, {0.8f}, /*opSet=*/1, tr);                           // 3. SetChannelVolumes
    float subMat[4] = {0.5f, 0.0f, 0.0f, 0.5f};
    graph.SetSubmixOutputMatrix(2, 1, subMat, 2, 2, -1, /*opSet=*/2, tr);           // 4. SetOutputMatrix (submix)
    FilterParams flt{0u, 0.4f, 1.0f, true};
    graph.SetOutputFilterParameters(10, 2, flt, /*opSet=*/2, tr);                   // 5. SetOutputFilterParameters

    // Nothing mutated yet before commit
    REQUIRE(!snapLock.Load().promoted);
    REQUIRE(!snapLock.Load().outputFilter.enabled);

    // Commit opSet 1 only: effect disabled, vol=0.5, chVol=0.8 -> promoted with gain 0.4; opSet 2 still staged!
    graph.CommitChanges(1, tr);
    VoiceSnapshot s1 = snapLock.Load();
    REQUIRE(s1.promoted);
    REQUIRE_NEAR(s1.channelGain[0], 0.4f, 1e-6f);
    REQUIRE(!s1.outputFilter.enabled);

    // Stage opSet 3 (EnableEffect to re-block), plus opSet 2 is still pending; verify XAUDIO2_COMMIT_ALL (0) commits in FIFO order!
    graph.EnableEffect(2, 0, /*opSet=*/3, tr);                                      // 6. EnableEffect
    graph.DisableEffect(2, 0, /*opSet=*/3, tr);                                     // followed by DisableEffect in FIFO order

    graph.CommitChanges(kXAudio2CommitAll, tr);
    VoiceSnapshot sAll = snapLock.Load();
    REQUIRE(sAll.promoted);
    REQUIRE_NEAR(sAll.channelGain[0], 0.2f, 1e-6f); // 0.4 * subMat(0.5) = 0.2
    REQUIRE(sAll.outputFilter.enabled);
    REQUIRE_NEAR(sAll.outputFilter.frequency, 0.4f, 1e-6f);
}

TEST_CASE(SubmixGraph_OverflowBudgetHysteresisAndSplitStereoSlotCost) {
    SubmixGraph graph;
    std::vector<PromotionTransition> tr;

    graph.AddVoice(1, VoiceKind::Mastering, 2);
    Seqlock<VoiceSnapshot> s1, s2, s3;
    graph.AddVoice(11, VoiceKind::Source, 1, &s1);
    graph.AddVoice(12, VoiceKind::Source, 1, &s2);
    graph.AddVoice(13, VoiceKind::Source, 1, &s3);

    graph.SetDynamicBudget(2, tr);

    Vec3 p[2] = {{1.0f, 0.0f, -1.0f}, {1.0f, 0.0f, -1.0f}};
    float g1[2] = {0.9f, 0.9f};
    float g2[2] = {0.7f, 0.7f};
    float g3[2] = {0.2f, 0.2f};

    graph.SetSource3DState(11, 1, p, g1, 0, tr);
    graph.SetSource3DState(12, 1, p, g2, 0, tr);
    graph.SetSource3DState(13, 1, p, g3, 0, tr);

    REQUIRE(s1.Load().promoted);
    REQUIRE(s2.Load().promoted);
    REQUIRE(!s3.Load().promoted);

    // Raise #3 from 0.2 to 0.71: within +15% hysteresis band of #2 (0.7 * 1.15 = 0.805) -> NO thrash!
    float g3Mid[2] = {0.71f, 0.71f};
    tr.clear();
    graph.SetSource3DState(13, 1, p, g3Mid, 0, tr);
    REQUIRE(s1.Load().promoted);
    REQUIRE(s2.Load().promoted);
    REQUIRE(!s3.Load().promoted);
    REQUIRE(tr.empty());

    // Raise #3 to 0.95: beats #2's hysteresis -> demotes #2 (RestoreMatrix) and promotes #3 (ZeroNonLfeMatrix)
    float g3High[2] = {0.95f, 0.95f};
    tr.clear();
    graph.SetSource3DState(13, 1, p, g3High, 0, tr);
    REQUIRE(s1.Load().promoted);
    REQUIRE(!s2.Load().promoted);
    REQUIRE(s3.Load().promoted);
    REQUIRE(HasTransition(tr, 12, PromotionAction::RestoreMatrix));
    REQUIRE(HasTransition(tr, 13, PromotionAction::ZeroNonLfeMatrix));

    // Split-stereo slotCost = 2 test with dynamicBudget = 3:
    // Two 2-ch Split voices (0.9, 0.7) + one mono voice (0.5) -> SplitA (2) + MonoC (1) promoted, SplitB demoted!
    SubmixGraph splitGraph;
    splitGraph.AddVoice(1, VoiceKind::Mastering, 2);
    Seqlock<VoiceSnapshot> spA, spB, monoC;
    splitGraph.AddVoice(21, VoiceKind::Source, 2, &spA);
    splitGraph.AddVoice(22, VoiceKind::Source, 2, &spB);
    splitGraph.AddVoice(23, VoiceKind::Source, 1, &monoC);

    splitGraph.SetStereoEmitterMode(StereoEmitterMode::Split, tr);
    splitGraph.SetDynamicBudget(3, tr);

    float ga[2] = {0.9f, 0.9f};
    float gb[2] = {0.7f, 0.7f};
    float gc[2] = {0.5f, 0.5f};
    splitGraph.SetSource3DState(21, 1, p, ga, 0, tr);
    splitGraph.SetSource3DState(22, 1, p, gb, 0, tr);
    splitGraph.SetSource3DState(23, 1, p, gc, 0, tr);

    REQUIRE(spA.Load().promoted);
    REQUIRE(!spB.Load().promoted);
    REQUIRE(monoC.Load().promoted);

    // Budget = 0 demotes all voices cleanly and emits RestoreMatrix
    tr.clear();
    splitGraph.SetDynamicBudget(0, tr);
    REQUIRE(!spA.Load().promoted);
    REQUIRE(!spB.Load().promoted);
    REQUIRE(!monoC.Load().promoted);
    REQUIRE(HasTransition(tr, 21, PromotionAction::RestoreMatrix));
    REQUIRE(HasTransition(tr, 23, PromotionAction::RestoreMatrix));
}

TEST_CASE(SubmixGraph_CycleProtectionAndRemoveVoiceCleanup) {
    SubmixGraph graph;
    std::vector<PromotionTransition> tr;
    Seqlock<VoiceSnapshot> snapLock;

    graph.AddVoice(1, VoiceKind::Mastering, 2);
    graph.AddVoice(2, VoiceKind::Submix, 2);
    graph.AddVoice(3, VoiceKind::Submix, 2);
    graph.AddVoice(10, VoiceKind::Source, 1, &snapLock);

    // Deliberate cycle: 2 -> 3 -> 2
    graph.SetOutputVoices(2, {{3, false}}, tr);
    graph.SetOutputVoices(3, {{2, false}}, tr);
    graph.SetOutputVoices(10, {{2, false}}, tr);

    Vec3 p[2] = {{1.0f, 0.0f, -1.0f}, {1.0f, 0.0f, -1.0f}};
    float g[2] = {0.8f, 0.8f};
    graph.SetSource3DState(10, 2, p, g, 0, tr);
    REQUIRE(!snapLock.Load().promoted);

    // Break cycle -> voice promotes cleanly
    graph.SetOutputVoices(3, {{1, false}}, tr);
    REQUIRE(snapLock.Load().promoted);

    // RemoveVoice publishes promoted=false to snapshotTarget before removal
    graph.RemoveVoice(10, tr);
    REQUIRE(!snapLock.Load().promoted);
}

TEST_CASE(SubmixGraph_OutputFilterPerSendDoesNotClobberDryFilterBeforeSetSource3D) {
    SubmixGraph graph;
    std::vector<PromotionTransition> tr;
    Seqlock<VoiceSnapshot> snapLock;

    graph.AddVoice(1, VoiceKind::Mastering, 8);
    graph.AddVoice(2, VoiceKind::Submix, 2);
    graph.SetEffectChain(2, {{true, ClassifyEffect(kClsidAudioReverb27, L"AudioReverb")}}, tr);
    graph.AddVoice(10, VoiceKind::Source, 1, &snapLock);

    // Fallout 4 sets 2 filtered sends: dry -> master (1), wet -> reverb submix (2)
    graph.SetOutputVoices(10, {{1, true}, {2, true}}, tr);

    // Before SetSource3DState (dryDestVoiceId == 0):
    // Set dry low-pass filter on master, then set different filter (bypass/high-pass) on reverb submix!
    FilterParams dryLp{kFilterLowPass, 0.25f, 1.0f, true};
    FilterParams revBypass{kFilterLowPass, 1.0f, 1.0f, true};
    graph.SetOutputFilterParameters(10, 1, dryLp, 0, tr);
    graph.SetOutputFilterParameters(10, 2, revBypass, 0, tr);

    // Now promote source on dry dest = master (1)
    Vec3 p[2] = {{0.0f, 0.0f, -10.0f}, {0.0f, 0.0f, -10.0f}};
    float g[2] = {0.4f, 0.4f};
    graph.SetSource3DState(10, 1, p, g, 0, tr);

    VoiceSnapshot snap = snapLock.Load();
    REQUIRE(snap.promoted);
    REQUIRE(snap.outputFilter.enabled);
    REQUIRE_EQ(snap.outputFilter.type, kFilterLowPass);
    REQUIRE_NEAR(snap.outputFilter.frequency, 0.25f, 1e-5f);
}

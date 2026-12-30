#include <CZ/AK/AKScene.h>
#include <CZ/AK/AKLog.h>
#include <CZ/AK/Nodes/AKRenderable.h>
#include <CZ/AK/Nodes/AKBakeable.h>
#include <CZ/AK/Nodes/AKSubScene.h>
#include <CZ/AK/Nodes/AKWindowButtonGroup.h>
#include <CZ/AK/Effects/AKBackgroundEffect.h>
#include <CZ/AK/AKTheme.h>
#include <CZ/AK/AKApp.h>

#include <CZ/Core/Events/CZPointerMoveEvent.h>
#include <CZ/Core/Events/CZPointerEnterEvent.h>
#include <CZ/Core/Events/CZPointerLeaveEvent.h>
#include <CZ/Core/Events/CZPointerButtonEvent.h>
#include <CZ/Core/Events/CZKeyboardKeyEvent.h>
#include <CZ/Core/Events/CZWindowStateEvent.h>
#include <CZ/Core/Events/CZColorSchemeEvent.h>
#include <CZ/Core/Events/CZKeyboardLeaveEvent.h>

#include <CZ/AK/Events/AKRenderEvent.h>
#include <CZ/AK/Events/AKBakeEvent.h>

#include <CZ/Core/CZCore.h>
#include <CZ/Core/CZKeymap.h>

#include <CZ/Ream/RSurface.h>
#include <CZ/Ream/RImage.h>
#include <CZ/Ream/RPass.h>
#include <CZ/Ream/RCore.h>

#include <cassert>
#include <algorithm>
#include <yoga/Yoga.h>

#include <CZ/skia/core/SkCanvas.h>
#include <CZ/skia/gpu/ganesh/gl/GrGLBackendSurface.h>
#include <CZ/skia/gpu/ganesh/GrDirectContext.h>
#include <CZ/skia/gpu/ganesh/SkSurfaceGanesh.h>

using namespace CZ;

// See layoutTree()
static constexpr int MaxRelayoutPasses { 3 };

static void EnqueueAndPropagateToParent(const CZEvent &event, AKNode *from, AKNode *to, bool includeTo) noexcept
{
    auto core { CZCore::Get() };

    if (!core) return;

    auto e { event.copy() };

    while (from)
    {
        core->postEvent(e, *from);

        if (includeTo && from == to)
            break;

        from = from->parent();

        if (!includeTo && from == to)
            break;
    }
}

// Another event at the same moment, from the same device
template <class T>
static T MakeFrom(const CZInputEvent &e) noexcept
{
    T event {};
    event.device = e.device;
    event.pen = e.pen;
    event.touchId = e.touchId;
    event.serial = e.serial;
    event.userData = e.userData;
    event.ms = e.ms;
    event.us = e.us;
    return event;
}

static void EnqueueAndPropagateToChildren(std::shared_ptr<CZCore> core, std::shared_ptr<CZEvent> event, AKNode *root) noexcept
{
    core->postEvent(event, *root);

    // Background effects are attached to a node but live outside its children list; deliver to them too.
    for (auto *effect : root->backgroundEffects())
        core->postEvent(event, *effect);

    for (auto *child : root->children(true))
        EnqueueAndPropagateToChildren(core, event, child);
}

// The same, leaving out the nodes with a pinned color scheme and their descendants
static void EnqueueColorScheme(std::shared_ptr<CZCore> core, std::shared_ptr<CZEvent> event, AKNode *root) noexcept
{
    if (root->colorSchemePinned())
        return;

    core->postEvent(event, *root);

    for (auto *effect : root->backgroundEffects())
        core->postEvent(event, *effect);

    for (auto *child : root->children(true))
        EnqueueColorScheme(core, event, child);
}

AKScene::AKScene(bool isSubScene) noexcept : m_isSubScene(isSubScene)
{
    if (isSubScene)
        return;

    theme();
    m_win = std::make_unique<Window>();

    m_win->keyDelayTimer.setCallback([this](CZTimer *) {

        auto app { AKApp::Get() };
        auto core { app->core() };

        if (!core || !core->keymap() || core->keymap()->repeatRateMs() <= 0 || !app->keyboard().history().key.isPressed || app->keyboard().history().key.code != m_win->repeatedKey)
            return;

        m_win->keyRepeatTimer.start(0);
    });

    m_win->keyRepeatTimer.setCallback([this](CZTimer *timer) {

        auto app { AKApp::Get() };
        auto core { app->core() };

        if (!core || !core->keymap() || core->keymap()->repeatRateMs() <= 0 || !app->keyboard().history().key.isPressed || app->keyboard().history().key.code != m_win->repeatedKey)
            return;

        CZKeyboardKeyEvent e { app->keyboard().history().key };
        e.isRepeat = true;

        core->sendEvent(e, *this);
        timer->start(core->keymap()->repeatRateMs());
    });
}

std::shared_ptr<AKScene> AKScene::Make() noexcept
{
    auto scene { std::shared_ptr<AKScene>(new AKScene(false)) };
    scene->m_self = scene;
    return scene;
}

AKScene::~AKScene()
{
    auto app { AKApp::Get() };

    CZSafeEventQueue queue;

    if (app->tablet().focus() == this)
        queue.addEvent(std::make_shared<CZTabletToolLeaveEvent>(MakeFrom<CZTabletToolLeaveEvent>(app->tablet().history().move)), *app);
    else if (app->pointer().focus() == this)
    {
        auto leave { std::make_shared<CZPointerLeaveEvent>() };
        leave->touchId = app->touch().m_pointerId; // If it's a finger
        queue.addEvent(leave, *app);
    }

    if (app->keyboard().focus() == this)
        queue.addEvent(std::make_shared<CZKeyboardLeaveEvent>(), *app);

    queue.dispatch();
    notifyDestruction();
}

std::shared_ptr<AKScene> AKScene::MakeSubScene() noexcept
{
    auto scene { std::shared_ptr<AKScene>(new AKScene(true)) };
    scene->m_self = scene;
    return scene;
}

std::shared_ptr<AKTarget> AKScene::makeTarget() noexcept
{
    return std::shared_ptr<AKTarget>(new AKTarget(m_self.lock()));
}

bool AKScene::validateTarget(std::shared_ptr<AKTarget> target) noexcept
{
    if (!target)
    {
        AKLog(CZError, CZLN, "Invalid AKTarget (nullptr)");
        return false;
    }

    if (this != target->scene().get())
    {
        AKLog(CZError, CZLN, "The AKTarget belongs to another scene");
        return false;
    }

    if (!target->surface)
    {
        AKLog(CZError, CZLN, "The AKTarget has an invalid RSurface");
        return false;
    }

    pass = target->surface->beginPass();

    if (!pass)
    {
        AKLog(CZError, CZLN, "Failed to create RPass");
        return false;
    }

    if (target->age > AK_MAX_BUFFER_AGE || target->m_needsFullRepaint)
        target->age = 0;

    return true;
}

void AKScene::layoutTree() noexcept
{
    // Round and store the RScene viewport just in case the user unsets it layer
    ct->m_worldViewport = ct->surface->geometry().viewport.round();
    ct->m_sceneViewport = ct->m_worldViewport.makeOffset(-ct->m_worldViewport.topLeft());

    // Setup clip
    if (ct->inClip)
    {
        ct->m_clip = *ct->inClip;
        ct->m_clip.op(ct->m_sceneViewport, SkRegion::kIntersect_Op);
    }
    else
        ct->m_clip.setRect(ct->m_sceneViewport);

    const bool isNestedScene { root()->parent() != nullptr && isSubScene() };

    if (!isNestedScene)
    {
        const bool scaleChanged { ct->m_bakedNodesScale != ct->m_prevBakedNodesScale };
        root()->m_flags.setFlag(AKNode::ChildrenNeedScaleUpdate, scaleChanged);
        root()->layout().apply(ct->layoutOnRender, true);
        applyTranslations();

        /* Layout events may change the layout again (e.g. an AKGridView creating the cells that fit
         * its new size): laid out again, so this frame already shows the result instead of nodes
         * that were never laid out. Bounded, in case nodes keep changing it. */
        for (int pass = 0; pass < MaxRelayoutPasses && YGNodeIsDirty(root()->layout().ygNode()); pass++)
        {
            root()->layout().apply(true, true);
            applyTranslations();
        }

        root()->m_flags.remove(AKNode::ChildrenNeedScaleUpdate);
    }
}

void AKScene::applyTranslations() noexcept
{
    // Those the layout didn't go through. Bounded, as above: layout events may move nodes too
    for (int pass = 0; pass < MaxRelayoutPasses && !m_translatedNodes.empty(); pass++)
    {
        const auto nodes { std::move(m_translatedNodes) };
        m_translatedNodes.clear();

        for (const auto &node : nodes)
        {
            // If hidden, it's applied when shown (it's laid out then)
            if (!node || !node->m_flags.has(AKNode::Translated) || node->scene() != this || !node->parent() || node->topmostInvisibleParent())
                continue;

            AKLayout::applyTree(node);
        }
    }
}

std::vector<AKWindowButtonGroup*> AKScene::windowButtonGroups() const noexcept
{
    std::vector<AKWindowButtonGroup*> groups;

    for (const auto &group : m_windowButtonGroups)
        if (group && group->scene() == this && group->isSubchildOf(root()))
            groups.push_back(group);

    return groups;
}

void AKScene::addWindowButtonGroup(AKWindowButtonGroup *group) noexcept
{
    // Those that left are forgotten here
    std::erase_if(m_windowButtonGroups, [this, group](const auto &g){ return !g || g == group || g->scene() != this; });
    m_windowButtonGroups.emplace_back(group);
}

/* Skipping what didn't change
 *
 * What a subtree adds to a frame (its damage, what it covers, what each node has to draw) only depends
 * on its nodes, and on what's around it: the clip of its closest clipper parent, what's opaque above it
 * and the background effects over it. When all of that is as in the last frame it adds no damage, and
 * covers and draws the same: calculateNewDamage() reuses its result, and renderNodes() only goes through
 * it if something damaged what's behind or over it.
 *
 * Nodes don't have to tell they changed: checkSubtree() compares everything they're made of here, on every
 * frame, after AKNode::onSceneBegin(). E.g. AKRenderable::opaqueRegion is public, set without a setter. */

void AKScene::checkTree() noexcept
{
    static const bool disabled { getenv("CZ_KAY_FULL_SCENE_PASSES") && atoi(getenv("CZ_KAY_FULL_SCENE_PASSES")) == 1 };

    /* Only between consecutive frames of the same target, seen the same way. Nodes also keep some state
     * of the last target they were presented on: with several targets taking turns, everything is done. */
    const bool comparable {
        !disabled && m_lastTarget == ct.get() &&
        !ct->inClip && !ct->m_checkedClip &&
        ct->m_checkedInvisible == (ct->outInvisible != nullptr) &&
        ct->m_checkedViewport == ct->m_worldViewport };

    m_lastTarget = ct.get();
    ct->m_frame++;
    ct->m_checkedClip = ct->inClip != nullptr;
    ct->m_checkedInvisible = ct->outInvisible != nullptr;
    ct->m_checkedViewport = ct->m_worldViewport;

    for (AKNode *node : root()->children(true))
        checkSubtree(node, comparable);
}

bool AKScene::checkSubtree(AKNode *node, bool comparable) noexcept
{
    if (!node->tData || node->tData->target != ct.get()) // Added in onSceneBegin()
        createOrAssignTargetDataForNode(node);

    auto &data { *node->tData.get() };
    const bool skip { node->m_flags.has(AKNode::Skip) };
    bool idle { comparable && data.checkedFrame + 1 == ct->m_frame && data.checkedSkip == skip };
    data.checkedFrame = ct->m_frame;
    data.checkedSkip = skip;

    if (skip) // Not gone through, whatever is in it
    {
        data.idle = false;
        data.result.reset();
        return idle;
    }

    idle = idle &&
        data.changes.none() && data.damage.isEmpty() &&
        data.checkedRect == node->m_worldRect &&
        data.checkedVisible == node->visible() &&
        data.checkedChildren == node->m_childrenVersion &&
        !node->m_flags.has(AKNode::Revisit) &&
        // They depend on what's behind them, and are added to the tree while rendering
        !node->bdt.enabled() && node->backgroundEffects().empty() && !node->caps().has(AKNode::BackgroundEffectBit);

    data.checkedRect = node->m_worldRect;
    data.checkedVisible = node->visible();
    data.checkedChildren = node->m_childrenVersion;
    node->m_flags.remove(AKNode::Revisit);

    if (auto *renderable { node->asRenderable() })
    {
        if (data.checkedOpaque != renderable->opaqueRegion)
        {
            data.checkedOpaque = renderable->opaqueRegion;
            idle = false;
        }

        if (data.checkedInvisible != renderable->invisibleRegion)
        {
            data.checkedInvisible = renderable->invisibleRegion;
            idle = false;
        }
    }

    // To be baked (if it isn't in view, not until it is)
    if (auto *bakeable { node->asBakeable() }; bakeable && !data.prevSceneClip.isEmpty())
        idle = idle && bakeable->m_surface && bakeable->m_surfaceScale == node->scale() && !bakeable->m_bakePending;

    data.subtreeRect = node->m_worldRect.makeOffset(-ct->m_worldViewport.topLeft());

    // An AKSubScene checks its own
    if (!node->asSubScene())
        for (AKNode *child : node->children(true))
        {
            const bool childIdle { checkSubtree(child, comparable) };
            idle = idle && childIdle;

            if (!child->m_flags.has(AKNode::Skip))
                data.subtreeRect.join(child->tData->subtreeRect);
        }

    if (!idle)
        data.result.reset();

    data.idle = idle;
    return idle;
}

bool AKScene::isIdle(const AKNode *node) const noexcept
{
    return node->tData && node->tData->target == ct.get() && node->tData->checkedFrame == ct->m_frame && node->tData->idle;
}

void AKScene::setupInvisibleRegion() noexcept
{
    if (!ct->outInvisible) // The user didn't requested it
        return;

    // Make it empty if the clear color is not 100% translucent
    if (SkColorGetA(ct->m_clearColor) == 0)
        ct->outInvisible->setRect(ct->m_sceneViewport);
    else
        ct->outInvisible->setEmpty();
}

void AKScene::treeNotifyBegin() noexcept
{
    for (auto it = root()->children(true).rbegin(); it != root()->children(true).rend(); it++)
        notifyBegin(*it);
}

void AKScene::notifyBegin(AKNode *node)
{
    createOrAssignTargetDataForNode(node);

    const bool visible { SkIRect::Intersects(node->worldRect(), ct->m_worldViewport) };

    /* We can skip rendering an entire subtree as long as the parent clips its children.
     * If prevSceneClip is not empty it means part of the node was visible in the previous frame, in that case,
     * let the scene handle it one more time to clear that region */
    if (((!visible && node->childrenClippingEnabled()) || !node->visible()) && node->tData->prevSceneClip.isEmpty())
    {
        node->m_flags.add(AKNode::Skip);
        return;
    }

    node->m_flags.remove(AKNode::Skip);

    // Children of an AKSubScene are notified later by the AKSubScene itself
    if (!node->asSubScene())
        for (auto it = node->children(true).rbegin(); it != node->children(true).rend(); it++)
            notifyBegin(*it);

    node->onSceneBegin();
}

void AKScene::calculateTreeDamage() noexcept
{
    for (Int64 i = root()->children(true).size() - 1; i >= 0;)
    {
        if (root()->children(true)[i]->m_flags.has(AKNode::Skip))
        {
            i--;
            continue;
        }

        /* We need to skip the background effects of the node. These are added  */
        const auto skip { root()->children(true)[i]->backgroundEffects().size() };
        calculateNewDamage(root()->children(true)[i]);
        i -= 1 - skip;
    }
}

bool AKScene::render(std::shared_ptr<AKTarget> target) noexcept
{
    if (!root())
    {
        AKLog(CZError, CZLN, "The AKScene has no root() node");
        return false;
    }

    if (!validateTarget(target))
    {
        AKLog(CZError, CZLN, "Invalid AKTarget");
        return false;
    }

    // Temporarily store the target to prevent passing it around to every function (unset at the end)
    ct = target;

    // AKScene calculates regions and draws relative to the viewport origin
    auto geometry { pass->geometry() };
    geometry.viewport.offsetTo(0, 0);
    pass->setGeometry(geometry);

    layoutTree();
    setupInvisibleRegion();
    treeNotifyBegin();
    checkTree();
    calculateTreeDamage();
    updateDamageRing();
    renderBackground();
    renderTree();
    resetTarget();
    pass.reset();
    return true;
}

void AKScene::createOrAssignTargetDataForNode(AKNode *node) noexcept
{
    // Creates or gets the node state on this target
    if (!node->tData || node->tData->target != ct.get())
        node->tData = &node->m_targets[ct.get()];

    if (!node->tData->target) // Presented on this target for the first time
    {
        node->tData->target = ct.get();
        node->tData->damage.setRect(AK_IRECT_INF);
        node->m_intersectedTargets.insert(ct.get());

        // Clear the data when the target is destroyed
        ct->CZObject::onDestroy.subscribe(node, [node](CZObject *object) {
            auto *target { static_cast<AKTarget*>(object) };
            node->m_targets.erase(target);
            node->m_intersectedTargets.erase(target);
            node->bdt.m_surfaces.erase(target);
        });
    }
    else
    {
        node->tData->invisble.setEmpty();
    }
}

void AKScene::calculateNewDamage(AKNode *node)
{
    if (!isIdle(node))
        return calculateNodeDamage(node);

    auto &data { *node->tData.get() };
    const AKNode *clipper { node->closestClipperParent() };
    const AKNode *parent { node->parent() };
    const bool parentVisible { parent->parent() ? parent->tData->visible : parent->visible() };
    SkRegion clip, opaqueAbove, invisibleAbove;

    if (clipper == root())
        clip.op(SkRegion(ct->m_sceneViewport), data.subtreeRect, SkRegion::kIntersect_Op);
    else
        clip.op(clipper->tData->prevSceneClip, data.subtreeRect, SkRegion::kIntersect_Op);

    opaqueAbove.op(ct->m_opaque, data.subtreeRect, SkRegion::kIntersect_Op);

    if (ct->outInvisible)
        invisibleAbove.op(*ct->outInvisible, data.subtreeRect, SkRegion::kIntersect_Op);

    const bool same {
        data.result && data.result->parentVisible == parentVisible &&
        data.result->clip == clip && data.result->opaqueAbove == opaqueAbove && data.result->invisibleAbove == invisibleAbove &&
        std::equal(node->m_overlayBdts.begin(), node->m_overlayBdts.end(), ct->m_bdts.begin(), ct->m_bdts.end(),
                   [](const auto &a, const auto &b){ return a.get() == b.get(); }) };

    if (same)
    {
        ct->m_opaque.op(data.result->opaque, SkRegion::kUnion_Op);

        if (ct->outInvisible)
            ct->outInvisible->op(data.result->shown, SkRegion::kDifference_Op);

        return;
    }

    calculateNodeDamage(node);

    if (!data.result)
        data.result = std::make_unique<AKNode::TargetData::Result>();

    data.result->parentVisible = parentVisible;
    data.result->opaque.op(ct->m_opaque, data.subtreeRect, SkRegion::kIntersect_Op);
    data.result->shown.setEmpty();

    if (ct->outInvisible)
        data.result->shown.op(invisibleAbove, *ct->outInvisible, SkRegion::kDifference_Op);

    data.result->clip = std::move(clip);
    data.result->opaqueAbove = std::move(opaqueAbove);
    data.result->invisibleAbove = std::move(invisibleAbove);
}

void AKScene::calculateNodeDamage(AKNode *node)
{
    // Called again for background effects and just in case the user added a new node in notifyBegin
    createOrAssignTargetDataForNode(node);

    // Part of the node that ends up visible (relative to the target viewport)
    SkRegion clip;

    // Closest clipper parent
    AKNode *clipper { nullptr };

    // Tells if the node is using a background damage tracker
    bool hasBDT { false };

    // Dynamic cast for later use
    auto *renderable { node->asRenderable() };
    auto *bakeable { node->asBakeable() };
    auto *bgFx { node->asBackgroundEffect() };

    // Clear some flags
    node->m_flags.remove(AKNode::RenderedOnLastTarget);
    if (bakeable)
        static_cast<AKBakeable*>(node)->m_onBakeGeneratedDamage = false;

    if (bgFx)
    {
        // Background effect rects are calculated here because they depend on their target node rects
        bgFx->targetNodeRectCalculated();
        bgFx->m_worldRect = bgFx->effectRect.makeOffset(bgFx->targetNode()->worldRect().topLeft());
        bgFx->m_sceneRect = bgFx->m_worldRect.makeOffset(-ct->m_worldViewport.topLeft());
        bgFx->tData->visible = bgFx->visible() && bgFx->targetNode()->tData->visible;
    }
    else
    {
        node->m_sceneRect = node->m_worldRect.makeOffset(-ct->m_worldViewport.topLeft());
        // Mark the node as visible if visible() is true and its parent is visible too
        // The weird check is to handle the case where the parent is a root node
        bool parentIsVisible { node->parent() && !node->parent()->parent() && node->parent()->visible() };
        if (node->parent() && node->parent()->parent())
            parentIsVisible = node->parent()->tData->visible;
        node->tData->visible = node->visible() && parentIsVisible;
    }

    // Update intersected targets
    node->m_intersectedTargets.clear();
    for (AKTarget *target : targets())
        if (SkIRect::Intersects(node->worldRect(), target->m_worldViewport))
            node->m_intersectedTargets.insert(target);

    /// CALCULATE CLIP ///

    if (node->tData->visible)
        clip.setRect(node->m_sceneRect);
    clipper = node->closestClipperParent();
    if (clipper == root())
        clip.op(ct->m_sceneViewport, SkRegion::Op::kIntersect_Op);
    else
    {
        // Parent nodes are handled first, so prev means this frame
        clip.op(clipper->tData->prevSceneClip, SkRegion::Op::kIntersect_Op);
    }
    // Prevent rendering areas covered by opaque overlay nodes
    clip.op(ct->m_opaque, SkRegion::Op::kDifference_Op);
    // Also subtracted from the previous frame clip to avoid rendering the difference
    node->tData->prevSceneClip.op(ct->m_opaque, SkRegion::Op::kDifference_Op);

    // TODO: Move this?
    node->m_flags.setFlag(AKNode::InsideLastTarget, SkIRect::Intersects(node->m_worldRect, ct->m_worldViewport));

    /// BACKGROUND DAMAGE TRACKER ///

    node->bdt.capturedDamage.setEmpty();
    node->bdt.m_currentSurface.reset();
    if (node->tData->visible && node->bdt.enabled())
    {
        hasBDT = true;
        const SkScalar scale { node->bdt.scale() };
        SkISize size { ct->surface->geometry().dst.roundOut().size() };
        const int modW { size.fWidth % node->bdt.divisibleBy() };
        const int modH { size.fHeight % node->bdt.divisibleBy() };

        if (modW != 0)
            size.fWidth += node->bdt.divisibleBy() - modW;
        if (modH != 0)
            size.fHeight += node->bdt.divisibleBy() - modH;

        // TODO: Optimize all this mess
        if (node->bdt.m_surfaces.contains(ct.get()))
        {
            //AKLog(CZFatal, "BDT RESIZE {},{} {} {}", size.width(), size.height(), scale, true);
            node->bdt.m_surfaces[ct.get()]->resize(size, scale, true);
        }
        else
        {
            //AKLog(CZFatal, "BDT CREATE {},{} {} {}", size.width(), size.height(), scale, false);
            node->bdt.m_surfaces[ct.get()] = RSurface::Make(size, scale, false);
        }

        node->bdt.m_currentSurface = node->bdt.m_surfaces[ct.get()];
        auto geo { node->bdt.m_currentSurface->geometry() };
        geo.viewport.offsetTo(0, 0);
        node->bdt.m_currentSurface->setGeometry(geo);
        node->bdt.m_captureRectTranslated = node->bdt.captureRect().makeOffset(node->m_sceneRect.x(), node->m_sceneRect.y());
        node->bdt.m_sampleOffset = SkIPoint::Make(0, 0);

        // Sticking out of the target: also captured pushed inside it (see setCaptureInsideTarget())
        if (node->bdt.m_captureInsideH || node->bdt.m_captureInsideV)
        {
            const SkIRect &capture { node->bdt.m_captureRectTranslated };
            const SkIRect &vp { ct->m_sceneViewport };

            const auto push = [](Int32 lo, Int32 hi, Int32 vpLo, Int32 vpHi) -> Int32 {
                if (hi - lo > vpHi - vpLo) return 0; // Doesn't fit
                if (lo < vpLo) return vpLo - lo;
                if (hi > vpHi) return vpHi - hi;
                return 0;
            };

            const SkIPoint offset { SkIPoint::Make(
                node->bdt.m_captureInsideH ? push(capture.left(), capture.right(), vp.left(), vp.right()) : 0,
                node->bdt.m_captureInsideV ? push(capture.top(), capture.bottom(), vp.top(), vp.bottom()) : 0) };

            if (offset != SkIPoint::Make(0, 0) && !capture.isEmpty())
            {
                const SkIRect sample { capture.makeOffset(offset.x(), offset.y()) };

                // Newly captured there: everything in it (not only what changed)
                if (sample != node->bdt.m_prevSampleRect)
                    ct->m_damage.op(sample, SkRegion::Op::kUnion_Op);

                node->bdt.m_prevSampleRect = sample;
                node->bdt.m_sampleOffset = offset;
                node->bdt.m_captureRectTranslated.join(sample);
            }
            else
                node->bdt.m_prevSampleRect.setEmpty();
        }
        SkRegion additionalAnyway { node->bdt.captureRectTranslated() };
        additionalAnyway.op(clip, SkRegion::Op::kDifference_Op);
        node->bdt.paintAnyway().translate(node->m_sceneRect.x(), node->m_sceneRect.y(), &node->bdt.m_paintAnywayTranslated);
        node->bdt.m_paintAnywayTranslated.op(additionalAnyway, SkRegion::Op::kUnion_Op);

        // A translucent background effect (e.g. a blur fading out) shows what's behind it: that
        // must also be painted into the target, not only captured.
        if (auto *fx { node->asBackgroundEffect() }; fx && fx->effectiveOpacity() < 1.f)
            node->bdt.m_paintAnywayTranslated.op(node->bdt.captureRectTranslated(), SkRegion::Op::kUnion_Op);
        // reactive.op(clip, SkRegion::Op::kIntersect_Op); // remove?
        ct->m_bdts.push_back(&node->bdt);
        ct->m_opaque.op(node->bdt.captureRectTranslated(), SkRegion::Op::kDifference_Op);
    }

    /// BAKEABLES AND SUBSCENES ///

    const auto needsBake { bakeable && (node->tData->changes.any() || !node->tData->damage.isEmpty() || !bakeable->surface() || bakeable->m_surfaceScale != node->scale() || bakeable->m_bakePending) };

    if (needsBake)
    {
        SkRegion clipRegion = clip;
        clipRegion.op(ct->m_clip, SkRegion::Op::kIntersect_Op);

        if (clipRegion.isEmpty())
        {
            // Not visible (e.g. scrolled out of view): the changes are reset after this frame, so
            // keep them for when it shows up again.
            if (node->tData->changes.any() || !node->tData->damage.isEmpty())
            {
                bakeable->m_bakePending = true;
                bakeable->m_pendingChanges |= node->tData->changes;
            }
        }
        else
        {
            const bool pending { bakeable->m_bakePending };

            if (pending)
            {
                node->tData->changes |= bakeable->m_pendingChanges;
                bakeable->m_pendingChanges.reset();
                bakeable->m_bakePending = false;
            }

            clipRegion.translate(-bakeable->m_sceneRect.x(), -bakeable->m_sceneRect.y());
            bool surfaceChanged;

            if (bakeable->surface())
            {
                surfaceChanged = bakeable->m_surfaceScale != node->scale();
                bakeable->m_surfaceScale = node->scale();
                surfaceChanged |= bakeable->m_surface->resize(
                    bakeable->bakeSize(),
                    node->scale(), true);
            }
            else
            {
                surfaceChanged = true;
                bakeable->m_surface = RSurface::Make(
                    bakeable->bakeSize(),
                    node->scale(), true);
            }

            const AKBakeEvent event (
                node->tData->changes,
                *ct,
                clipRegion,
                node->tData->damage,
                bakeable->opaqueRegion,
                bakeable->m_surface);

            if (surfaceChanged || pending)
            {
                bakeable->tData->changes.set(AKRenderable::CHSize);
                event.damage.setRect(AK_IRECT_INF);
            }

            // Without a surface (e.g. a text wider than what the GPU can draw) it isn't shown
            if (bakeable->m_surface)
                CZCore::Get()->sendEvent(event, *bakeable);

            bakeable->m_onBakeGeneratedDamage = !event.damage.isEmpty();
        }
    }

    if (renderable)
    {
        renderable->handleCommonChanges(); // Generates damage so it must be called after onBake (to prevent unnecessary rebaking)

        // Where it draws nothing. Everywhere if it's fully transparent, or a solid color with alpha 0
        // (e.g. a transparent container rect)
        if (renderable->effectiveOpacity() <= 0.f || renderable->m_colorFactor.fA <= 0.f ||
            (renderable->m_renderableHint == AKRenderable::RenderableHint::SolidColor && SkColorGetA(renderable->m_color) == 0))
            node->tData->invisble.setRect(node->m_sceneRect);
        else
            renderable->invisibleRegion.translate(node->m_sceneRect.x(), node->m_sceneRect.y(), &node->tData->invisble);
    }
    else
        goto skipDamage; // Non-renderables do not generate damage

    if (node->m_sceneRect == node->tData->prevSceneRect)
    {
        node->tData->prevSceneClip.op(clip, SkRegion::Op::kXOR_Op);
        addNodeDamage(*node, node->tData->prevSceneClip);
        //t->m_damage.op(node->t->prevLocalClip, SkRegion::Op::kUnion_Op);

        node->tData->damage.translate(node->m_sceneRect.x(), node->m_sceneRect.y());

        node->tData->damage.op(clip, SkRegion::Op::kIntersect_Op);
        addNodeDamage(*node, node->tData->damage);
        //t->m_damage.op(node->t->clientDamage, SkRegion::Op::kUnion_Op);
    }
    else if (renderable->m_renderableHint == AKRenderable::RenderableHint::SolidColor && node->tData->damage.isEmpty())
    {
        // A uniform color fill moved or resized (nothing else changed): it looks the same wherever
        // both rects overlap, so only the area it gained or lost needs repainting. E.g. a growing
        // translucent selection rectangle doesn't repaint everything under it on each motion.
        node->tData->prevSceneClip.op(clip, SkRegion::Op::kXOR_Op);
        addNodeDamage(*node, node->tData->prevSceneClip);
        node->tData->changes.set(AKRenderable::CHSize);
    }
    else
    {
        // Both current and prev clip need to be repainted, except where nothing was or is drawn: e.g.
        // a sub scene with a few icons, as large as the screen, only repaints the icons when moved
        node->tData->prevSceneClip.op(node->tData->prevSceneInvisible, SkRegion::Op::kDifference_Op);
        addNodeDamage(*node, node->tData->prevSceneClip);

        SkRegion shown;
        shown.op(clip, node->tData->invisble, SkRegion::Op::kDifference_Op);
        addNodeDamage(*node, shown);
        node->tData->changes.set(AKRenderable::CHSize);
    }

skipDamage:
    node->tData->damage.setEmpty();
    node->tData->prevSceneClip = clip;
    node->tData->prevSceneInvisible = node->tData->invisble;
    node->tData->prevSceneRect = node->m_sceneRect;

    for (auto *backgroundEffect : node->backgroundEffects())
    {
        if (backgroundEffect->stackPosition() == AKBackgroundEffect::Behind)
            backgroundEffect->insertBefore(node);
        else
            backgroundEffect->insertBefore(node->parent()->children(true).front());
    }

    auto bdtIt = std::find(ct->m_bdts.begin(), ct->m_bdts.end(), &node->bdt);

    if (hasBDT)
    {
        if (bdtIt != ct->m_bdts.end())
            ct->m_bdts.erase(bdtIt);
    }

    if (!node->asSubScene())
        for (Int64 i = node->children(true).size() - 1; i >= 0;)
        {
            if (node->children(true)[i]->m_flags.has(AKNode::Skip))
            {
                i--;
                continue;
            }

            const int skip = node->children(true)[i]->backgroundEffects().size();
            calculateNewDamage(node->children(true)[i]);
            i -= 1 - skip;
        }

    node->m_overlayBdts = ct->m_bdts;

    if (hasBDT)
        ct->m_bdts.insert(bdtIt, &node->bdt);

    if (!renderable)
        return;

    node->m_flags.setFlag(AKNode::RenderedOnLastTarget, !ct->m_opaque.contains(clip) && !clip.isEmpty() && !node->m_worldRect.isEmpty());

    if (!renderable->renderedOnLastTarget())
        return;

    renderable->tData->opaqueOverlay = ct->m_opaque;

    switch (renderable->m_colorHint)
    {
    case AKRenderable::ColorHint::Opaque:
        renderable->tData->opaque = clip;
        break;
    case AKRenderable::ColorHint::Translucent:
        renderable->tData->opaque.setEmpty();
        break;
    case AKRenderable::ColorHint::UseRegion:
        renderable->opaqueRegion.translate(node->m_sceneRect.x(), node->m_sceneRect.y(), &renderable->tData->opaque);
        renderable->tData->opaque.op(clip, SkRegion::kIntersect_Op);
        break;
    }

    renderable->tData->opaque.op(renderable->tData->invisble, SkRegion::kDifference_Op);
    ct->m_opaque.op(renderable->tData->opaque, SkRegion::kUnion_Op);
    renderable->tData->translucent = clip;
    renderable->tData->translucent.op(renderable->tData->opaque, SkRegion::kDifference_Op);

    // Not drawn at all (e.g. opacity 0): not translucent either, so it stays in outInvisible (e.g. a
    // hidden panel's transparent strip, which compositors can then ignore)
    renderable->tData->translucent.op(renderable->tData->invisble, SkRegion::kDifference_Op);

    if (ct->outInvisible)
    {
        ct->outInvisible->op(renderable->tData->opaque, SkRegion::kDifference_Op);
        ct->outInvisible->op(renderable->tData->translucent, SkRegion::kDifference_Op);
    }
}

void AKScene::updateDamageRing() noexcept
{
    updateDamageTrackers();

    if (ct->age == 0)
    {
        ct->m_damage.setRect(AK_IRECT_INF);
        ct->m_damageRing[ct->m_damageIndex] = ct->m_damage;
    }
    else
    {
        if (ct->inDamage)
            ct->m_damage.op(*ct->inDamage, SkRegion::Op::kUnion_Op);

        ct->m_damageRing[ct->m_damageIndex] = ct->m_damage;

        for (UInt32 i = 1; i < ct->age; i++)
        {
            Int32 damageIndex = ct->m_damageIndex - i;

            if (damageIndex < 0)
                damageIndex = AK_MAX_BUFFER_AGE + damageIndex;

            ct->m_damage.op(ct->m_damageRing[damageIndex], SkRegion::Op::kUnion_Op);
        }
    }

    ct->m_damage.op(ct->m_sceneViewport, SkRegion::Op::kIntersect_Op);
    ct->m_opaque.op(ct->m_sceneViewport, SkRegion::Op::kIntersect_Op);

    if (ct->inClip)
        ct->m_damage.op(*ct->inClip, SkRegion::Op::kIntersect_Op);

    if (ct->outDamage)
        *ct->outDamage = ct->m_damage;

    if (ct->outOpaque)
        *ct->outOpaque = ct->m_opaque;

    if (ct->m_damageIndex == AK_MAX_BUFFER_AGE - 1)
        ct->m_damageIndex = 0;
    else
        ct->m_damageIndex++;
}

void AKScene::updateDamageTrackers() noexcept
{
    for (auto &bdt : ct->m_bdts)
    {
        if (bdt->capturedDamage.isEmpty())
            continue;

        bdt->capturedDamage.op(bdt->node().m_sceneRect, SkRegion::Op::kIntersect_Op);
        bdt->capturedDamage.op(ct->m_sceneViewport, SkRegion::Op::kIntersect_Op);

        if (bdt->damageOutset() != 0)
        {
            SkRegion outset;
            SkRegion::Iterator it (bdt->capturedDamage);

            while (!it.done())
            {
                outset.op(it.rect().makeOutset(bdt->damageOutset(), bdt->damageOutset()), SkRegion::Op::kUnion_Op);
                it.next();
            }

            bdt->capturedDamage = outset;
        }

        bdt->capturedDamage.op(bdt->node().m_sceneRect, SkRegion::Op::kIntersect_Op);
        bdt->capturedDamage.op(ct->m_sceneViewport, SkRegion::Op::kIntersect_Op);
        ct->m_damage.op(bdt->capturedDamage, SkRegion::Op::kUnion_Op);
    }

    // Prev bdts that are now hidden
    bool found;
    while (!ct->m_bdtsPrev.empty())
    {
        found = false;
        for (auto &bdt : ct->m_bdts)
        {
            if (bdt.get() == ct->m_bdtsPrev.back().get())
            {
                found = true;
                break;
            }
        }

        if (!found)
            ct->m_damage.op(ct->m_bdtPrevRectsTranslated.back(), SkRegion::Op::kUnion_Op);

        ct->m_bdtsPrev.pop_back();
        ct->m_bdtPrevRectsTranslated.pop_back();
    }

    // Store the current ones
    ct->m_bdtsPrev = ct->m_bdts;
    for (auto &bdt : ct->m_bdtsPrev)
        ct->m_bdtPrevRectsTranslated.emplace_back(bdt->captureRectTranslated());
}

void AKScene::renderBackground() noexcept
{
    SkRegion background { ct->m_damage };
    background.op(ct->m_opaque, SkRegion::Op::kDifference_Op);
    SkRegion aux, anyway;

    for (auto bdt = ct->m_bdts.rbegin(); bdt != ct->m_bdts.rend(); bdt++)
    {
        (*bdt)->capturedDamage.setEmpty();

        if (!aux.op((*bdt)->captureRectTranslated(), background, SkRegion::kIntersect_Op))
            continue;

        (*bdt)->capturedDamage.op(aux, SkRegion::Op::kUnion_Op);
        anyway.op((*bdt)->m_paintAnywayTranslated, background, SkRegion::kIntersect_Op);

        auto pass { (*bdt)->m_surfaces[ct.get()]->beginPass(RPassCap_Painter) };
        backgroundPass(pass, aux);
        background.op(aux, SkRegion::kDifference_Op);
        background.op(anyway, SkRegion::kUnion_Op);
    }

    backgroundPass(pass, background);
}

void AKScene::renderTree() noexcept
{
    for (size_t i = 0; i < root()->children(true).size();)
    {
        if (root()->children(true)[i]->m_flags.has(AKNode::Skip))
        {
            i++;
            continue;
        }

        renderNodes(root()->children(true)[i]);
        root()->children(true)[i]->tData->changes.reset();

        if (root()->children(true)[i]->asBackgroundEffect())
            root()->children(true)[i]->setParent(nullptr);
        else
            i++;
    }
}

void AKScene::resetTarget() noexcept
{
    ct->m_bdts.clear();
    ct->m_prevBakedNodesScale = ct->m_bakedNodesScale;
    ct->m_isDirty = false;
    ct->m_needsFullRepaint = false;
    ct->m_damage.setEmpty();
    ct->m_damageSimplifyAt = AKTarget::DamageSimplifyMinComplexity;
    ct->m_opaque.setEmpty();
    ct->m_clip.setEmpty();
    ct->m_translucent.setEmpty();
    ct->m_bdts.clear();
    ct.reset();
}

void AKScene::backgroundPass(std::shared_ptr<RPass> pass, SkRegion &region) noexcept
{
    pass->save();
    auto *p { pass->getPainter() };
    p->setOption(RPainter::ColorIsPremult, true);
    p->setBlendMode(RBlendMode::Src);
    p->setColor(ct->clearColor());
    p->drawColor(region);
    pass->restore();
}

void AKScene::renderNodes(AKNode *node)
{
    auto *rend { node->asRenderable() };
    SkRegion aux, anyway;

    // Copies: what an idle subtree draws is kept for the next frames
    SkRegion translucent, opaque;

    if (node->m_flags.has(AKNode::Skip))
        return;

    // Nothing to draw in it, nor changes to reset
    if (isIdle(node) && !ct->m_damage.intersects(node->tData->subtreeRect))
        return;

    if (!rend || !node->renderedOnLastTarget())
        goto renderChildren;

    if (node->tData->translucent.isEmpty())
        goto renderOpaque;

    translucent.op(rend->tData->translucent, ct->m_damage, SkRegion::kIntersect_Op);
    translucent.op(rend->tData->opaqueOverlay, SkRegion::kDifference_Op);

    if (translucent.isEmpty())
        goto renderOpaque;

    for (auto bdt = rend->m_overlayBdts.rbegin(); bdt != rend->m_overlayBdts.rend(); bdt++)
    {
        if (!aux.op((*bdt)->captureRectTranslated(), translucent, SkRegion::kIntersect_Op))
            continue;

        (*bdt)->capturedDamage.op(aux, SkRegion::Op::kUnion_Op);
        anyway.op((*bdt)->m_paintAnywayTranslated, translucent, SkRegion::kIntersect_Op);
        auto pass { (*bdt)->m_surfaces[ct.get()]->beginPass() };
        nodeTranslucentPass(rend, pass, aux);
        translucent.op(aux, SkRegion::kDifference_Op);
        translucent.op(anyway, SkRegion::kUnion_Op);
    }

    nodeTranslucentPass(rend, pass, translucent);
renderOpaque:

    if (node->tData->opaque.isEmpty())
        goto renderChildren;

    opaque.op(rend->tData->opaque, ct->m_damage, SkRegion::kIntersect_Op);
    opaque.op(rend->tData->opaqueOverlay, SkRegion::kDifference_Op);

    if (opaque.isEmpty())
        goto renderChildren;

    for (auto bdt = rend->m_overlayBdts.rbegin(); bdt != rend->m_overlayBdts.rend(); bdt++)
    {
        if (!aux.op((*bdt)->captureRectTranslated(), opaque, SkRegion::kIntersect_Op))
            continue;

        (*bdt)->capturedDamage.op(aux, SkRegion::Op::kUnion_Op);
        anyway.op((*bdt)->m_paintAnywayTranslated, opaque, SkRegion::kIntersect_Op);
        auto pass { (*bdt)->m_surfaces[ct.get()]->beginPass() };
        nodeOpaquePass(rend, pass, aux);
        opaque.op(aux, SkRegion::kDifference_Op);
        opaque.op(anyway, SkRegion::kUnion_Op);
    }

    nodeOpaquePass(rend, pass, opaque);

renderChildren:

    if (!node->asSubScene())
        for (size_t i = 0; i < node->children(true).size();)
        {
            if (node->children(true)[i]->m_flags.has(AKNode::Skip))
            {
                i++;
                continue;
            }

            renderNodes(node->children(true)[i]);
            node->children(true)[i]->tData->changes.reset();
            YGNodeSetHasNewLayout(node->m_layout.m_node, false);

            if (node->children(true)[i]->asBackgroundEffect())
                node->children(true)[i]->setParent(nullptr);
            else
                i++;
        }
}

void AKScene::nodeTranslucentPass(AKRenderable *node, std::shared_ptr<RPass> pass, SkRegion &region) noexcept
{
    pass->save();
    SetPassParamsFromRenderable(pass, node, false);
    CZCore::Get()->sendEvent(AKRenderEvent(*ct.get(), region, node->m_sceneRect, pass, false), *node);
    pass->restore();
}

void AKScene::nodeOpaquePass(AKRenderable *node, std::shared_ptr<RPass> pass, SkRegion &region) noexcept
{
    pass->save();
    SetPassParamsFromRenderable(pass, node, true);
    CZCore::Get()->sendEvent(AKRenderEvent(*ct.get(), region, node->m_sceneRect, pass, true), *node);
    pass->restore();
}

void AKScene::setRoot(AKNode *node) noexcept
{
    if (node == m_root)
        return;

    if (m_root)
    {
        m_root->m_flags.remove(AKNode::IsRoot);
        if (!m_isSubScene)
            m_root->setScene(nullptr);
    }

    m_root.reset(node);

    if (m_root && !m_isSubScene)
    {
        m_root->m_flags.add(AKNode::IsRoot);
        m_root->setScene(this);
    }

    for (AKTarget *t : m_targets)
    {
        t->m_needsFullRepaint = true;
        t->markDirty();
    }
}

AKNode *AKScene::nodeAt(const SkPoint &pos) const noexcept
{
    if (!m_root)
        return nullptr;

    const SkIPoint ipos(pos.x(), pos.y());
    AKNode::RIterator it { m_root->bottommostRightChild() };
    AKNode *clipper, *topmostInvisibleParent;

    while (!it.done())
    {
        topmostInvisibleParent = it.node()->topmostInvisibleParent();

        if (topmostInvisibleParent)
        {
            it.jumpTo(topmostInvisibleParent);
            continue;
        }

        if (!it.node()->visible())
        {
            it.next();
            continue;
        }

        if (!it.node()->worldRect().contains(ipos.x(), ipos.y()))
        {
            it.next();
            continue;
        }

        if (it.node()->inputRegion() && !it.node()->inputRegion()->contains(
                ipos.x() - it.node()->worldRect().x(),
                ipos.y() - it.node()->worldRect().y()))
        {
            it.next();
            continue;
        }

        // Inside every ancestor that clips it, not just the closest one: e.g. a cell of a list
        // clipped by its row and by the list's viewport (scrolled out of view: not there)
        bool clipped { false };

        for (clipper = it.node()->closestClipperParent(); clipper; clipper = clipper->closestClipperParent())
        {
            if (!clipper->worldRect().contains(ipos.x(), ipos.y()) ||
                (clipper->inputRegion() && !clipper->inputRegion()->contains(
                    ipos.x() - clipper->worldRect().x(),
                    ipos.y() - clipper->worldRect().y())))
            {
                clipped = true;
                break;
            }
        }

        if (clipped)
        {
            it.next();
            continue;
        }

        return it.node();
    }

    return nullptr;
}

static AKNode *searchKeyboardFocusable(AKNode *node) noexcept
{
    if (!node)
        return nullptr;

    AKNode *found;
    for (AKNode *child : node->children(true))
    {
        if (child->isKeyboardFocusable())
            return child;

        found = searchKeyboardFocusable(child);

        if (found)
            return found;
    }

    return nullptr;
}

AKNode *AKScene::nextKeyboardFocusable() const noexcept
{
    if (!keyboardFocus())
        return nullptr;

    AKNode *found;
    AKNode::Iterator it { keyboardFocus() };
    it.next();

    while (!it.done())
    {
        if (it.node()->isKeyboardFocusable())
            return it.node();
        else if (it.node()->parent() == keyboardFocus()->parent())
        {
            found = searchKeyboardFocusable(it.node());

            if (found)
                return found;
        }

        it.next();
    }

    it.reset(root()->bottommostLeftChild());

    while (!it.done())
    {
        if (it.node()->isKeyboardFocusable())
            return it.node();

        it.next();
    }

    return nullptr;
}

CZBitset<CZWindowState> AKScene::windowState() const noexcept
{
    if (isSubScene())
        return {};

    return m_win->windowState;
}

MSurface *AKScene::window() const noexcept
{
    if (isSubScene())
        return {};

    return m_win->window;
}

void AKScene::addNodeDamage(AKNode &, const SkRegion &damage) noexcept
{
    ct->m_damage.op(damage, SkRegion::Op::kUnion_Op);

    /* Each union costs as much as the spans m_damage already has. When many nodes change (e.g. a
     * scrolled list) it fragments into hundreds of them, making the unions, and later each node's
     * damage intersections in renderNodes(), quadratic. Once complex, it's replaced by its bounds
     * if that doesn't repaint much more (at least half of them already damaged), otherwise checked
     * again only when twice as complex (e.g. scattered meters stay exact). */
    const int complexity { ct->m_damage.computeRegionComplexity() };

    if (complexity >= ct->m_damageSimplifyAt)
    {
        const SkIRect bounds { ct->m_damage.getBounds() };
        UInt64 area { 0 };

        for (SkRegion::Iterator it (ct->m_damage); !it.done(); it.next())
            area += UInt64(it.rect().width()) * UInt64(it.rect().height());

        if (2 * area >= UInt64(bounds.width()) * UInt64(bounds.height()))
        {
            ct->m_damage.setRect(bounds);
            ct->m_damageSimplifyAt = AKTarget::DamageSimplifyMinComplexity;
        }
        else
            ct->m_damageSimplifyAt = 2 * complexity;
    }

    for (auto &bdt : ct->m_bdts)
        if (SkIRect::Intersects(bdt->captureRectTranslated(), damage.getBounds()))
            bdt->capturedDamage.op(damage, SkRegion::Op::kUnion_Op);
}

bool AKScene::event(const CZEvent &event) noexcept
{
    if (!m_root || m_isSubScene)
        return AKObject::event(event);

    switch (event.type()) {
    case CZEvent::Type::PointerMove:
        pointerMoveEvent((const CZPointerMoveEvent&)event);
        break;
    case CZEvent::Type::PointerButton:
    case CZEvent::Type::PointerScroll:
    case CZEvent::Type::PointerSwipeBegin:
    case CZEvent::Type::PointerSwipeUpdate:
    case CZEvent::Type::PointerSwipeEnd:
    case CZEvent::Type::PointerPinchBegin:
    case CZEvent::Type::PointerPinchUpdate:
    case CZEvent::Type::PointerPinchEnd:
    case CZEvent::Type::PointerHoldBegin:
    case CZEvent::Type::PointerHoldEnd:
        // Also touchpad gestures: to the node under the pointer (or grabbing it) and its parents, like
        // scrolls. Nodes handle them in their event() (e.g. a pinch zooming a picture)
        if (AKApp::Get()->pointer().focus() == this)
            dispatchToFocus(event);
        break;
    case CZEvent::Type::TabletToolEnter:
        tabletEnterEvent((const CZTabletToolEnterEvent&)event);
        break;
    case CZEvent::Type::TabletToolMove:
        tabletMoveEvent((const CZTabletToolMoveEvent&)event);
        break;
    case CZEvent::Type::TabletToolLeave:
        tabletLeaveEvent((const CZTabletToolLeaveEvent&)event);
        break;
    case CZEvent::Type::TabletToolTip:
    case CZEvent::Type::TabletToolButton:
        if (AKApp::Get()->tablet().focus() == this)
            dispatchToFocus(event);
        break;
    case CZEvent::Type::TabletPadButton:
    case CZEvent::Type::TabletPadRing:
    case CZEvent::Type::TabletPadStrip:
    case CZEvent::Type::TabletPadDial:
    case CZEvent::Type::TabletPadMode:
        // To the node with keyboard focus and its parents, or to the one that got the press (see AKApp).
        // Nodes handle them in their event()
        EnqueueAndPropagateToParent(event, AKApp::Get()->tablet().m_padTarget, nullptr, false);
        break;
    case CZEvent::Type::TouchDown:
        AKApp::Get()->touch().downEvent((const CZTouchDownEvent&)event, *this);
        [[fallthrough]];
    case CZEvent::Type::TouchMove:
    case CZEvent::Type::TouchUp:
    case CZEvent::Type::TouchCancel:
        // To the node where the finger landed, wherever it goes
        if (const AKTouchPoint *point { AKApp::Get()->touch().pointOf(event) }; point && point->scene() == this)
            EnqueueAndPropagateToParent(event, point->node(), nullptr, false);
        break;
    case CZEvent::Type::KeyboardKey:
        keyboardKeyEvent((const CZKeyboardKeyEvent&)event);
        break;
    case CZEvent::Type::PointerEnter:
        pointerEnterEvent((const CZPointerEnterEvent&)event);
        break;
    case CZEvent::Type::PointerLeave:
        pointerLeaveEvent((const CZPointerLeaveEvent&)event);
        break;
    case CZEvent::Type::KeyboardEnter:
        keyboardEnterEvent((const CZKeyboardEnterEvent&)event);
        break;
    case CZEvent::Type::KeyboardLeave:
        keyboardLeaveEvent((const CZKeyboardLeaveEvent&)event);
        break;
    case CZEvent::Type::WindowState:
        windowStateEvent((const CZWindowStateEvent&)event);
        break;
    case CZEvent::Type::ColorScheme:
        colorSchemeEvent((const CZColorSchemeEvent&)event);
        break;
    default:
        return AKObject::event(event);
        break;
    }

    return true;
}

void AKScene::setPointerGrab(AKNode *node) noexcept
{
    if (isSubScene() || (node && node->scene() != this))
        return;

    auto app { AKApp::Get() };
    const bool released { !node && m_win->pointerGrab };
    m_win->pointerGrab.reset(node);

    // Released: the node under the pointer gets it again (its cursor, hover states), without
    // waiting for the pointer to move
    if (!released || app->pointer().focus() != this)
        return;

    if (app->tablet().focus() == this)
    {
        // Only where it is: what else changed (e.g. its wheel) was already told
        CZTabletToolMoveEvent move { app->tablet().history().move };

        if (move.pen)
        {
            auto pen { std::make_shared<CZTabletToolSample>(*move.pen) };
            pen->changedAxes = CZTabletToolSample::Position;
            pen->delta.set(0.f, 0.f);
            pen->wheelDegrees = 0.f;
            pen->wheelClicks = 0;
            pen->tipDown = app->tablet().isDown();
            move.pen = std::move(pen);
        }

        tabletMoveEvent(move);
    }
    else if (app->touch().hasPointer())
        pointerMoveEvent(app->touch().m_pointerMove);
    else
        pointerMoveEvent(app->pointer().history().move);
}

AKNode *AKScene::pointerGrab() const noexcept
{
    if (isSubScene())
        return {};

    return m_win->pointerGrab;
}

AKNode *AKScene::pointerFocus() const noexcept
{
    if (isSubScene())
        return {};

    return m_win->pointerFocus;
}

AKNode *AKScene::keyboardFocus() const noexcept
{
    if (isSubScene())
        return {};

    return m_win->keyboardFocus;
}

template <class Enter, class Leave, class Move>
void AKScene::dispatchMove(const Move &e) noexcept
{
    if (pointerGrab())
    {
        EnqueueAndPropagateToParent(e, pointerGrab(), nullptr, false);
        return;
    }

    const Leave leave { MakeFrom<Leave>(e) };
    Enter enter { MakeFrom<Enter>(e) };
    enter.pos = e.pos;

    auto *prev { pointerFocus() };
    m_win->pointerFocus.reset(nodeAt(e.pos));

    if (m_win->pointerFocus)
    {
        if (prev)
        {
            if (prev == m_win->pointerFocus)
            {
                EnqueueAndPropagateToParent(e, prev, nullptr, false);
            }
            else if (prev->isSubchildOf(m_win->pointerFocus))
            {
                EnqueueAndPropagateToParent(leave, prev, m_win->pointerFocus, false);
                EnqueueAndPropagateToParent(e, m_win->pointerFocus, nullptr, false);
            }
            else if (m_win->pointerFocus->isSubchildOf(prev))
            {
                EnqueueAndPropagateToParent(enter, m_win->pointerFocus, prev, false);
                EnqueueAndPropagateToParent(e, prev, nullptr, false);
            }
            else
            {
                EnqueueAndPropagateToParent(leave, prev, nullptr, false);
                EnqueueAndPropagateToParent(enter, m_win->pointerFocus, nullptr, false);
            }
        }
        else
        {
            EnqueueAndPropagateToParent(enter, m_win->pointerFocus, nullptr, false);
        }
    }
    else if (prev)
    {
        EnqueueAndPropagateToParent(leave, prev, nullptr, false);
    }
}

void AKScene::dispatchToFocus(const CZEvent &e) noexcept
{
    if (auto *target { pointerGrab() ? pointerGrab() : pointerFocus() })
        EnqueueAndPropagateToParent(e, target, nullptr, false);
}

void AKScene::dispatchLeave(const CZEvent &e) noexcept
{
    // The one grabbing it too if the focused one is gone (e.g. a cell scrolled out of view)
    AKNode *target { pointerFocus() ? pointerFocus() : pointerGrab() };

    if (!target)
        return;

    EnqueueAndPropagateToParent(e, target, nullptr, false);
    m_win->pointerFocus.reset();
}

void AKScene::pointerEnterEvent(const CZPointerEnterEvent &e) noexcept
{
    auto app { AKApp::Get() };

    // A tablet tool has the cursor
    if (app->tablet().focus())
        return;

    if (e.touchId)
    {
        if (app->touch().hasPointer())
            return;

        // The finger takes the place of the mouse, which gets it back when it's used again
        if (AKScene *prev { app->pointer().focus() })
        {
            const auto pressed { prev == this ? app->pointer().m_pressed : std::unordered_set<UInt32>() };
            prev->pointerLeaveEvent(MakeFrom<CZPointerLeaveEvent>(e));
            app->pointer().m_pressed = pressed;
        }

        app->touch().m_pointerId = e.touchId;
        app->touch().m_pointerMove = MakeFrom<CZPointerMoveEvent>(e);
        app->touch().m_pointerMove.pos = e.pos;
        app->pointer().m_pos = e.pos;
        app->pointer().m_focus.reset(this);
        app->pointer().onFocusChanged.notify();
    }
    else if (app->touch().hasPointer())
        return;
    else if (!app->pointer().focus())
    {
        app->pointer().m_history.enter = e;
        app->pointer().m_history.move.pos = e.pos;
        app->pointer().m_pos = e.pos;
        app->pointer().m_focus.reset(this);
        app->pointer().onFocusChanged.notify();
    }

    CZPointerMoveEvent move { MakeFrom<CZPointerMoveEvent>(e) };
    move.pos = e.pos;
    pointerMoveEvent(move);
}

void AKScene::pointerMoveEvent(const CZPointerMoveEvent &e) noexcept
{
    if (AKApp::Get()->pointer().focus() == this)
        dispatchMove<CZPointerEnterEvent, CZPointerLeaveEvent>(e);
}

void AKScene::pointerLeaveEvent(const CZPointerLeaveEvent &e) noexcept
{
    auto app { AKApp::Get() };

    if (app->pointer().focus() != this || app->tablet().focus())
        return;

    if (app->touch().hasPointer())
    {
        // The mouse left, not the finger
        if (!e.touchId && !e.pen)
            return;

        app->touch().pointerLost();
    }

    app->pointer().m_pressed.clear();
    app->pointer().m_focus.reset();
    app->pointer().onFocusChanged.notify();
    dispatchLeave(e);
}

void AKScene::tabletEnterEvent(const CZTabletToolEnterEvent &e) noexcept
{
    auto app { AKApp::Get() };

    if (app->tablet().focus() && app->tablet().focus() != this)
        return;

    if (!app->tablet().focus())
    {
        // The tool takes the cursor from the mouse. What it pressed there still gets its release
        // (see AKApp::pointerEvent())
        if (AKScene *prev { app->pointer().focus() })
        {
            const auto pressed { prev == this ? app->pointer().m_pressed : std::unordered_set<UInt32>() };
            prev->pointerLeaveEvent(MakeFrom<CZPointerLeaveEvent>(e));
            app->pointer().m_pressed = pressed;
        }

        app->tablet().m_history.enter = e;
        app->tablet().m_pos = app->pointer().m_pos = e.pos;
        app->tablet().m_isDown = false;
        app->tablet().m_focus.reset(this);
        app->pointer().m_focus.reset(this);

        if (e.pen)
            app->tablet().setTool(e.pen->tool);

        app->tablet().onFocusChanged.notify();
        app->pointer().onFocusChanged.notify();
    }

    CZTabletToolMoveEvent move { MakeFrom<CZTabletToolMoveEvent>(e) };
    move.pos = e.pos;
    app->tablet().m_history.move = move;
    tabletMoveEvent(move);
}

void AKScene::tabletMoveEvent(const CZTabletToolMoveEvent &e) noexcept
{
    if (AKApp::Get()->tablet().focus() == this)
        dispatchMove<CZTabletToolEnterEvent, CZTabletToolLeaveEvent>(e);
}

void AKScene::tabletLeaveEvent(const CZTabletToolLeaveEvent &e) noexcept
{
    auto app { AKApp::Get() };

    if (app->tablet().focus() != this)
        return;

    app->tablet().m_isDown = false;
    app->tablet().m_focus.reset();
    app->pointer().m_pressed.clear();
    app->pointer().m_focus.reset();
    app->tablet().onFocusChanged.notify();
    app->pointer().onFocusChanged.notify();
    dispatchLeave(e);
}

void AKScene::keyboardEnterEvent(const CZKeyboardEnterEvent &e) noexcept
{
    auto app { AKApp::Get() };

    if (app->keyboard().focus())
        return;

    auto self { m_self.lock() };
    app->keyboard().m_history.enter = e;
    app->keyboard().m_focus.reset(this);
    app->keyboard().onFocusChanged.notify();

    // The node focused when the window lost the keyboard gets it back (e.g. a window that only
    // types through a node it focused once, clicking it doesn't focus it again)
    AKNode *prev { m_win->prevKeyboardFocus };
    m_win->prevKeyboardFocus.reset();

    if (prev && !keyboardFocus() && prev->scene() == this)
        prev->setKeyboardFocus(true);
}

void AKScene::keyboardKeyEvent(const CZKeyboardKeyEvent &e) noexcept
{
    auto app { AKApp::Get() };

    if (app->keyboard().focus() != this)
        return;

    auto core { app->core() };

    if (core->keymap()->repeatRateMs() == 0 || core->keymap()->pressedKeys().empty() ||
        (!e.isPressed && e.code == m_win->repeatedKey))
        stopKeyRepeat();
    else if (e.isPressed && !e.isRepeat)
    {
        m_win->keyRepeatTimer.stop(false);
        m_win->repeatedKey = e.code;
        m_win->keyDelayTimer.start(core->keymap()->repeatDelayMs());
    }

    if (keyboardFocus())
        EnqueueAndPropagateToParent(e, keyboardFocus(), nullptr, false);
}

void AKScene::stopKeyRepeat() noexcept
{
    m_win->keyDelayTimer.stop(false);
    m_win->keyRepeatTimer.stop(false);
    m_win->repeatedKey = -1;
}

void AKScene::keyboardLeaveEvent(const CZKeyboardLeaveEvent &e) noexcept
{
    auto app { AKApp::Get() };

    if (app->keyboard().focus() != this)
        return;

    auto self { m_self.lock() };

    // The release goes to another window: a delay left running would repeat the key too early, if
    // it's pressed again by the time this one has the keyboard back
    stopKeyRepeat();

    app->keyboard().m_focus.reset();
    app->keyboard().onFocusChanged.notify();

    if (!keyboardFocus())
        return;

    EnqueueAndPropagateToParent(e, keyboardFocus(), nullptr, false);
    m_win->prevKeyboardFocus.reset(keyboardFocus());
    m_win->keyboardFocus.reset();
}

void AKScene::windowStateEvent(const CZWindowStateEvent &e) noexcept
{
    m_win->windowState = e.newState;
    if (!m_root) return;

    auto core { CZCore::Get() };
    EnqueueAndPropagateToChildren(core, e.copy(), m_root);
}

void AKScene::colorSchemeEvent(const CZColorSchemeEvent &e) noexcept
{
    if (!m_root) return;

    // Deliver the event to the root node and every descendant so the whole tree adopts the scheme
    // (but those pinned to one, see AKNode::pinColorScheme()).
    auto core { CZCore::Get() };
    EnqueueColorScheme(core, e.copy(), m_root);
}

void AKScene::SetPassParamsFromRenderable(std::shared_ptr<RPass> pass, AKRenderable *rend, bool opaque) noexcept
{
    // TODO: Do this for SkCanvas too
    auto *p { pass->getPainter(false) };

    // AKRenderable::color is unpremult
    p->setOption(RPainter::ColorIsPremult, false);
    p->setOption(RPainter::ReplaceImageColor, rend->replaceImageColorEnabled());
    p->setColor(rend->color());
    p->setOpacity(rend->effectiveOpacity());

    auto factor { rend->colorFactor() };

    if (!rend->activated() && rend->diminishOpacityOnInactive())
        factor.fA *= AKTheme::RenderableInactiveOpacityFactor;

    p->setFactor(factor);

    if (opaque)
        p->setBlendMode(RBlendMode::Src);
    else
    {
        if (rend->customBlendModeEnabled())
            p->setBlendMode(rend->customBlendMode());
        else
            p->setBlendMode(RBlendMode::SrcOver);
    }    
}

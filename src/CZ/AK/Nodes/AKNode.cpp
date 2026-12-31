#include <CZ/skia/core/SkColorSpace.h>
#include <CZ/skia/gpu/ganesh/SkImageGanesh.h>
#include <CZ/skia/gpu/ganesh/SkSurfaceGanesh.h>
#include <CZ/Core/Events/CZColorSchemeEvent.h>
#include <CZ/Core/Events/CZKeyboardEnterEvent.h>
#include <CZ/Core/Events/CZKeyboardLeaveEvent.h>
#include <CZ/Core/Events/CZPointerEnterEvent.h>
#include <CZ/Core/CZSafeEventQueue.h>
#include <CZ/Core/CZCore.h>

#include <CZ/AK/Events/AKSceneChangedEvent.h>
#include <CZ/AK/AKApp.h>
#include <CZ/AK/AKLog.h>
#include <CZ/AK/AKTarget.h>
#include <CZ/AK/AKScene.h>
#include <CZ/AK/AKTheme.h>
#include <CZ/AK/Nodes/AKNode.h>
#include <CZ/AK/Nodes/AKSubScene.h>
#include <CZ/AK/Nodes/AKContainer.h>
#include <CZ/AK/Nodes/AKWindowButtonGroup.h>
#include <CZ/AK/Effects/AKBackgroundEffect.h>

#include <CZ/Ream/RSurface.h>

#include <algorithm>
#include <cassert>
#include <limits>
#include <yoga/Yoga.h>

using namespace CZ;

AKNode::AKNode(AKNode *parent) noexcept
{
    m_app = AKApp::Get();
    assert(m_app && "Create an AKApp first");
    setParent(parent);
}

AKNode::AKNode() noexcept {};

AKNode::~AKNode()
{
    m_beingDestroyed = true;

    // What it showed (its background effects and descendants included) must be repainted: the
    // detachments below don't damage anything. E.g. a destroyed card's shadow, which isn't one of
    // its children, stayed on screen
    if (m_scene)
        damageTargetsAndPropagate();

    while (!m_backgroundEffects.empty())
        removeBackgroundEffect(*m_backgroundEffects.begin());

    while (!m_children.empty())
        m_children.back()->setParent(nullptr, false);

    setParent(nullptr, false);
    notifyDestruction();
}

bool AKNode::damageTargets() noexcept
{
    // What each target showed of it in its last frame (prevSceneClip: clipped by its clipper parents,
    // minus what opaque nodes covered, empty if it wasn't shown), whether it's visible now or not:
    // e.g. hidden and taken out of the scene before the next frame, which then can't compare it.
    // Its background effects (e.g. a shadow past its bounds) the same way, with their own clips
    bool damaged { false };

    for (auto *bg : m_backgroundEffects)
        damaged |= bg->damageTargets();

    if (!caps().has(RenderableBit))
        return damaged;

    for (auto &t : m_targets)
    {
        if (!t.second.target || t.second.prevSceneClip.isEmpty())
            continue;

        t.second.target->m_damage.op(t.second.prevSceneClip, SkRegion::kUnion_Op);
        t.second.target->markDirty();
        damaged = true;
    }

    return damaged;
}

void AKNode::damageTargetsAndPropagate() noexcept
{
    damageTargets();

    for (AKNode *child : m_children)
        child->damageTargetsAndPropagate();
}

void AKNode::addChange(Change change) noexcept
{
    for (auto &t : m_targets)
        t.second.changes.set(change);

    // A layout change can resize/move other nodes (siblings, ancestors) even when this one isn't on
    // any target (e.g. it's zero-sized while growing from nothing). Repaint the closest ancestor that
    // is, otherwise the change is never applied until something else triggers a render.
    if (change == CHLayout && m_intersectedTargets.empty())
    {
        for (AKNode *p { parent() }; p; p = p->parent())
        {
            if (!p->m_intersectedTargets.empty())
            {
                p->repaint();
                return;
            }
        }

        return;
    }

    repaint();
}

void AKNode::repaint() noexcept
{
    for (auto *t : m_intersectedTargets)
        t->markDirty();
}

void AKNode::setTranslation(SkIPoint translation) noexcept
{
    if (m_translation == translation)
        return;

    m_translation = translation;

    // Without a scene, it's applied when laid out in one
    if (m_scene && !m_flags.has(Translated))
        m_scene->m_translatedNodes.emplace_back(this);

    m_flags.add(Translated);
    addChange(CHLayout);
}

void AKNode::setVisible(bool visible) noexcept
{
    if (visible == this->visible())
        return;

    layout().setDisplay(visible ? YGDisplayFlex : YGDisplayNone);

    if (visible)
        m_flags.add(Shown);

    /* Also when shown: if it draws nothing itself (e.g. an AKContainer without a size) its children weren't
     * gone through while hidden, and would look like they're still where they were last shown. */
    damageTargetsAndPropagate();
}

const AKChanges &AKNode::changes() const noexcept
{
    static AKChanges emptyChanges;

    if (tData && tData->target)
        return tData->changes;
    else if (!m_targets.empty())
        return m_targets.begin()->second.changes;

    return emptyChanges;
}

AKNode *AKNode::topmostInvisibleParent() const noexcept
{
    AKNode *topmost { nullptr };
    const AKNode *node { this };

    while (node)
    {
        if (node->parent() && !node->parent()->visible())
            topmost = node->parent();

        node = node->parent();
    }

    return topmost;
}

AKNode *AKNode::closestClipperParent() const noexcept
{
    if (!parent())
        return nullptr;

    if (parent()->childrenClippingEnabled() || parent()->isRoot())
        return parent();

    return parent()->closestClipperParent();
}

bool AKNode::presented() const noexcept
{
    if (!m_scene)
        return false;

    for (const auto &t : m_targets)
        if (!t.second.prevSceneClip.isEmpty())
            return true;

    return false;
}

void AKNode::forgetTargetsState() noexcept
{
    // What was presented on each target (its clip, pending damage) no longer reflects the screen:
    // the area was repainted without the node. If added again (even at the same place) it must be
    // fully repainted, as when first presented. Its background effects (e.g. a blur) too.
    for (auto &t : m_targets)
    {
        t.second.prevSceneClip.setEmpty();
        t.second.damage.setRect(AK_IRECT_INF);
    }

    for (auto *bg : m_backgroundEffects)
        bg->forgetTargetsState();

    for (AKNode *child : m_children)
        child->forgetTargetsState();
}

void AKNode::setScene(AKScene *scene) noexcept
{
    if (m_scene == scene)
        return;

    // Leaving its scene (or moving to another one): what it showed (descendants and background
    // effects included) is repainted, before forgetTargetsState() empties their clips, whatever
    // the caller (setParent(), insertBefore(), AKScene::setRoot()...)
    if (m_scene)
    {
        damageTargetsAndPropagate();
        forgetTargetsState();
    }

    if (m_scene)
        m_scene->m_treeChanged = true;

    auto event { std::make_shared<AKSceneChangedEvent>(m_scene, scene) };

    if (m_caps.has(WindowButtonGroupBit) && scene)
        scene->addWindowButtonGroup(static_cast<AKWindowButtonGroup*>(this));

    m_scene.reset(scene);

    if (scene)
        scene->m_treeChanged = true;

    CZCore::Get()->postEvent(event, *this);

    for (AKNode *child : m_children)
        child->propagateScene(scene);
}

void AKNode::propagateScene(AKScene *scene) noexcept
{
    CZCore::Get()->postEvent(std::make_shared<AKSceneChangedEvent>(m_scene, scene), *this);

    if (m_caps.has(WindowButtonGroupBit) && scene)
        scene->addWindowButtonGroup(static_cast<AKWindowButtonGroup*>(this));

    m_scene.reset(scene);

    for (AKNode *child : m_children)
        child->propagateScene(scene);
}

void AKNode::updateSubScene() noexcept
{
    if (parent())
    {
        if (auto parentSubScene = parent()->asSubScene())
            m_subScene.reset(parentSubScene);
        else
            m_subScene.reset(parent()->subScene());
    }
    else
        m_subScene.reset();

    for (AKNode *child : m_children)
        child->updateSubScene();
}

void AKNode::setParentPrivate(AKNode *parent, bool handleChanges, bool ignoreSlot) noexcept
{
    if (parent && !ignoreSlot)
        parent = parent->slot();

    assert(!parent || (parent != this && !parent->isSubchildOf(this)));

    if (m_parent && m_parent == parent && m_parent->children(true).back() == this)
        return;

    // Already detached and outside any scene: nothing to do. Damaging targets here would read the
    // node's stale per-target data, whose targets may be gone (e.g. ~AKNode on a node detached by
    // its owner after the target cleanup listeners were dropped).
    if (!m_parent && !parent && !m_scene)
        return;

    const bool isBackgroundEffect { caps().has(BackgroundEffectBit) };

    if (m_parent)
    {
        AKNode *const oldParent { m_parent };

        if (!isBackgroundEffect)
        {
            if (handleChanges && m_parent != parent)
                addChange(CHParent);

            YGNodeRemoveChild(m_parent->layout().m_node, layout().m_node);
        }
        m_parent->m_childrenVersion++;
        auto next = m_parent->m_children.erase(m_parent->m_children.begin() + m_parentLink);
        for (; next != m_parent->m_children.end(); next++) (*next)->m_parentLink--;

        if (!isBackgroundEffect && !oldParent->m_beingDestroyed)
            oldParent->onChildRemoved.notify(this);
    }

    m_parent = parent;

    if (parent)
    {
        m_parentLink = parent->children(true).size();
        parent->m_children.push_back(this);
        parent->m_childrenVersion++;

        if (isBackgroundEffect)
        {
            m_scene.reset(parent->scene());
            updateSubScene();
            return;
        }

        YGNodeInsertChild(parent->layout().m_node, layout().m_node, m_parentLink);

        if (handleChanges)
        {
            if (!isBackgroundEffect)
                damageTargetsAndPropagate();
            parent->addChange(CHLayout);
            setScene(parent->scene());
            updateSubScene();

            // Adopt the parent's color scheme (e.g. a node added to a dark window).
            if (parent->colorScheme() != colorScheme())
                adoptColorScheme(parent->colorScheme());

            updateInheritedOpacity();
        }

        if (scene())
            scene()->m_treeChanged = true;

        if (!parent->m_beingDestroyed)
            parent->onChildAdded.notify(this, prev());
    }
    else if (handleChanges)
    {
        if (!isBackgroundEffect)
            damageTargetsAndPropagate();

        if (isBackgroundEffect)
            m_scene.reset();
        else
            setScene(nullptr);

        updateSubScene();
        updateInheritedOpacity();
    }
}

void AKNode::adoptColorScheme(CZColorScheme scheme) noexcept
{
    if (!m_colorSchemePinned)
        propagateColorScheme(scheme);
}

void AKNode::propagateColorScheme(CZColorScheme scheme) noexcept
{
    // Set right away (colorScheme() is correct immediately), and notify through the event so nodes
    // overriding colorSchemeEvent() refresh their colors.
    applyColorScheme(scheme);

    if (auto core { CZCore::Get() })
        core->postEvent(std::make_shared<CZColorSchemeEvent>(scheme), *this);

    for (AKBackgroundEffect *effect : m_backgroundEffects)
        effect->adoptColorScheme(scheme);

    for (AKNode *child : m_children)
        child->adoptColorScheme(scheme);
}

void AKNode::updateInheritedOpacity() noexcept
{
    SkScalar inherited { 1.f };

    // Effects are faded with the node they're attached to. A sub scene fades its content itself.
    if (auto *effect { asBackgroundEffect() })
    {
        if (effect->targetNode())
            inherited = effect->targetNode()->m_inheritedOpacity;
    }
    else if (m_parent && !m_parent->asSubScene())
        inherited = m_parent->m_inheritedOpacity;

    inherited *= m_treeOpacity;

    if (m_inheritedOpacity == inherited)
        return;

    m_inheritedOpacity = inherited;

    if (auto *renderable { asRenderable() })
        renderable->addChange(AKRenderable::CHOpacity);

    for (AKBackgroundEffect *effect : m_backgroundEffects)
        effect->updateInheritedOpacity();

    if (!asSubScene())
        for (AKNode *child : m_children)
            child->updateInheritedOpacity();
}

void AKNode::setTreeOpacity(SkScalar opacity) noexcept
{
    m_treeOpacity = std::clamp(opacity, 0.f, 1.f);
    updateInheritedOpacity();
}

void AKNode::addFlagsAndPropagate(UInt32 flags) noexcept
{
    m_flags.add(flags);

    for (AKNode *child : m_children)
        child->addFlagsAndPropagate(flags);
}

void AKNode::removeFlagsAndPropagate(UInt32 flags) noexcept
{    
    m_flags.remove(flags);

    for (AKNode *child : m_children)
        child->removeFlagsAndPropagate(flags);
}

void AKNode::setFlagsAndPropagateToParents(UInt32 flags, bool set) noexcept
{
    AKNode *node { this };

    while (node)
    {
        node->m_flags.setFlag(flags, set);
        node = node->parent();
    }
}

void AKNode::setParent(AKNode *parent, bool ignoreSlot) noexcept
{
    setParentPrivate(parent, true, ignoreSlot);
}

AKNode *AKNode::topmostParent() const noexcept
{
    AKNode *par { parent() };

    while (par && par->parent())
        par = par->parent();

    return par;
}

AKNode *AKNode::bottommostRightChild() const noexcept
{
    const AKNode *child { this };

    while (child && !child->children(true).empty())
        child = child->children(true).back();

    return child == this ? nullptr : (AKNode*)child;
}

AKNode *AKNode::bottommostLeftChild() const noexcept
{
    const AKNode *child { this };

    while (child && !child->children(true).empty())
        child = child->children(true).front();

    return child == this ? nullptr : (AKNode*)child;
}

void AKNode::insertBefore(AKNode *other) noexcept
{
    assert(!other || !other->isSubchildOf(this));

    if (other == this)
        return;

    const bool isBackgroundEffect { caps().has(BackgroundEffectBit) };

    if (other)
    {
        if (other->parent())
        {
            if (other->parent() == parent())
            {
                // Already inserted before
                if (other->m_parentLink == m_parentLink + 1)
                    return;
            }
            else if (!isBackgroundEffect)
            {
                addChange(CHParent);

                if (parent())
                    parent()->addChange(CHLayout);
            }

            if (isBackgroundEffect)
            {
                m_scene.reset(other->scene());
            }
            else
            {
                damageTargetsAndPropagate();
                setScene(other->scene());
                other->parent()->addChange(CHLayout);
            }

            setParentPrivate(nullptr, false, true);
            m_parent = other->parent();
            m_parentLink = other->m_parentLink;

            if (!isBackgroundEffect)
                YGNodeInsertChild(m_parent->layout().m_node, layout().m_node, m_parentLink);
            m_parent->m_childrenVersion++;
            auto next = m_parent->m_children.insert(m_parent->m_children.begin() + m_parentLink, this) + 1;
            for (; next != m_parent->m_children.end(); next++) (*next)->m_parentLink++;

            updateSubScene();

            assert(m_parent->m_children[m_parentLink] == this);
            assert(m_parent->m_children[m_parentLink+1] == other);
            assert(m_parent->m_children[other->m_parentLink] == other);

            // Adopt the parent's color scheme, as in setParent()
            if (!isBackgroundEffect && m_parent->colorScheme() != colorScheme())
                adoptColorScheme(m_parent->colorScheme());

            updateInheritedOpacity();

            if (!isBackgroundEffect && scene())
                scene()->m_treeChanged = true;

            if (!isBackgroundEffect && !m_parent->m_beingDestroyed)
                m_parent->onChildAdded.notify(this, prev());
        }
        else
        {
            setParent(nullptr);
        }
    }
    else if (parent())
    {
        setParent(parent());
    }
}

void AKNode::insertAfter(AKNode *other) noexcept
{
    assert(!other || !other->isSubchildOf(this));

    if (other == this)
        return;

    const bool isBackgroundEffect { caps().has(BackgroundEffectBit) };

    if (other)
    {
        if (other->parent())
        {
            if (other->parent() == parent())
            {
                // Already inserted after
                if (other->m_parentLink + 1 == m_parentLink)
                    return;
            }
            else if (!isBackgroundEffect)
            {
                addChange(CHParent);

                if (parent())
                    parent()->addChange(CHLayout);
            }

            if (other->parent()->children(true).back() == other)
            {
                setParent(other->parent());
                return;
            }

            setParentPrivate(nullptr, false, true);

            if (isBackgroundEffect)
            {
                m_scene.reset(other->scene());
            }
            else
            {
                damageTargetsAndPropagate();
                setScene(other->scene());
                other->parent()->addChange(CHLayout);
            }

            m_parent = other->parent();
            m_parentLink = other->m_parentLink + 1;

            if (!isBackgroundEffect)
                YGNodeInsertChild(m_parent->layout().m_node, layout().m_node, m_parentLink);

            m_parent->m_childrenVersion++;
            auto next = m_parent->m_children.insert(m_parent->m_children.begin() + m_parentLink, this) + 1;
            for (; next != m_parent->m_children.end(); next++) (*next)->m_parentLink++;

            updateSubScene();

            // Adopt the parent's color scheme, as in setParent()
            if (!isBackgroundEffect && m_parent->colorScheme() != colorScheme())
                adoptColorScheme(m_parent->colorScheme());

            updateInheritedOpacity();

            if (!isBackgroundEffect && scene())
                scene()->m_treeChanged = true;

            if (!isBackgroundEffect && !m_parent->m_beingDestroyed)
                m_parent->onChildAdded.notify(this, prev());
        }
        else
        {
            setParent(nullptr);
        }
    }
    else if (parent())
    {
        insertBefore(parent()->children(true).front());
    }
}

void AKNode::setColorScheme(CZColorScheme scheme) noexcept
{
    if (scheme == CZColorScheme::Unknown)
        scheme = CZColorScheme::Light;

    m_colorSchemeSet = true;

    if (m_colorScheme != scheme)
        adoptColorScheme(scheme);
}

void AKNode::pinColorScheme(std::optional<CZColorScheme> scheme) noexcept
{
    if (scheme)
    {
        m_colorSchemePinned = true;
        propagateColorScheme(*scheme == CZColorScheme::Unknown ? CZColorScheme::Light : *scheme);
    }
    else if (m_colorSchemePinned)
    {
        m_colorSchemePinned = false;

        if (m_parent)
            adoptColorScheme(m_parent->colorScheme());
    }
}

void AKNode::applyColorScheme(CZColorScheme scheme) noexcept
{
    if (scheme == CZColorScheme::Unknown)
        scheme = CZColorScheme::Light;

    if (m_colorScheme == scheme) return;

    m_colorScheme = scheme;
    addChange(CHColorScheme);

    if (auto *renderable { asRenderable() })
        renderable->resolveColor();

    onColorSchemeChanged.notify(scheme);
}

void AKNode::enableChildrenClipping(bool enable) noexcept
{
    if (childrenClippingEnabled() == enable)
        return;

    m_flags.setFlag(ChildrenClipping, enable);
    addChange(CHChildrenClipping);
}


AKTarget *AKNode::currentTarget() const noexcept
{
    assert("The current target can only be accessed during onSceneBegin(), onSceneCalculatedRect(), onRender() or onBake() events" && tData);
    assert("The current target can only be accessed during onSceneBegin(), onSceneCalculatedRect(), onRender() or onBake() events" && scene() != nullptr);
    assert("The current target can only be accessed during onSceneBegin(), onSceneCalculatedRect(), onRender() or onBake() events" && scene()->m_eventWithoutTarget == false);
    return tData->target;
}

bool AKNode::isPointerOver() const noexcept
{
    AKPointer &p { AKApp::Get()->pointer() };
    return scene() && scene() == p.focus() && worldRect().contains(p.pos().x(), p.pos().y());
}

SkPoint AKNode::pointerPos() const noexcept
{
    const SkPoint p { AKApp::Get()->pointer().pos() };
    return { p.x() - SkIntToScalar(worldRect().x()), p.y() - SkIntToScalar(worldRect().y()) };
}

void AKNode::grabPointer(bool grab) noexcept
{
    if (!scene())
        return;

    if (grab)
        scene()->setPointerGrab(this);
    else if (scene()->pointerGrab() == this)
        scene()->setPointerGrab(nullptr);
}

bool AKNode::hasPointerFocus() const noexcept
{
    const AKNode *focus { scene() ? scene()->pointerFocus() : nullptr };
    return focus && (focus == this || focus->isSubchildOf(this));
}

void AKNode::setKeyboardFocus(bool set) noexcept
{
    if (!scene() || set == hasKeyboardFocus())
        return;

    if (set)
    {
        if (!isKeyboardFocusable())
            return;

        CZSafeEventQueue queue;

        if (scene()->keyboardFocus())
            queue.addEvent(std::make_shared<CZKeyboardLeaveEvent>(), *scene()->keyboardFocus());

        scene()->m_win->keyboardFocus.reset(this);
        queue.addEvent(std::make_shared<CZKeyboardEnterEvent>(), *this);
        queue.dispatch();
    }
    else
    {
        scene()->m_win->keyboardFocus.reset();
        CZCore::Get()->sendEvent(CZKeyboardLeaveEvent(), *this);
    }
}

bool AKNode::hasKeyboardFocus() const noexcept
{
    return scene() && scene()->keyboardFocus() == this;
}

void AKNode::setKeyboardFocusable(bool enabled) noexcept
{
    m_flags.setFlag(KeyboardFocusable, enabled);

    if (!enabled && hasKeyboardFocus())
        setKeyboardFocus(false);
}

void AKNode::addBackgroundEffect(AKBackgroundEffect *backgroundEffect) noexcept
{
    if (!backgroundEffect || m_backgroundEffects.contains(backgroundEffect))
        return;

    if (backgroundEffect->targetNode())
        backgroundEffect->targetNode()->m_backgroundEffects.erase(backgroundEffect);

    m_backgroundEffects.insert(backgroundEffect);
    backgroundEffect->m_targetNode.reset(this);
    backgroundEffect->updateInheritedOpacity();

    // Like a child, whose scheme may have been set before the effect was added. Unless it was given its own
    if (!backgroundEffect->m_colorSchemeSet && backgroundEffect->colorScheme() != colorScheme())
        backgroundEffect->adoptColorScheme(colorScheme());

    backgroundEffect->onTargetNodeChanged();
}

void AKNode::removeBackgroundEffect(AKBackgroundEffect *backgroundEffect) noexcept
{
    if (!backgroundEffect || !m_backgroundEffects.contains(backgroundEffect))
        return;

    backgroundEffect->damageTargetsAndPropagate();
    m_backgroundEffects.erase(backgroundEffect);
    backgroundEffect->m_targetNode.reset(nullptr);
    backgroundEffect->updateInheritedOpacity();
    backgroundEffect->onTargetNodeChanged();
}

AKNode *AKNode::root() const noexcept
{
    if (!m_scene)
        return nullptr;
    return m_scene->root();
}

MSurface *AKNode::parentWindow() const noexcept
{
    if (!m_scene)
        return nullptr;
    return m_scene->window();
}

bool AKNode::activated() const noexcept
{
    return scene() && scene()->windowState().has(CZWinActivated);
}

void AKNode::innerBounds(SkRect *out) noexcept
{
    out->fLeft = std::numeric_limits<float>::max();
    out->fTop = std::numeric_limits<float>::max();
    out->fRight = std::numeric_limits<float>::min();
    out->fBottom = std::numeric_limits<float>::min();

    SkScalar r, b;
    for (AKNode *child : children(true))
    {
        if (!child->visible() || child->layout().positionType() == YGPositionTypeAbsolute)
            continue;

        if (child->layout().calculatedLeft() < out->fLeft)
            out->fLeft = child->layout().calculatedLeft();

        if (child->layout().calculatedTop() < out->fTop)
            out->fTop = child->layout().calculatedTop();

        r = child->layout().calculatedLeft() + child->layout().calculatedWidth();

        if (r > out->fRight)
            out->fRight = r;

        b = child->layout().calculatedTop() + child->layout().calculatedHeight();

        if (b > out->fBottom)
            out->fBottom = b;
    }

    if (out->fLeft > out->fRight)
        out->fLeft = out->fRight = 0.f;

    if (out->fTop > out->fBottom)
        out->fTop = out->fBottom = 0.f;

    out->fLeft -= layout().calculatedPadding(YGEdgeLeft);
    out->fTop -= layout().calculatedPadding(YGEdgeTop);
    out->fRight += layout().calculatedPadding(YGEdgeRight);
    out->fBottom += layout().calculatedPadding(YGEdgeBottom);
}

// Asked for several times per node and frame: the caps say it, dynamic_cast is much slower
AKContainer         *AKNode::asContainer()          noexcept { return m_caps.has(ContainerBit)          ? static_cast<AKContainer*>(this)        : nullptr; }
AKRenderable        *AKNode::asRenderable()         noexcept { return m_caps.has(RenderableBit)         ? static_cast<AKRenderable*>(this)       : nullptr; }
AKBackgroundEffect  *AKNode::asBackgroundEffect()   noexcept { return m_caps.has(BackgroundEffectBit)   ? static_cast<AKBackgroundEffect*>(this) : nullptr; }
AKBakeable          *AKNode::asBakeable()           noexcept { return m_caps.has(BakeableBit)           ? static_cast<AKBakeable*>(this)         : nullptr; }
AKSubScene          *AKNode::asSubScene()           noexcept { return m_caps.has(SubSceneBit)           ? static_cast<AKSubScene*>(this)         : nullptr; }

void AKNode::setSlot(AKNode *slot) noexcept
{
    if (slot == this)
        m_slot.reset();
    else
        m_slot.reset(slot);
}

bool AKNode::event(const CZEvent &event) noexcept
{
    // Made from a finger that the node handles itself
    if (event.isPointerEvent() && static_cast<const CZInputEvent&>(event).touchId && AKApp::Get()->touch().handledBy(*this))
    {
        event.ignore();
        return false;
    }

    switch (event.type())
    {
    case CZEvent::Type::Layout:
        layoutEvent((const CZLayoutEvent&)event);
        if (!event.isAccepted())
            return false;
        break;
    case CZEvent::Type::WindowState:
        windowStateEvent((const CZWindowStateEvent&)event);
        if (!event.isAccepted())
            return false;
        break;
    case CZEvent::Type::PointerEnter:
        pointerEnterEvent((const CZPointerEnterEvent&)event);
        if (!event.isAccepted())
            return false;
        break;
    case CZEvent::Type::PointerMove:
        pointerMoveEvent((const CZPointerMoveEvent&)event);
        if (!event.isAccepted())
            return false;
        break;
    case CZEvent::Type::PointerButton:
        pointerButtonEvent((const CZPointerButtonEvent&)event);
        if (!event.isAccepted())
            return false;
        break;
    case CZEvent::Type::PointerScroll:
        pointerScrollEvent((const CZPointerScrollEvent&)event);
        if (!event.isAccepted())
            return false;
        break;
    case CZEvent::Type::PointerLeave:
        pointerLeaveEvent((const CZPointerLeaveEvent&)event);
        if (!event.isAccepted())
            return false;
        break;
    case CZEvent::Type::TabletToolEnter:
        tabletEnterEvent((const CZTabletToolEnterEvent&)event);
        if (!event.isAccepted())
            return false;
        break;
    case CZEvent::Type::TabletToolMove:
        tabletMoveEvent((const CZTabletToolMoveEvent&)event);
        if (!event.isAccepted())
            return false;
        break;
    case CZEvent::Type::TabletToolTip:
        tabletTipEvent((const CZTabletToolTipEvent&)event);
        if (!event.isAccepted())
            return false;
        break;
    case CZEvent::Type::TabletToolButton:
        tabletButtonEvent((const CZTabletToolButtonEvent&)event);
        if (!event.isAccepted())
            return false;
        break;
    case CZEvent::Type::TabletToolLeave:
        tabletLeaveEvent((const CZTabletToolLeaveEvent&)event);
        if (!event.isAccepted())
            return false;
        break;
    case CZEvent::Type::TouchDown:
        AKApp::Get()->touch().setHandledBy(*this, true); // Unless the default handler is called
        touchDownEvent((const CZTouchDownEvent&)event);
        if (!event.isAccepted())
            return false;
        break;
    case CZEvent::Type::TouchMove:
        touchMoveEvent((const CZTouchMoveEvent&)event);
        if (!event.isAccepted())
            return false;
        break;
    case CZEvent::Type::TouchUp:
        touchUpEvent((const CZTouchUpEvent&)event);
        if (!event.isAccepted())
            return false;
        break;
    case CZEvent::Type::TouchCancel:
        touchCancelEvent((const CZTouchCancelEvent&)event);
        if (!event.isAccepted())
            return false;
        break;
    case CZEvent::Type::KeyboardEnter:
        keyboardEnterEvent((const CZKeyboardEnterEvent&)event);
        if (!event.isAccepted())
            return false;
        break;
    case CZEvent::Type::KeyboardKey:
        keyboardKeyEvent((const CZKeyboardKeyEvent&)event);
        if (!event.isAccepted())
            return false;
        break;
    case CZEvent::Type::KeyboardLeave:
        keyboardLeaveEvent((const CZKeyboardLeaveEvent&)event);
        if (!event.isAccepted())
            return false;
        break;
    case CZEvent::Type::AKSceneChanged:
        sceneChangedEvent((const AKSceneChangedEvent&)event);
        if (!event.isAccepted())
            return false;
        break;
    case CZEvent::Type::ColorScheme:
        colorSchemeEvent((const CZColorSchemeEvent&)event);
        if (!event.isAccepted())
            return false;
        break;
    default:
        return AKObject::event(event);
    }

    return true;
}

void AKNode::layoutEvent(const CZLayoutEvent &event)
{
    onLayoutChanged.notify(event);
    ((const CZEvent&)event).ignore();
}

void AKNode::colorSchemeEvent(const CZColorSchemeEvent &event)
{
    applyColorScheme(event.scheme);
}

void AKNode::windowStateEvent(const CZWindowStateEvent &event)
{
    ((const CZEvent&)event).ignore();
}

void AKNode::pointerEnterEvent(const CZPointerEnterEvent &event)
{
    ((const CZEvent&)event).ignore();
}

void AKNode::pointerMoveEvent(const CZPointerMoveEvent &event)
{
    ((const CZEvent&)event).ignore();
}

void AKNode::pointerButtonEvent(const CZPointerButtonEvent &event)
{
    ((const CZEvent&)event).ignore();
}

void AKNode::pointerScrollEvent(const CZPointerScrollEvent &event)
{
    ((const CZEvent&)event).ignore();
}

void AKNode::pointerLeaveEvent(const CZPointerLeaveEvent &event)
{
    ((const CZEvent&)event).ignore();
}

// The pointer event that does the same as a tablet tool's
template <class T>
static T PointerEventFrom(const CZInputEvent &e) noexcept
{
    T event {};
    event.device = e.device;
    event.pen = e.pen;
    event.serial = e.serial;
    event.userData = e.userData;
    event.ms = e.ms;
    event.us = e.us;
    return event;
}

/* Sent instead of calling the handler: event filters see it, e.g. MToplevel's one on its root node,
 * which moves and resizes the window. */
void AKNode::sendAsPointer(const CZInputEvent &tabletEvent, const CZInputEvent &pointerEvent) noexcept
{
    CZCore::Get()->sendEvent(pointerEvent, *this);

    if (!pointerEvent.isAccepted())
        tabletEvent.ignore();
}

void AKNode::tabletEnterEvent(const CZTabletToolEnterEvent &event)
{
    auto e { PointerEventFrom<CZPointerEnterEvent>(event) };
    e.pos = event.pos;
    sendAsPointer(event, e);
}

void AKNode::tabletMoveEvent(const CZTabletToolMoveEvent &event)
{
    const auto &pen { event.pen };
    const bool scrolled { pen && pen->changedAxes.has(CZTabletToolSample::Wheel) && pen->wheelDegrees != 0.f };
    const bool moved { !pen || pen->changedAxes.has(CZTabletToolSample::Position) };

    if (!scrolled && !moved)
    {
        static_cast<const CZEvent&>(event).ignore();
        return;
    }

    // Either may destroy the node
    CZWeak<AKNode> self { this };

    if (moved)
    {
        auto e { PointerEventFrom<CZPointerMoveEvent>(event) };
        e.pos = event.pos;
        sendAsPointer(event, e);
    }

    if (scrolled && self)
    {
        auto e { PointerEventFrom<CZPointerScrollEvent>(event) };
        e.source = CZPointerScrollEvent::Wheel;
        e.hasY = true;
        e.axes.fY = pen->wheelDegrees;
        e.axesDiscrete.fY = pen->wheelClicks * 120;
        sendAsPointer(event, e);
    }
}

void AKNode::tabletTipEvent(const CZTabletToolTipEvent &event)
{
    auto e { PointerEventFrom<CZPointerButtonEvent>(event) };
    e.button = BTN_LEFT;
    e.pressed = event.down;
    sendAsPointer(event, e);
}

void AKNode::tabletButtonEvent(const CZTabletToolButtonEvent &event)
{
    auto e { PointerEventFrom<CZPointerButtonEvent>(event) };
    e.button = CZTabletToolButtonEvent::PointerButton(event.button);
    e.pressed = event.pressed;
    sendAsPointer(event, e);
}

void AKNode::tabletLeaveEvent(const CZTabletToolLeaveEvent &event)
{
    sendAsPointer(event, PointerEventFrom<CZPointerLeaveEvent>(event));
}

void AKNode::touchDownEvent(const CZTouchDownEvent &event)
{
    AKApp::Get()->touch().setHandledBy(*this, false);
    static_cast<const CZEvent&>(event).ignore();
}

void AKNode::touchMoveEvent(const CZTouchMoveEvent &event)
{
    static_cast<const CZEvent&>(event).ignore();
}

void AKNode::touchUpEvent(const CZTouchUpEvent &event)
{
    static_cast<const CZEvent&>(event).ignore();
}

void AKNode::touchCancelEvent(const CZTouchCancelEvent &event)
{
    static_cast<const CZEvent&>(event).ignore();
}

void AKNode::keyboardEnterEvent(const CZKeyboardEnterEvent &event)
{
    ((const CZEvent&)event).ignore();
}

void AKNode::keyboardKeyEvent(const CZKeyboardKeyEvent &event)
{
    ((const CZEvent&)event).ignore();
}

void AKNode::keyboardLeaveEvent(const CZKeyboardLeaveEvent &event)
{
    ((const CZEvent&)event).ignore();
}

void AKNode::sceneChangedEvent(const AKSceneChangedEvent &event)
{
    ((const CZEvent&)event).ignore();
}

void AKNode::RIterator::reset(AKNode *node) noexcept
{
    m_node = node;

    if (m_node)
    {
        m_done = false;
        m_end = m_node->topmostParent();

        if (!m_end)
            m_end = m_node;
    }
    else
    {
        m_done = true;
        m_end = node;
    }
}

void AKNode::Iterator::reset(AKNode *node) noexcept
{
    m_node = node;

    if (m_node)
    {
        m_done = false;
        m_end = m_node->topmostParent();

        if (!m_end)
            m_end = m_node;
    }
    else
    {
        m_done = true;
        m_end = node;
    }
}

void AKNode::Iterator::next() noexcept
{
    m_done = m_end == m_node;

    if (done()) return;

    AKNode *next { m_node->next() };

    if (!next)
    {
        m_node = m_node->parent();
        return;
    }
    else
    {
        AKNode *bottommost { next->bottommostLeftChild() };

        if (bottommost)
        {
            m_node = bottommost;
            return;
        }
        else
            m_node = next;
    }
}

void AKNode::RIterator::next() noexcept
{
    m_done = m_end == m_node;

    if (done()) return;

    AKNode *prev { m_node->prev() };

    if (!prev)
    {
        m_node = m_node->parent();
        return;
    }
    else
    {
        AKNode *bottommost { prev->bottommostRightChild() };

        if (bottommost)
        {
            m_node = bottommost;
            return;
        }
        else
            m_node = prev;
    }
}

void AKNode::Iterator::jumpTo(AKNode *node) noexcept
{
    if (node == m_node) return;

    if (node)
    {
        if (m_end)
        {
            m_done = false;
            m_node = node;
        }
        else
            reset(node);
    }
    else
    {
        m_done = true;
        m_node = m_end = nullptr;
    }
}

void AKNode::RIterator::jumpTo(AKNode *node) noexcept
{
    if (node == m_node) return;

    if (node)
    {
        if (m_end)
        {
            m_done = false;
            m_node = node;
        }
        else
            reset(node);
    }
    else
    {
        m_done = true;
        m_node = m_end = nullptr;
    }
}

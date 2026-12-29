#include <TiltedOnlinePCH.h>

#include <Systems/FaceGenSystem.h>

#include <Games/References.h>

#include <Forms/BGSHeadPart.h>
#include <Forms/TESNPC.h>

#include <Components.h>
#include <World.h>

#include <Structs/Tints.h>

#include <Games/Skyrim/NetImmerse/NiTriBasedGeom.h>
#include <Games/Skyrim/NetImmerse/NiRenderedTexture.h>
#include <Games/Skyrim/NetImmerse/BSShaderProperty.h>
#include <Games/Skyrim/NetImmerse/BSLightingShaderProperty.h>
#include <Games/Skyrim/NetImmerse/BSMaskedShaderMaterial.h>
#include <Games/Memory.h>

__declspec(noinline) NiTriBasedGeom* GetHeadTriBasedGeom(Actor* apActor, uint32_t aPartType)
{
    using TGetObjectByName = NiAVObject*(BSFaceGenNiNode*, const char**, char);
    POINTER_SKYRIMSE(TGetObjectByName, GetObjectByName, 76207);

    BSFaceGenNiNode* pFaceNode = apActor->GetFaceGenNiNode();
    TESNPC* pActorBase = Cast<TESNPC>(apActor->baseForm);

    if (pFaceNode && pActorBase)
    {
        BGSHeadPart* pFacePart = pActorBase->GetHeadPart(aPartType);

        if (pFacePart)
        {
            NiAVObject* pHeadNode = GetObjectByName(pFaceNode, &pFacePart->name.data, 1);

            if (pHeadNode)
            {
                NiTriBasedGeom* pGeometry = pHeadNode->CastToNiTriBasedGeom();

                if (pGeometry)
                {
                    return pGeometry;
                }
            }
        }
    }

    return nullptr;
}

struct TextureHolder;
TP_THIS_FUNCTION(TCreateResourceView, Ni2DBuffer*, TextureHolder, uint32_t, uint32_t);

using TCreateTexture = NiRenderedTexture*(__fastcall)(BSFixedString& aName);
using TCreateTints = void(__fastcall)(const GameArray<TintMask*>& acTints, NiRenderedTexture* apTexture);

void FaceGenSystem::Update(World& aWorld, Actor* apActor, FaceGenComponent& aFaceGenComponent) noexcept
{
    POINTER_SKYRIMSE(NiRTTI, NiMaskedShaderRTTI, 414675);
    POINTER_SKYRIMSE(TCreateTexture, CreateTexture, 70717);
    POINTER_SKYRIMSE(TCreateResourceView, CreateResourceView, 77299);
    POINTER_SKYRIMSE(TCreateTints, CreateTints, 27040);
    POINTER_SKYRIMSE(TextureHolder, s_textureHolder, 411393);

    const auto now = std::chrono::steady_clock::now();
    if (now < aFaceGenComponent.NextLook)
        return;
    // Until there is a head to paint, every frame may bring it.
    if (aFaceGenComponent.Texture)
        aFaceGenComponent.NextLook = now + 500ms;

    auto pTriBasedGeom = GetHeadTriBasedGeom(apActor, 1);

    if (!pTriBasedGeom)
        return;

    BSShaderProperty* pShaderProperty = niptr_cast<BSShaderProperty>(pTriBasedGeom->effect);

    if (!pShaderProperty)
        return;

    if (pTriBasedGeom == aFaceGenComponent.Head && pShaderProperty->GetRTTI() == NiMaskedShaderRTTI.Get() &&
        static_cast<BSMaskedShaderMaterial*>(static_cast<BSLightingShaderProperty*>(pShaderProperty)->material)->renderedTexture.object == aFaceGenComponent.Texture)
    {
        // It has to last until the next try would be due. A game that takes it away every second is no different from one that does so at once.
        if (now >= aFaceGenComponent.NextPaint)
            aFaceGenComponent.Again = 0;
        return;
    }
    if (pTriBasedGeom != aFaceGenComponent.Head)
        aFaceGenComponent.Again = 0, aFaceGenComponent.NextPaint = {};
    else if (now < aFaceGenComponent.NextPaint)
        return;

    pShaderProperty->IncRef();

    BSLightingShaderProperty* pLightingShader = static_cast<BSLightingShaderProperty*>(pShaderProperty);

    if (pLightingShader->GetRTTI() == NiMaskedShaderRTTI.Get())
    {
        BSMaskedShaderMaterial* pMaterial = static_cast<BSMaskedShaderMaterial*>(pLightingShader->material);

        BSFixedString name("");
        auto pTexture = CreateTexture(name);
        pTexture->buffer = CreateResourceView(s_textureHolder.Get(), 512, 512);

        auto& tintsEntries = aFaceGenComponent.FaceTints.Entries;

        GameArray<TintMask*> tints;
        tints.capacity = tints.length = aFaceGenComponent.FaceTints.Entries.size() & 0xFFFFFFFF;
        tints.data = (TintMask**)Memory::Allocate(sizeof(TintMask*) * tints.length);

        for (auto i = 0u; i < tints.length; ++i)
        {
            tints[i] = Memory::New<TintMask>();

            tints[i]->alpha = tintsEntries[i].Alpha;
            tints[i]->color = tintsEntries[i].Color;
            tints[i]->type = tintsEntries[i].Type;

            auto pNewTexture = Memory::New<TESTexture>();
            pNewTexture->Construct();
            pNewTexture->Init();

            pNewTexture->name.Set(tintsEntries[i].Name.c_str());

            tints[i]->texture = pNewTexture;
        }

        CreateTints(tints, pTexture);

        for (auto i = 0u; i < tints.length; ++i)
        {
            tints[i]->texture->~TESTexture();
            Memory::Free(tints[i]->texture);
            Memory::Free(tints[i]);
        }

        Memory::Free(tints.data);

        pMaterial->renderedTexture = pTexture;

        if (aFaceGenComponent.Texture)
            spdlog::info("Painted the new head of {:X}", apActor->formID);
        // Should the game insist on its own colors, this one doesn't make a new texture twice a second.
        if (pTriBasedGeom == aFaceGenComponent.Head)
            aFaceGenComponent.NextPaint = now + 500ms * (1 << std::min(++aFaceGenComponent.Again, 8u));
        aFaceGenComponent.Head = pTriBasedGeom;
        pTexture->IncRef();
        Forget(aFaceGenComponent);
        aFaceGenComponent.Texture = pTexture;
    }

    pShaderProperty->DecRef();
}

void FaceGenSystem::Forget(FaceGenComponent& aFaceGenComponent) noexcept
{
    if (auto* pTexture = std::exchange(aFaceGenComponent.Texture, nullptr))
        pTexture->DecRef();
}

void FaceGenSystem::OnRemoved(entt::registry& aRegistry, const entt::entity aEntity) noexcept
{
    Forget(aRegistry.get<FaceGenComponent>(aEntity));
}

void FaceGenSystem::Setup(World& aWorld, const entt::entity aEntity, const Tints& acTints) noexcept
{
    if (acTints.Entries.empty())
        return;

    if (auto* pBefore = aWorld.try_get<FaceGenComponent>(aEntity))
        Forget(*pBefore);
    auto& component = aWorld.emplace_or_replace<FaceGenComponent>(aEntity);
    component.FaceTints = acTints;
}

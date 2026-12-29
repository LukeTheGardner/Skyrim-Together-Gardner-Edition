#include <Services/DebugService.h>

#include <PlayerCharacter.h>
#include <Forms/TESQuest.h>
#include <imgui.h>

void DebugService::DrawQuestDebugView()
{
    auto* pPlayer = PlayerCharacter::Get();
    if (!pPlayer)
        return;

    ImGui::SetNextWindowSize(ImVec2(390, 440), ImGuiCond_FirstUseEver);
    if (ImGui::Begin("My journal"))
    {
        ImGui::TextWrapped("Local progress only. Joining or leading a party cannot import another journal.");
        Set<uint32_t> foundQuests{};
        for (const auto& objective : pPlayer->objectives)
        {
            TESQuest* pQuest = objective.instance ? objective.instance->quest : nullptr;
            if (!pQuest || !pQuest->IsActive() || pQuest->stages.Empty() || !foundQuests.insert(pQuest->formID).second)
                continue;

            ImGui::PushID(static_cast<int>(pQuest->formID));
            const char* pName = pQuest->idName.AsAscii();
            if (ImGui::TreeNode("progress", "%s  |  Stage %u", pName ? pName : "Quest", static_cast<unsigned>(pQuest->currentStage)))
            {
                ImGui::Text("Form %08X", pQuest->formID);
                for (auto* pStage : pQuest->stages)
                {
                    if (pStage && pStage->IsDone())
                        ImGui::BulletText("Reached stage %u", static_cast<unsigned>(pStage->stageIndex));
                }
                ImGui::TreePop();
            }
            ImGui::PopID();
        }
    }
    ImGui::End();
}

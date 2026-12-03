#pragma once
#include "MovementEngine.h"

class Movement {
public:
    void Configure(const DK2ML_API& api, float speed, float sprint, bool diagnostics);
    void Tick(void* client, const void* actor, const engine::Matrix& view);
    void Suspend(void* client, const char* reason, bool resumeHeldInput = false);
    void Forget();
    void ScaleAdvance(DK2ML_Regs* registers);
    void SteerAdvance(DK2ML_Regs* registers);
    bool BeginNativeTick(void* actor, int elapsedMs);
    void EndNativeTick();
    float SnapshotSpeed() const;
    bool SprintAnimation() const { return sprinting_ && SnapshotSpeed() > 0; }
    bool LocalLocomotion(const engine::Vec3& facing, engine::Vec3& direction, float& speed) const;
private:
    bool OwnsRoute(const void* actor) const;
    const DK2ML_API* api_ = nullptr;
    DWORD thread_ = 0;
    bool diagnostics_ = false;
    float speed_ = 1, sprint_ = 1.35f;
    bool armed_ = true;
    bool ownsRoute_ = false;
    bool scaled_ = false;
    bool sprinting_ = false;
    bool directActive_ = false, directInProgress_ = false;
    void* directActor_ = nullptr;
    engine::Vec3 directStart_{};
    float locomotionSpeed_ = 0;
    engine::Vec3 locomotionDirection_{};
    float animationAhead_ = 0, animationRight_ = 0;
    int directElapsedMs_ = 0;
    ULONGLONG locomotionTime_ = 0;
    unsigned blockedTicks_ = 0;
    void* owner_ = nullptr;
    uint32_t id_ = 0;
    movement_engine::Route route_{};
    float dx_ = 0, dz_ = 0;
    float intentX_ = 0, intentZ_ = 0;
    engine::Vec3 inputAxes_[2]{};
    ULONGLONG nextStepLog_ = 0;
    ULONGLONG nextOrder_ = 0, nextLog_ = 0;
};

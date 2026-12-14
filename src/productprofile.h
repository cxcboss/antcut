#pragma once

// Versioned product capability contract, independent of authorization.
// This initial profile describes the migration barrier; it does not grant
// permission, turn on unrelated experiments, or certify runtime acceptance.
namespace ProductProfile {
inline constexpr int version = 1;
enum class Tier { Standard, Preview };
inline constexpr Tier installedTier = Tier::Standard;

enum class Purpose {
    LegacyPlanner,
    FrozenCurrentEdit,
    FrozenDirectionalEdit,
    FrozenReadEvidence,
    PureConsultation,
    LocalExactCompound,
    FrozenFiniteEdit,
    FrozenWholeEdit,
    RecognitionPlanner
};

enum class Availability { CompatibleLegacy, Candidate, PurposeBoundary };
struct Capability {
    Availability availability;
    bool mandatoryFinalHostGuard;
};

// Candidate describes an existing independently gated route; it is not a
// default-on switch. Preview does not expand an owner's media/write grants.
// Directional/read/recognition purposes already enforce their own boundary,
// independently of the legacy final-guard diagnostic switch.
constexpr Capability capability(Tier tier, Purpose purpose) {
    switch (purpose) {
    case Purpose::FrozenCurrentEdit:
        return {tier == Tier::Preview ? Availability::PurposeBoundary
                                      : Availability::Candidate, true};
    case Purpose::LocalExactCompound:
    case Purpose::PureConsultation:
        return {Availability::PurposeBoundary, true};
    case Purpose::FrozenDirectionalEdit:
    case Purpose::FrozenReadEvidence:
    case Purpose::RecognitionPlanner:
        return {Availability::Candidate, true};
    case Purpose::FrozenFiniteEdit:
    case Purpose::FrozenWholeEdit:
        return {Availability::Candidate, false};
    case Purpose::LegacyPlanner:
        return {Availability::CompatibleLegacy, false};
    }
    return {Availability::Candidate, false};
}

constexpr bool requiresFinalGuard(Purpose purpose, bool strictAudit) {
    return strictAudit || capability(installedTier, purpose).mandatoryFinalHostGuard;
}

// Legacy transport still exposes retained native identifiers. Neither tier
// can be advertised as production-purpose-safe until all routes migrate and
// actual clean-install/no-environment Mac and Windows acceptance is complete.
inline constexpr bool productionPurposeEgressQualified = false;
} // namespace ProductProfile

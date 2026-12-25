#include "Creatures.h"

#include "Bridge.h"
#include "CreatureNames.h"
#include "Names.h"

namespace DarkLight::Creatures
{
	namespace
	{
		constexpr float kShroudDistance = 5000.0f;
		constexpr float kTargetDistance = 2000.0f;
		constexpr float kSightInterval = 0.2f;
		constexpr float kAirFadeTime = 0.5f;
		constexpr float kReferenceHeight = 128.0f;
		constexpr float kEyeFadeStart = -0.15f;
		constexpr float kEyeFadeEnd = 0.25f;

		struct BoneSegment
		{
			const char* start;
			const char* end;
			float radius;
			float extrude;
		};

		struct CreatureShape
		{
			std::span<const BoneSegment> segments;
			const char* head;
			std::array<RE::NiPoint3, 2> eyes;  // In the head bone's own axes
			std::uint32_t eyeCount;
			float eyeRadius;
			float eyeBrightness;  // Relative to the setting
			float eyeHalo;        // Share of the brightness around the eyes
			float reachScale;
			float strengthScale;
			bool facesForward;
			bool blackBody;
		};

		constexpr std::array<BoneSegment, 11> kHumanoidSegments{ {
			{ "NPC Pelvis [Pelv]", "NPC Spine2 [Spn2]", 11.0f, 0.0f },
			{ "NPC Spine2 [Spn2]", "NPC Neck [Neck]", 12.0f, 0.0f },
			{ "NPC Head [Head]", "NPC Neck [Neck]", 7.5f, 7.0f },
			{ "NPC L UpperArm [LUar]", "NPC L Forearm [LLar]", 4.5f, 0.0f },
			{ "NPC L Forearm [LLar]", "NPC L Hand [LHnd]", 3.5f, 0.0f },
			{ "NPC R UpperArm [RUar]", "NPC R Forearm [RLar]", 4.5f, 0.0f },
			{ "NPC R Forearm [RLar]", "NPC R Hand [RHnd]", 3.5f, 0.0f },
			{ "NPC L Thigh [LThg]", "NPC L Calf [LClf]", 6.5f, 0.0f },
			{ "NPC L Calf [LClf]", "NPC L Foot [LLft ]", 4.5f, 0.0f },
			{ "NPC R Thigh [RThg]", "NPC R Calf [RClf]", 6.5f, 0.0f },
			{ "NPC R Calf [RClf]", "NPC R Foot [Rft ]", 4.5f, 0.0f },
		} };
		// Draugr skeletons spell the left foot [LLft ], the human ones [Lft ].
		constexpr const char* kDraugrLeftFoot = "NPC L Foot [LLft ]";
		constexpr const char* kHumanLeftFoot = "NPC L Foot [Lft ]";

		constexpr std::array<BoneSegment, 12> kWispmotherSegments{ {
			{ "Wisp Pelvis", "Wisp Spine3", 8.0f, 0.0f },
			{ "Wisp Spine3", "Wisp Neck", 8.0f, 0.0f },
			{ "Wisp Head", "Wisp Neck", 6.5f, 6.0f },
			{ "Wisp L Upperarm", "Wisp L Forearm", 3.5f, 0.0f },
			{ "Wisp L Forearm", "Wisp L Finger1 3", 2.5f, 0.0f },
			{ "Wisp R Upperarm", "Wisp R Forearm", 3.5f, 0.0f },
			{ "Wisp R Forearm", "Wisp R Finger1 3", 2.5f, 0.0f },
			{ "Wisp Pelvis", "Wisp L Leg Wrap2", 9.0f, 0.0f },
			{ "Wisp L Leg Wrap2", "Wisp L Leg Wrap4", 6.0f, 0.0f },
			{ "Wisp Pelvis", "Wisp R Leg Wrap2", 9.0f, 0.0f },
			{ "Wisp R Leg Wrap2", "Wisp R Leg Wrap4", 6.0f, 0.0f },
			{ "Wisp Torso Wrap1", "Wisp Torso Wrap4", 5.0f, 0.0f },
		} };

		constexpr std::array<BoneSegment, 1> kWispSegments{ { { "Witchlight Body", "Witchlight Body", 12.0f, 0.0f } } };

		const CreatureShape& GetShape(CreatureKind a_kind)
		{
			static const CreatureShape humanoid{ kHumanoidSegments, "NPC Head [Head]", { RE::NiPoint3{ -2.6f, 7.3f, 3.4f }, RE::NiPoint3{ 2.6f, 7.3f, 3.4f } }, 2, 0.8f, 1.0f, 0.02f, 1.0f, 1.0f, true, false };
			// Her head bone lies on its side: x is up, y forward, z to her left.
			static const CreatureShape wispmother{ kWispmotherSegments, "Wisp Head", { RE::NiPoint3{ 4.0f, 7.4f, -2.7f }, RE::NiPoint3{ 4.0f, 7.4f, 2.7f } }, 2, 0.8f, 1.0f, 0.02f, 1.2f, 1.0f, true, true };
			static const CreatureShape wisp{ kWispSegments, "Witchlight Body", { RE::NiPoint3{}, RE::NiPoint3{} }, 1, 0.6f, 0.1f, 0.0f, 0.9f, 2.0f, false, false };
			switch (a_kind) {
			case CreatureKind::kWispmother:
				return wispmother;
			case CreatureKind::kWisp:
				return wisp;
			default:
				return humanoid;
			}
		}

		/** @brief Recognises a creature by the folder of its race's skeleton, which mods that add variants keep. */
		std::optional<CreatureKind> GetCreatureKind(const RE::Actor& a_actor)
		{
			const auto* race = a_actor.GetRace();
			const char* model = race ? race->skeletonModels[RE::SEXES::kMale].GetModel() : nullptr;
			if (!model)
				return std::nullopt;
			std::string path = model;
			std::ranges::transform(path, path.begin(), [](unsigned char a_char) { return a_char == '/' ? '\\' : static_cast<char>(std::tolower(a_char)); });
			if (path.contains("actors\\draugr\\"))
				return CreatureKind::kDraugr;
			if (path.contains("actors\\wisp\\"))
				return CreatureKind::kWispmother;
			if (path.contains("actors\\witchlight\\"))
				return CreatureKind::kWisp;
			return std::nullopt;
		}

		struct Shroud
		{
			RE::NiPointer<RE::NiAVObject>                                        root;
			std::array<RE::NiPointer<RE::NiAVObject>, kMaxCapsulesPerShroud * 2> bones;
			RE::NiPointer<RE::NiAVObject>                                        head;
			std::vector<RE::NiPointer<RE::NiAVObject>>                           hidden;  // Meshes and lights
			CreatureKind                                                         kind = CreatureKind::kHumanoid;
			const char*                                                          name = nullptr;
			std::string                                                          originalName;
			bool                                                                 nameKnown = false;
			std::uint16_t                                                        level = 0;
			float                                                                airDarkness = 0.0f;
			float                                                                sightTimer = 0.0f;
			bool                                                                 inSight = false;
			std::uint32_t                                                        frame = 0;
			bool                                                                 active = false;
		};

		struct Candidate
		{
			float                    distance;
			RE::NiPointer<RE::Actor> actor;
			CreatureKind             kind;
		};

		std::unordered_map<RE::FormID, Shroud>     shrouds;
		std::vector<RE::ActorHandle>               targets;
		std::vector<Candidate>                     candidates;
		std::vector<RE::NiPointer<RE::NiAVObject>> pendingRelease;
		std::uint32_t                              currentFrame = 0;
		bool                                       blackBodies = false;

		Float3 ToFloat3(const RE::NiPoint3& a_point)
		{
			return { a_point.x, a_point.y, a_point.z };
		}

		float Smoothstep(float a_start, float a_end, float a_value)
		{
			const float share = std::clamp((a_value - a_start) / (a_end - a_start), 0.0f, 1.0f);
			return share * share * (3.0f - 2.0f * share);
		}

		template <class Visitor>
		void ForEachActor(Visitor&& a_visit)
		{
			const auto* lists = RE::ProcessLists::GetSingleton();
			if (!lists)
				return;
			for (const auto& handle : lists->highActorHandles) {
				if (const auto actor = handle.get(); actor && !actor->IsPlayerRef() && actor->Is3DLoaded())
					a_visit(*actor);
			}
		}

		/** @brief Ray hits without the player's own collision, which surrounds a first-person camera. */
		class OccluderCollector : public RE::hkpClosestRayHitCollector
		{
		public:
			void AddRayHit(const RE::hkpCdBody& a_body, const RE::hkpShapeRayCastCollectorOutput& a_hit) override
			{
				const RE::hkpCdBody* body = std::addressof(a_body);
				while (body->parent)
					body = body->parent;
				if (RE::TESHavokUtilities::FindCollidableRef(*static_cast<const RE::hkpCollidable*>(body)) == RE::PlayerCharacter::GetSingleton())
					return;
				RE::hkpClosestRayHitCollector::AddRayHit(a_body, a_hit);
			}
		};

		bool IsVisibleFrom(RE::Actor& a_actor, const RE::NiPoint3& a_eye)
		{
			auto* cell = a_actor.GetParentCell();
			auto* world = cell ? cell->GetbhkWorld() : nullptr;
			if (!world)
				return false;
			const float     scale = RE::bhkWorld::GetWorldScale();
			RE::bhkPickData pick{};
			pick.rayInput.from = a_eye * scale;
			pick.rayInput.enableShapeCollectionFilter = false;
			pick.rayInput.filterInfo.SetCollisionLayer(RE::COL_LAYER::kLOS);
			OccluderCollector collector;
			pick.closestRayHitCollector = &collector;
			for (const auto location : { RE::ACTOR_LOS_LOCATION::kEye, RE::ACTOR_LOS_LOCATION::kHead, RE::ACTOR_LOS_LOCATION::kTorso, RE::ACTOR_LOS_LOCATION::kFeet }) {
				collector.Reset();
				pick.rayOutput.Reset();
				pick.rayInput.to = a_actor.CalculateLOSLocation(location) * scale;
				if (!world->PickObject(pick))
					return true;
				const auto* collidable = pick.rayOutput.rootCollidable;
				if (!collidable || RE::TESHavokUtilities::FindCollidableRef(*collidable) == std::addressof(a_actor))
					return true;
			}
			return false;
		}

		void Release(Shroud& a_shroud)
		{
			for (auto& object : a_shroud.hidden) {
				object->SetAppCulled(false);
				pendingRelease.push_back(std::move(object));
			}
			a_shroud.hidden.clear();
			for (auto& bone : a_shroud.bones) {
				if (bone)
					pendingRelease.push_back(std::move(bone));
			}
			if (a_shroud.head)
				pendingRelease.push_back(std::move(a_shroud.head));
			if (a_shroud.root)
				pendingRelease.push_back(std::move(a_shroud.root));
		}

		void FlushReleases()
		{
			// The last reference to an unloaded model must be dropped on the main thread.
			if (pendingRelease.empty())
				return;
			if (auto* tasks = SKSE::GetTaskInterface())
				tasks->AddTask([nodes = std::move(pendingRelease)]() mutable { nodes.clear(); });
			pendingRelease = {};
		}

		void Hide(Shroud& a_shroud, RE::NiAVObject& a_object)
		{
			if (a_object.GetAppCulled())
				return;
			a_object.SetAppCulled(true);
			if (std::ranges::none_of(a_shroud.hidden, [&](const auto& a_hidden) { return a_hidden.get() == &a_object; }))
				a_shroud.hidden.emplace_back(&a_object);
		}

		void ReplaceModel(Shroud& a_shroud, bool a_blackBody)
		{
			RE::BSVisit::TraverseScenegraphObjects(a_shroud.root.get(), [&](RE::NiAVObject* a_object) {
				if (auto* geometry = a_object->AsGeometry()) {
					// Only lit meshes can be blackened; the glowing shells over them add light.
					if (a_blackBody && geometry->lightingShaderProp_cast())
						Bridge::AddBlack(geometry);
					else
						Hide(a_shroud, *geometry);
				} else if (netimmerse_cast<RE::NiLight*>(a_object)) {
					// Darkness gives no light.
					Hide(a_shroud, *a_object);
				}
				return RE::BSVisit::BSVisitControl::kContinue;
			});
		}

		void FindBones(Shroud& a_shroud, RE::NiAVObject& a_root, const CreatureShape& a_shape)
		{
			a_shroud.root.reset(&a_root);
			a_shroud.head.reset(a_root.GetObjectByName(a_shape.head));
			for (std::size_t i = 0; i < a_shape.segments.size(); ++i) {
				const auto& segment = a_shape.segments[i];
				a_shroud.bones[i * 2].reset(a_root.GetObjectByName(segment.start));
				auto* end = a_root.GetObjectByName(segment.end);
				if (!end && std::strcmp(segment.end, kDraugrLeftFoot) == 0)
					end = a_root.GetObjectByName(kHumanLeftFoot);
				a_shroud.bones[i * 2 + 1].reset(end);
			}
		}

		void UpdateName(Shroud& a_shroud, RE::Actor& a_actor)
		{
			const auto original = Names::GetOriginal(a_actor);
			if (a_shroud.nameKnown && a_shroud.originalName == original)
				return;
			a_shroud.nameKnown = true;
			a_shroud.originalName = original;
			a_shroud.name = Names::GetVoidName(a_shroud.kind, original);
			logger::info("{} ({:08X}, level {}) is {}", original, a_actor.GetFormID(), a_actor.GetLevel(), a_shroud.name ? a_shroud.name : "living darkness");
		}

		void Add(RE::Actor& a_actor, CreatureKind a_kind, const Settings& a_settings, const RE::NiPoint3& a_eye, FrameData& a_frame)
		{
			auto* root = a_actor.Get3D(false);
			if (!root || a_frame.shroudCount >= kMaxShrouds)
				return;

			const auto& shape = GetShape(a_kind);
			auto&       shroud = shrouds[a_actor.GetFormID()];
			if (shroud.root.get() != root || shroud.kind != a_kind) {
				Release(shroud);
				shroud.kind = a_kind;
				shroud.nameKnown = false;
				FindBones(shroud, *root, shape);
			}
			shroud.frame = currentFrame;
			shroud.active = false;
			shroud.level = a_actor.GetLevel();

			const float   height = a_actor.GetHeight();
			const float   scale = a_kind == CreatureKind::kWisp || !std::isfinite(height) || height <= 0.0f ? 1.0f : std::clamp(height / kReferenceHeight, 0.25f, 4.0f);
			const auto    firstCapsule = a_frame.shroudCount * kMaxCapsulesPerShroud;
			std::uint32_t capsuleCount = 0;
			constexpr float kUnbounded = std::numeric_limits<float>::max();
			RE::NiPoint3    low{ kUnbounded, kUnbounded, kUnbounded };
			RE::NiPoint3    high{ -kUnbounded, -kUnbounded, -kUnbounded };
			for (std::size_t i = 0; i < shape.segments.size(); ++i) {
				const auto& segment = shape.segments[i];
				const auto* startBone = shroud.bones[i * 2].get();
				const auto* endBone = shroud.bones[i * 2 + 1].get();
				if (!startBone || !endBone)
					continue;
				const RE::NiPoint3 start = startBone->world.translate;
				RE::NiPoint3       end = endBone->world.translate;
				if (segment.extrude > 0.0f) {
					const RE::NiPoint3 axis = start - end;
					const float        length = axis.Length();
					end = length > 1e-3f ? start + axis * (segment.extrude * scale / length) : start;
				}
				const float radius = segment.radius * scale;
				a_frame.capsules[firstCapsule + capsuleCount++] = { ToFloat3(start), radius, ToFloat3(end), 0.0f };
				for (const auto& point : { start, end }) {
					low = { std::min(low.x, point.x - radius), std::min(low.y, point.y - radius), std::min(low.z, point.z - radius) };
					high = { std::max(high.x, point.x + radius), std::max(high.y, point.y + radius), std::max(high.z, point.z + radius) };
				}
			}
			if (capsuleCount == 0)
				return;  // An unknown skeleton keeps its model

			shroud.active = true;
			UpdateName(shroud, a_actor);
			const bool blackBody = shape.blackBody && blackBodies;
			ReplaceModel(shroud, blackBody);

			const RE::NiPoint3 center = (low + high) * 0.5f;
			const float        bodyRadius = (high - center).Length();
			auto&              data = a_frame.shrouds[a_frame.shroudCount++];
			data = {};
			data.center = ToFloat3(center);
			data.smokeRadius = bodyRadius + a_settings.smokeReach * shape.reachScale;
			data.boundRadius = bodyRadius + a_settings.shroudReach * shape.reachScale;
			data.eyeRadius = shape.eyeRadius * scale;
			data.firstCapsule = firstCapsule;
			data.capsuleCount = capsuleCount;
			data.blackBody = blackBody;
			data.reachScale = shape.reachScale;
			data.eyeHalo = shape.eyeHalo;
			data.strengthScale = shape.strengthScale * DarkLightCreatures::GetLevelScale(shroud.level, a_settings.shroudLevelGrowth);

			// The air must not darken through walls.
			const float frameTime = std::clamp(RE::GetSecondsSinceLastFrame(), 0.0f, 0.1f);
			shroud.sightTimer -= frameTime;
			if (shroud.sightTimer <= 0.0f) {
				shroud.sightTimer = kSightInterval;
				shroud.inSight = IsVisibleFrom(a_actor, a_eye);
			}
			const float fade = frameTime / kAirFadeTime;
			shroud.airDarkness = std::clamp(shroud.airDarkness + (shroud.inSight ? fade : -fade), 0.0f, 1.0f);
			data.airDarkness = shroud.airDarkness;

			if (!shroud.head || a_actor.IsDead())
				return;
			const auto&        head = shroud.head->world;
			const RE::NiPoint3 forward = head.rotate * RE::NiPoint3{ 0.0f, 1.0f, 0.0f };
			for (std::uint32_t i = 0; i < shape.eyeCount; ++i) {
				const RE::NiPoint3 position = head * shape.eyes[i];
				RE::NiPoint3       toEye = a_eye - position;
				toEye.Unitize();
				const float visibility = shape.facesForward ? Smoothstep(kEyeFadeStart, kEyeFadeEnd, forward.Dot(toEye)) : 1.0f;
				data.eyes[i] = { position.x, position.y, position.z, visibility * shape.eyeBrightness };
			}
		}

		bool IsTarget(const RE::Actor& a_actor)
		{
			return std::ranges::any_of(targets, [&](const auto& a_handle) { return a_handle.get().get() == &a_actor; });
		}

		void PublishNames()
		{
			std::vector<Names::Creature> creatures;
			for (const auto& [formID, shroud] : shrouds) {
				if (shroud.active)
					creatures.push_back({ formID, shroud.name, shroud.level });
			}
			std::ranges::sort(creatures, {}, &Names::Creature::actor);
			Names::Publish(std::move(creatures));
		}
	}

	void Collect(const Settings& a_settings, const RE::NiPoint3& a_eye, FrameData& a_frame)
	{
		if (const bool canDrawBlack = Bridge::CanDrawBlack(); canDrawBlack != blackBodies) {
			ReleaseAll();  // A Maiden's hidden meshes must come back before they can be drawn black
			blackBodies = canDrawBlack;
		}
		++currentFrame;
		a_frame.shroudCount = 0;
		Bridge::ClearBlack();
		std::erase_if(targets, [](const auto& a_handle) { return !a_handle.get(); });

		candidates.clear();
		if (a_settings.shroudDraugr || a_settings.shroudWispmothers || a_settings.shroudWisps || !targets.empty()) {
			ForEachActor([&](RE::Actor& a_actor) {
				const float distance = a_eye.GetDistance(a_actor.GetPosition());
				if (a_actor.IsDisabled() || distance > kShroudDistance)
					return;
				const auto kind = GetCreatureKind(a_actor);
				if (IsTarget(a_actor) ||
					(kind == CreatureKind::kDraugr && a_settings.shroudDraugr) ||
					(kind == CreatureKind::kWispmother && a_settings.shroudWispmothers) ||
					(kind == CreatureKind::kWisp && a_settings.shroudWisps))
					candidates.push_back({ distance, RE::NiPointer<RE::Actor>(&a_actor), kind.value_or(CreatureKind::kHumanoid) });
			});
			std::ranges::sort(candidates, {}, &Candidate::distance);
			for (const auto& candidate : candidates)
				Add(*candidate.actor, candidate.kind, a_settings, a_eye, a_frame);
			candidates.clear();
		}

		std::erase_if(shrouds, [](auto& a_entry) {
			if (a_entry.second.frame == currentFrame)
				return false;
			Release(a_entry.second);
			return true;
		});
		PublishNames();
		FlushReleases();
	}

	void ReleaseAll()
	{
		for (auto& [formID, shroud] : shrouds)
			Release(shroud);
		shrouds.clear();
		Bridge::ClearBlack();
		PublishNames();
		FlushReleases();
	}

	void ClearTargets()
	{
		targets.clear();
	}

	void ToggleTarget(const RE::NiPoint3& a_eye)
	{
		RE::NiPointer<RE::Actor> target;
		if (auto* pick = RE::CrosshairPickData::GetSingleton()) {
			if (const auto ref = pick->GetActiveTarget().get(); ref && ref->As<RE::Actor>())
				target.reset(ref->As<RE::Actor>());
		}
		if (!target) {
			float nearest = kTargetDistance;
			ForEachActor([&](RE::Actor& a_actor) {
				if (const float distance = a_eye.GetDistance(a_actor.GetPosition()); distance < nearest) {
					nearest = distance;
					target.reset(&a_actor);
				}
			});
		}
		if (!target || target->IsPlayerRef())
			return;
		if (std::erase_if(targets, [&](const auto& a_handle) { return a_handle.get() == target; }) == 0)
			targets.push_back(target->GetHandle());
	}
}

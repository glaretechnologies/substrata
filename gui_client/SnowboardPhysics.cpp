/*=====================================================================
SnowboardPhysics.cpp
-------------------
Copyright Glare Technologies Limited 2026 -
=====================================================================*/
#include "SnowboardPhysics.h"


#include "AvatarGraphics.h"
#include "SnowTrackMap.h"
#include "PhysicsWorld.h"
#include "JoltUtils.h"
#include "../audio/AudioEngine.h"
#include <opengl/OpenGLEngine.h>
#include <opengl/ParticleRenderer.h>
#include <utils/ConPrint.h>
#include <utils/Lock.h>
#include <Jolt/Physics/PhysicsSystem.h>
#include <Jolt/Physics/Body/BodyLock.h>
#include <Jolt/Physics/Collision/Shape/BoxShape.h>
#include <Jolt/Physics/Collision/Shape/OffsetCenterOfMassShape.h>
#include <Jolt/Physics/Collision/Shape/RotatedTranslatedShape.h>
#include <Jolt/Physics/Vehicle/WheeledVehicleController.h>
#include <cmath>


// Holding Space for this long gives the full jump_speed. A tap gives min_jump_fraction of it.
static const float jump_full_charge_time = 0.6f;
static const float min_jump_fraction = 0.4f;

// On take-off the legs straighten explosively: crouch goes to 0 at a fast rate for a short time, then the normal in-air tuck takes over.
static const float jump_extend_duration = 0.25f; // s
static const float jump_extend_rate = 5.f; // 1/s.  The normal crouch rate is 8.
static const float jump_hip_extension_speed = 1.f; // m/s.  Upward kick to the torso offset on take-off.

// Torso offset from the target hip position, in seat space (along the board, towards the toes, up).
// Horizontally the torso is a ball on a spring.  Vertically the legs are a shock absorber plus a deliberate stand-up.
static const float torso_horizontal_frequency = 1.5f; // Hz
static const float torso_horizontal_damping = 0.95f; // Damping ratio.  Nearly critical, so little wobble.
static const float torso_absorb_decel = 3.f; // m/s^2.  Steady braking of the torso by the legs on landing.  Dip depth = speed^2 / (2 * this).
static const float torso_landing_hold_time = 0.2f; // s.  Time to stay crouched after absorbing a landing, before standing up.
static const float torso_landing_hold_full_depth = 0.1f; // m.  Dips this deep or deeper get the full hold time; shallower ones proportionally less.
static const float landing_min_air_time = 0.2f; // s.  Touching down after at least this long in the air counts as a landing, for the crouch hold.
static const float landing_hold_window = 0.5f; // s.  Dips that start within this time of a landing hold the crouch.  Other dips, e.g. from carving, don't.
static const float torso_recovery_time = 0.5f; // s.  Time to stand back up to about 95% of the way, without overshoot.
static const float torso_offset_min[3] = { -0.12f, -0.12f, -0.28f }; // m
static const float torso_offset_max[3] = {  0.12f,  0.12f, 0.06f }; // m
static const float torso_max_board_vel_change = 6.f; // m/s per update.  Limits the effect of teleports.
static const float torso_chest_tilt_per_metre = 2.f; // Chest tilt, in radians per metre of horizontal torso offset.

// Arm swing: the arms lag the shoulders' velocity changes, like pendulums, and a soft spring returns them to the procedural pose.
// Angles in seat space: [0] towards +X (along the board), [1] towards +Y (the rider's front), [2] down.
static const float arm_swing_per_shoulder_vel_change = 2.f; // rad/s per m/s, about 1 / arm length.
static const float arm_swing_frequency = 2.5f; // Hz
static const float arm_swing_damping = 0.6f; // Damping ratio.  Underdamped, so the arms swing a little before settling.
static const float arm_swing_min[3] = { -0.7f, -0.7f, -0.3f }; // rad
static const float arm_swing_max[3] = {  0.7f,  0.7f,  0.9f }; // rad
static const float forearm_swing_fraction = 0.5f; // Forearm swing relative to the upper arm, as a fraction of the upper arm swing.

// Spray from the edge of the board.
static const int carve_num_particles = 8192; // Max emission rate is about this / the mean particle life.
static const float carve_min_intensity = 1.f; // Roughly m/s of scraping at the edge.  No spray below this.
static const float carve_max_intensity = 8.f; // Spray is at its strongest from here up.

// Sounds.  The glide and landing sounds are made by scripts/generate_snowboard_sounds.py.  See resources/sounds/sound_credits.txt for the carve loop.
static const float glide_volume = 0.4f; // Volume of a flat board sliding at glide_full_volume_speed or faster.
static const float scrape_volume = 3.0f; // Volume of the edge scraping at full intensity.
static const float landing_volume = 1.0f; // Volume of a landing at landing_full_volume_speed or faster.
static const float glide_full_volume_speed = 15.f; // m/s
static const float landing_min_speed = 0.7f; // m/s, into the ground.  No sound for softer landings.
static const float landing_full_volume_speed = 7.f; // m/s, into the ground.
static const float slide_sound_time_constant = 0.05f; // s.  Smooths changes in the volume of the sliding sounds.
static const float exit_sound_fade_time = 2.f; // s.  The sliding sounds fade out over this time after the rider leaves the board.


SnowboardPhysics::SnowboardPhysics(WorldObject* object_, Reference<Scripting::SnowboardScriptSettings> settings_, PhysicsWorld& world, OpenGLEngine* opengl_engine_, SnowTrackMap* snow_track_map_,
	glare::AudioEngine* audio_engine_, const std::string& base_dir_path)
:	m_opengl_engine(opengl_engine_), snow_track_map(snow_track_map_), have_last_track(false), audio_engine(audio_engine_), cur_glide_level(0), cur_scrape_level(0), exit_glide_level(0), exit_scrape_level(0), exit_fade_time_remaining(0), last_air_vel(0,0,0,0), object(object_), settings(settings_), physics_world(&world), body_id(object_->physics_object->jolt_body_id)
{
	show_debug_vis_obs = false;

	sounds_dir = base_dir_path + "/data/resources/sounds";
	occupied = false;
	jump_was_down = false;
	jump_charge_time = 0;
	grounded = false;
	jump_cooldown = 0;
	jump_extend_time = 0;
	righting_time = 0;
	tipped_time = 0;
	crouch = 0;
	steering = 0;
	forward_direction = 1;
	rider_lean = 0;
	torso_offset_ss = Vec4f(0,0,0,0);
	torso_vel_ss = Vec4f(0,0,0,0);
	torso_hold_time = 0;
	air_time = 0;
	time_since_landing = landing_hold_window;
	arm_swing = Vec4f(0,0,0,0);
	arm_swing_vel = Vec4f(0,0,0,0);
	last_board_vel = Vec4f(0,0,0,0);
	have_last_board_vel = false;

	ground_normal = Vec4f(0,0,1,0);

	JPH::BodyInterface& bodies = world.physics_system->GetBodyInterface();
	original_shape = bodies.GetShape(body_id);
	original_friction = bodies.GetFriction(body_id);

	const JPH::Quat model_to_board = toJoltQuat(settings->model_to_y_forwards_rot_2 * settings->model_to_y_forwards_rot_1);
	const JPH::Quat board_to_model = model_to_board.Conjugated();
	// Jolt bounds are relative to the centre of mass. Put them back in model
	// space before deriving the board's dimensions and suspension locations.
	const JPH::AABox board_bounds = original_shape->GetLocalBounds().Transformed(
		JPH::Mat44::sRotation(model_to_board) * JPH::Mat44::sTranslation(original_shape->GetCenterOfMass()));
	const JPH::Vec3 centre = board_bounds.GetCenter();
	const JPH::Vec3 half_extent = JPH::Vec3::sMax(board_bounds.GetExtent(), JPH::Vec3::sReplicate(0.01f));
	board_bottom_centre_bs = Vec4f(centre.GetX(), centre.GetY(), centre.GetZ() - half_extent.GetZ(), 1);
	board_half_width = half_extent.GetX();
	board_half_length = half_extent.GetY();
	const float convex_radius = myMin(0.02f, half_extent.ReduceMin() * 0.5f);
	JPH::Ref<JPH::Shape> rounded_box = new JPH::BoxShape(half_extent, convex_radius);
	JPH::Ref<JPH::Shape> crash_shape = new JPH::RotatedTranslatedShape(board_to_model * centre, board_to_model, rounded_box);

	// Keep both hulls centred on the original centre of mass so changing hulls
	// does not shift the suspension's force points or the existing mass/inertia.
	riding_shape = new JPH::OffsetCenterOfMassShape(crash_shape, original_shape->GetCenterOfMass() - crash_shape->GetCenterOfMass());
	const float hull_height_offset = 0.15f;
	JPH::Ref<JPH::Shape> raised_box = new JPH::RotatedTranslatedShape(board_to_model * (centre + JPH::Vec3(0,0,hull_height_offset)), board_to_model, rounded_box);
	raised_riding_shape = new JPH::OffsetCenterOfMassShape(raised_box, original_shape->GetCenterOfMass() - raised_box->GetCenterOfMass());

	JPH::VehicleConstraintSettings vehicle;
	vehicle.mUp = board_to_model * JPH::Vec3(0,0,1);
	vehicle.mForward = board_to_model * JPH::Vec3(0,1,0);
	vehicle.mMaxPitchRollAngle = Maths::pi<float>(); // Tilt limit starts disabled; update() engages it while riding upright.

	const float radius = myClamp(half_extent.GetX() * 0.4f, 0.015f, 0.07f);
	const float clearance = 0.015f; // About 1 cm under load, keeping the hull clear of small terrain seams.
	const float max_suspension_length = 0.16f;
	const float attachment_z = centre.GetZ() - half_extent.GetZ() + max_suspension_length + radius - clearance;
	for(int i=0; i<4; ++i)
	{
		JPH::WheelSettingsWV* wheel = new JPH::WheelSettingsWV();
		wheel->mPosition = board_to_model * JPH::Vec3(
			centre.GetX() + ((i & 1) ? 1.f : -1.f) * half_extent.GetX(),
			centre.GetY() + ((i & 2) ? 1.f : -1.f) * half_extent.GetY() * 0.8f, attachment_z);
		// Support the edges, but apply suspension forces along the centre-of-mass
		// longitudinal axis so the four springs do not fight the carving roll.
		wheel->mEnableSuspensionForcePoint = true;
		wheel->mSuspensionForcePoint = original_shape->GetCenterOfMass() + board_to_model *
			JPH::Vec3(0, ((i & 2) ? 1.f : -1.f) * half_extent.GetY() * 0.8f, 0);
		wheel->mSuspensionDirection = -vehicle.mUp;
		wheel->mSteeringAxis = vehicle.mUp;
		wheel->mWheelUp = vehicle.mUp;
		wheel->mWheelForward = vehicle.mForward;
		wheel->mRadius = radius;
		wheel->mWidth = radius * 2;
		wheel->mSuspensionMinLength = 0.02f;
		wheel->mSuspensionMaxLength = max_suspension_length;
		wheel->mSuspensionSpring.mFrequency = 7.0f;
		wheel->mSuspensionSpring.mDamping = 1.0f;
		wheel->mMaxSteerAngle = 0;
		wheel->mMaxBrakeTorque = 0;
		wheel->mMaxHandBrakeTorque = 0;
		// Riding grip is applied by our controller, not the tire solver.
		for(size_t z=0; z<wheel->mLongitudinalFriction.mPoints.size(); ++z)
			wheel->mLongitudinalFriction.mPoints[z].mY = 0;
		for(size_t z=0; z<wheel->mLateralFriction.mPoints.size(); ++z)
			wheel->mLateralFriction.mPoints[z].mY = 0;
		vehicle.mWheels.push_back(wheel);
	}
	JPH::WheeledVehicleControllerSettings* controller = new JPH::WheeledVehicleControllerSettings();
	controller->mEngine.mMaxTorque = 0;
	controller->mTransmission.mMode = JPH::ETransmissionMode::Manual; // Stay in neutral; retain the required positive clutch strength.
	// Jolt requires connected differential torque ratios to sum to one, even
	// with no engine torque. Neutral gear and a disengaged clutch keep the probes uncoupled.
	controller->mDifferentials.resize(1);
	controller->mDifferentials[0].mLeftWheel = 0;
	controller->mDifferentials[0].mRightWheel = 1;
	controller->mDifferentials[0].mEngineTorqueRatio = 1.f;
	vehicle.mController = controller;

	// Keep the existing mass and inertia. Only replace the collision hull; the
	// visual model, model-space origin and rider bindings are unchanged.
	bodies.SetShape(body_id, riding_shape, /*inUpdateMassProperties=*/false, JPH::EActivation::Activate);
	bodies.SetFriction(body_id, 0.8f); // Parked hull friction, including when tipped over.
	original_enhanced_internal_edge_removal = false;
	original_object_layer = bodies.GetObjectLayer(body_id);
	{
		JPH::BodyLockWrite lock(world.physics_system->GetBodyLockInterface(), body_id);
		assert(lock.Succeeded());
		JPH::Body& body = lock.GetBody();
		original_enhanced_internal_edge_removal = body.GetEnhancedInternalEdgeRemoval();
		body.SetEnhancedInternalEdgeRemoval(true);
		vehicle_constraint = new JPH::VehicleConstraint(body, vehicle);
	}
	static_cast<JPH::WheeledVehicleController*>(vehicle_constraint->GetController())->GetTransmission().Set(0, 0.f);
	vehicle_constraint->SetVehicleCollisionTester(new JPH::VehicleCollisionTesterCastSphere(Layers::MOVING, radius, JPH::Vec3(0,0,1), degreeToRad(65.f)));
	world.physics_system->AddConstraint(vehicle_constraint);
	world.physics_system->AddStepListener(vehicle_constraint);
	suspension_enabled = true;
	setSuspensionEnabled(false); // Unoccupied boards start as ordinary rigid bodies.
}


SnowboardPhysics::~SnowboardPhysics()
{
	removeVisualisationObs();
	if(m_opengl_engine)
		m_opengl_engine->getParticleRenderer().removeEmitter(carve_emitter); // Does nothing if carve_emitter is null.
	removeSlideAudioSource();
	setSuspensionEnabled(false);
	vehicle_constraint = nullptr;
}


void SnowboardPhysics::setSuspensionEnabled(bool enabled)
{
	if(enabled == suspension_enabled)
		return;

	if(suspension_enabled)
	{
		physics_world->physics_system->RemoveStepListener(vehicle_constraint);
		physics_world->physics_system->RemoveConstraint(vehicle_constraint);
	}

	// The body may already have been removed during object/script reload.
	bool body_exists = false;
	JPH::RefConst<JPH::Shape> target_shape = enabled ? riding_shape : original_shape;
	{
		JPH::BodyLockWrite lock(physics_world->physics_system->GetBodyLockInterface(), body_id);
		if(lock.Succeeded())
		{
			body_exists = true;
			JPH::Body& body = lock.GetBody();
			body.SetFriction(enabled ? 0.02f : original_friction);
			body.SetEnhancedInternalEdgeRemoval(enabled ? true : original_enhanced_internal_edge_removal);
			const JPH::Quat board_to_model = toJoltQuat(settings->model_to_y_forwards_rot_2 * settings->model_to_y_forwards_rot_1).Conjugated();
			if(enabled && (body.GetRotation() * board_to_model * JPH::Vec3(0,0,1)).GetZ() > 0.5f)
				target_shape = raised_riding_shape;
		}
	}
	suspension_enabled = enabled && body_exists;
	if(body_exists)
	{
		JPH::BodyInterface& bodies = physics_world->physics_system->GetBodyInterface();
		bodies.SetObjectLayer(body_id, original_object_layer);
		bodies.SetShape(body_id, target_shape, /*inUpdateMassProperties=*/false, JPH::EActivation::Activate);
		bodies.InvalidateContactCache(body_id);
	}
	if(suspension_enabled)
	{
		// Recreate the constraint so contact IDs and warm-start impulses from the
		// previous ride cannot be reused after the object has moved or terrain changed.
		const JPH::Ref<JPH::ConstraintSettings> constraint_settings = vehicle_constraint->GetConstraintSettings();
		const auto* vehicle_settings = static_cast<const JPH::VehicleConstraintSettings*>(constraint_settings.GetPtr());
		const JPH::RefConst<JPH::VehicleCollisionTester> collision_tester = vehicle_constraint->GetVehicleCollisionTester();
		{
			JPH::BodyLockWrite lock(physics_world->physics_system->GetBodyLockInterface(), body_id);
			vehicle_constraint = new JPH::VehicleConstraint(lock.GetBody(), *vehicle_settings);
		}
		static_cast<JPH::WheeledVehicleController*>(vehicle_constraint->GetController())->GetTransmission().Set(0, 0.f);
		vehicle_constraint->SetVehicleCollisionTester(collision_tester);
		physics_world->physics_system->AddConstraint(vehicle_constraint);
		physics_world->physics_system->AddStepListener(vehicle_constraint);
	}
	grounded = false;
	jump_cooldown = 0;
	steering = 0;
	rider_lean = 0;
}


void SnowboardPhysics::userEnteredVehicle(int seat_index)
{
	assert(seat_index == 0);
	occupied = true;
	setSuspensionEnabled(true);
	jump_was_down = false;
	jump_charge_time = 0;
	torso_offset_ss = torso_vel_ss = Vec4f(0,0,0,0);
	torso_hold_time = 0;
	air_time = 0;
	time_since_landing = landing_hold_window;
	arm_swing = arm_swing_vel = Vec4f(0,0,0,0);
	have_last_board_vel = false;

	if(m_opengl_engine && (carve_emitter.isNull() || carve_emitter->removed))
	{
		// Position, velocity and colours are set in emitCarveParticles().
		ParticleEmitterSettings emitter_settings;
		emitter_settings.num_particles = carve_num_particles;
		emitter_settings.emission_frac = 0;
		emitter_settings.emit_radius = 0.03f;
		emitter_settings.drag = 1.f;
		emitter_settings.min_life = 0.4f;
		emitter_settings.max_life = 1.4f;
		emitter_settings.start_radius = 0.015f;
		emitter_settings.end_radius = 0.04f;
		emitter_settings.start_alpha = 1.f;
		emitter_settings.end_alpha = 0.2f;
		emitter_settings.start_emission = emitter_settings.end_emission = Colour3f(0.f);
		carve_emitter = m_opengl_engine->getParticleRenderer().addEmitter(emitter_settings);
	}

	addSlideAudioSource();
}


void SnowboardPhysics::userExitedVehicle(int old_seat_index)
{
	// Controllers are kept after the rider leaves, so free the emitter and audio source, which use processing time even when idle.
	if(m_opengl_engine)
		m_opengl_engine->getParticleRenderer().finishEmitter(carve_emitter); // Lets spray that is in the air finish.
	carve_emitter = nullptr;

	// Start fading out the sliding sounds.  updateExitSoundFade() removes the audio source at the end of the fade.
	exit_glide_level = cur_glide_level;
	exit_scrape_level = cur_scrape_level;
	exit_fade_time_remaining = exit_sound_fade_time;

	occupied = false;
	setSuspensionEnabled(false);
	righting_time = 0;
	jump_was_down = false;
	jump_charge_time = 0;
	last_physics_input_bitflags = 0;
}


VehiclePhysicsUpdateEvents SnowboardPhysics::update(PhysicsWorld& world, const PlayerPhysicsInput& input, float dt)
{
	if(dt <= 0 || !isFinite(dt))
		return VehiclePhysicsUpdateEvents();

	if(!occupied)
		updateExitSoundFade(world, dt);

	if(!occupied && righting_time <= 0)
		return VehiclePhysicsUpdateEvents();
	JPH::BodyInterface& bodies = world.physics_system->GetBodyInterface();
	const Matrix4f board_to_world = getBodyTransform(world) * object->vehicle_script->getZUpToModelSpaceTransform();
	const Vec4f up = board_to_world * Vec4f(0,0,1,0);
	const Vec4f forward = board_to_world * Vec4f(0,1,0,0);
	const Vec4f right = board_to_world * Vec4f(1,0,0,0);

	// Right the board automatically if the rider has been tipped over for a while.  Repeats until upright.
	tipped_time = (occupied && up[2] < std::cos(degreeToRad(60.f))) ? (tipped_time + dt) : 0;
	if(tipped_time > 0.5f && righting_time <= 0)
	{
		startRightingVehicle();
		tipped_time = 0;
	}

	// Use the unraised hull before the suspension faces sideways or upwards.
	// Hysteresis avoids switching repeatedly near the tipping threshold.
	if(suspension_enabled)
	{
		const JPH::RefConst<JPH::Shape> current_shape = bodies.GetShape(body_id);
		const bool use_raised_hull = up[2] > (current_shape.GetPtr() == raised_riding_shape.GetPtr() ? 0.35f : 0.5f);
		const JPH::RefConst<JPH::Shape> target_shape = use_raised_hull ? raised_riding_shape : riding_shape;
		if(current_shape.GetPtr() != target_shape.GetPtr())
			bodies.SetShape(body_id, target_shape, /*inUpdateMassProperties=*/false, JPH::EActivation::Activate);

		// While riding, keep the board's up vector within max_tilt of world up so it can't flip over.
		// The limit is only engaged once the board is inside the cone, so a board that is mounted while
		// flipped, or is being righted, is not snapped back by the constraint.  Once engaged it stays
		// engaged unless the board is well outside the cone, so solver overshoot does not release it.
		const float max_tilt = degreeToRad(75.f);
		const bool limit_engaged = vehicle_constraint->GetMaxPitchRollAngle() < Maths::pi<float>() * 0.99f;
		const bool engage_limit = occupied && righting_time <= 0 && (up[2] >= std::cos(max_tilt) || (limit_engaged && up[2] >= std::cos(max_tilt + degreeToRad(15.f))));
		if(engage_limit != limit_engaged)
			vehicle_constraint->SetMaxPitchRollAngle(engage_limit ? max_tilt : Maths::pi<float>());
	}
	const Vec4f vel = getLinearVel(world);
	const float speed = vel.length();
	const float mass = 80.f; // Board + rider mass.   myMax(0.1f, object->mass);
	// Contacts and suspension impulses come from the previous physics substep,
	// as with the other vehicle controllers. Use actual loaded supports rather
	// than a centre ray that can miss the ground at a seam or crest.
	Vec4f normal_sum(0,0,0,0);
	Vec4f ground_velocity(0,0,0,0);
	float support_impulse = 0;
	float support_weights[4] = {0,0,0,0};
	bool dynamic_support[4] = {false,false,false,false};
	for(int i=0; i<4; ++i)
	{
		const JPH::Wheel* wheel = vehicle_constraint->GetWheel(i);
		if(suspension_enabled && wheel->HasContact() && wheel->GetSuspensionLambda() > 0)
		{
			JPH::BodyLockRead lock(world.physics_system->GetBodyLockInterface(), wheel->GetContactBodyID());
			if(!lock.Succeeded() || !lock.GetBody().IsInBroadPhase())
				continue; // A terrain LOD replacement may have removed last step's support.
			const Vec4f normal = toVec4fVec(wheel->GetContactNormal());
			if(normal[2] > 0.2f && dot(up, normal) > 0.3f)
			{
				const float weight = wheel->GetSuspensionLambda();
				normal_sum += normal * weight;
				ground_velocity += toVec4fVec(lock.GetBody().GetPointVelocity(wheel->GetContactPosition())) * weight;
				support_impulse += weight;
				support_weights[i] = weight;
				dynamic_support[i] = lock.GetBody().IsDynamic();
			}
		}
	}
	const bool was_grounded = grounded;
	grounded = support_impulse > 1.e-5f && jump_cooldown <= 0;
	if(grounded)
	{
		if(air_time >= landing_min_air_time)
		{
			time_since_landing = 0; // Just landed.
			if(occupied)
				playLandingSound(board_to_world, /*impact_speed=*/-dot(last_air_vel - ground_velocity / support_impulse, normalise(normal_sum)));
		}
		air_time = 0;
	}
	else
	{
		air_time += dt;
		last_air_vel = vel;
		have_last_track = false; // Don't join the track across jumps.
		stopCarveParticles();
	}
	time_since_landing += dt;
	if(grounded)
	{
		ground_velocity = ground_velocity / support_impulse;
		const Vec4f normal = normalise(normal_sum);
		ground_normal = was_grounded ? normalise(ground_normal + (normal - ground_normal) * (1.f - std::exp(-12.f * dt))) : normal;
	}
	const Vec4f relative_vel = vel - (grounded ? ground_velocity : Vec4f(0,0,0,0));
	if(occupied && grounded)
	{
		const Vec4f tangent_forward = normalise(forward - ground_normal * dot(forward, ground_normal));
		const float forward_speed = dot(relative_vel, tangent_forward);
		// Keep the feet planted: reversing travel changes which foot leads.
		// Retain the forward end near rest so sideways slip cannot flip the push direction.
		if(forward_speed > 0.5f)
			forward_direction = 1;
		else if(forward_speed < -0.5f)
			forward_direction = -1;
	}

	float target_lean = 0;
	if(occupied && grounded)
	{
		const Vec4f tangent_forward = normalise(forward - ground_normal * dot(forward, ground_normal));
		const Vec4f tangent_right = normalise(crossProduct(tangent_forward, ground_normal));
		const float forward_speed = dot(relative_vel, tangent_forward);
		const float yaw_rate = dot(toVec4fVec(bodies.GetAngularVelocity(body_id)), ground_normal);
		// tan(lean) = v^2 / (r * g). With signed r = v / yaw_rate, use v * yaw_rate
		// directly, avoiding division by a near-zero turn rate on straight runs.
		const float lateral_accel = -forward_speed * yaw_rate; // Positive towards the board's right edge.
		const float normal_gravity = myMax(1.f, -dot(toVec4fVec(world.physics_system->GetGravity()), ground_normal));
		const float board_lean = std::atan2(dot(up, tangent_right), dot(up, ground_normal));
		target_lean = myClamp(std::atan2(lateral_accel, normal_gravity) - board_lean,
			-degreeToRad(45.f), degreeToRad(45.f)) * myClamp(std::fabs(forward_speed), 0.f, 1.f);
	}
	rider_lean += (target_lean - rider_lean) * (1.f - std::exp(-6.f * dt));

	float steer_input = occupied ? input.axis_left_x : 0;
	if(occupied && (input.A_down || input.left_down))
		steer_input = -1;
	if(occupied && (input.D_down || input.right_down))
		steer_input = 1;
	steer_input = myClamp(steer_input, -1.0f, 1.0f);
	float push = occupied ? myClamp(-input.axis_left_y, 0.0f, 1.0f) : 0;
	if(occupied && (input.W_down || input.up_down))
		push = 1;
	const bool braking = occupied && (input.S_down || input.down_down || input.B_down || input.axis_left_y > 0.2f);
	if(braking)
		push = 0;
	const bool jump = occupied && input.space_down;
	jump_cooldown = myMax(0.0f, jump_cooldown - dt);
	// Holding Space charges the jump; releasing it jumps if grounded.
	if(jump)
		jump_charge_time = myMin(jump_full_charge_time, jump_charge_time + dt);
	const float jump_charge = jump_charge_time / jump_full_charge_time;
	const bool jump_released = jump_was_down && !jump;

	const float blend = 1.0f - std::exp(-8.0f * dt);
	steering += (steer_input - steering) * blend;
	float target_crouch = (occupied && input.C_down) ? 1.0f : myMax(grounded ? 0.0f : 0.65f, myClamp(speed / settings->fast_speed, 0.0f, 1.0f));
	if(jump) // Crouch deeper as the jump charges, beyond the full riding crouch of 1.
		target_crouch = myMax(target_crouch, 0.4f + 0.6f * jump_charge) + 0.5f * jump_charge;
	if(jump_extend_time > 0)
		crouch += (0.f - crouch) * (1.0f - std::exp(-jump_extend_rate * dt)); // Explosive leg extension on take-off.
	else
		crouch += (target_crouch - crouch) * blend;
	jump_extend_time = myMax(0.f, jump_extend_time - dt);

	float target_glide_level = 0; // Volumes of the sliding sounds.  Silent in the air.
	float target_scrape_level = 0;

	if(occupied || righting_time > 0)
	{
		bodies.ActivateBody(body_id);
		const Vec4f normal = grounded ? ground_normal : Vec4f(0,0,1,0);
		if(grounded)
		{
			const Vec4f tangent_forward = normalise(forward - normal * dot(forward, normal));
			const Vec4f tangent_right = normalise(crossProduct(tangent_forward, normal));
			const Vec4f tangent_vel = relative_vel - normal * dot(relative_vel, normal); // Velocity relative to the ground, projected onto the ground plane.
			// Edge grip suppresses sideways slip. Bound the combined resistance so
			// braking, grip and drag cannot reverse the velocity on a long frame.
			const float edge = myClamp(std::fabs(dot(up, tangent_right)) / std::sin(degreeToRad(35.f)), 0.f, 1.f);
			const float load_accel = myMin(20.f, support_impulse / (dt * mass));
			const float lateral_accel = myClamp(dot(relative_vel, tangent_right) * (0.6f + 4.4f * edge),
				-load_accel * (0.12f + 1.1f * edge), load_accel * (0.12f + 1.1f * edge));

			// Get accceleration/decelleration due to air drag.
			const float rho = 0.9f; // Air density (lower in mountains)
			const float C_d_A = 0.5f; // C_d.A is the drag area, about 0.5�0.7 m^2 standing upright and roughly 0.2�0.3 m^2 tucked (according to Claude).
			const float air_resistance_drag_accel_factor = rho * C_d_A / (2 * mass); // Acceleration due to air drag, apart from v^2 factor

			// Get accceleration/decelleration due to friction between the board and the terrain (assume snow for now)
			const float friction_mu = 0.05; // typical for a waxed base on good snow (- Claude)
			const float sliding_friction_accel = friction_mu * load_accel;

			const float tangent_vel_len = tangent_vel.length();
			Vec4f resistance = tangent_right * lateral_accel + tangent_vel * (air_resistance_drag_accel_factor * tangent_vel_len);
			if(tangent_vel_len > 0.001f)
				resistance += normalise(tangent_vel) * sliding_friction_accel;
			if(braking && tangent_vel_len > 0.001f)
				resistance += normalise(tangent_vel) * myMin(settings->brake_acceleration, load_accel * 1.1f);
			const float max_resistance = tangent_vel_len / dt;
			if(resistance.length() > max_resistance)
				resistance = normalise(resistance) * max_resistance;
			const Vec4f force = (tangent_forward * (forward_direction * push * settings->push_acceleration) - resistance) * mass;
			bodies.AddForce(body_id, toJoltVec3(force));
			// Match the suspension solver's two-way interaction with moving platforms.
			for(int i=0; i<4; ++i)
			{
				if(dynamic_support[i])
				{
					const JPH::Wheel* wheel = vehicle_constraint->GetWheel(i);
					bodies.AddForce(wheel->GetContactBodyID(), toJoltVec3(-force * (support_weights[i] / support_impulse)), wheel->GetContactPosition());
				}
			}
			if(jump_released && jump_cooldown == 0)
			{
				const float jump_speed = settings->jump_speed * (min_jump_fraction + (1 - min_jump_fraction) * jump_charge);
				bodies.AddImpulse(body_id, toJoltVec3(normal * (mass * jump_speed)));
				have_last_board_vel = false; // The rider pushes off, so the torso shouldn't be thrown down by the jump.
				torso_vel_ss[2] = myMax(torso_vel_ss[2], jump_hip_extension_speed);
				torso_hold_time = 0;
				jump_extend_time = jump_extend_duration;
				jump_cooldown = 0.3f;
				grounded = false;
			}

			if(occupied)
			{
				// Roughly m/s of scraping at the edge.
				const float carve_intensity = myMin(carve_max_intensity, edge * tangent_vel_len * 0.5f + std::fabs(dot(tangent_vel, tangent_right)));

				emitCarveParticles(board_to_world, normal, tangent_right, tangent_vel, carve_intensity);
				addSnowTrack(board_to_world, normal, edge);

				const float braking_scrape = braking ? (0.6f * myMin(1.f, tangent_vel_len / 6.f)) : 0.f;
				target_scrape_level = myMax(carve_intensity / carve_max_intensity, braking_scrape);
				target_glide_level = std::sqrt(myMin(1.f, tangent_vel_len / glide_full_volume_speed)) * (1 - 0.5f * target_scrape_level); // Less of the base is on the snow when on edge.
				if(tangent_vel_len < 0.3f)
					target_glide_level = target_scrape_level = 0; // Ignore small movements of a board at rest.
			}
			else
				have_last_track = false;
		}


		// Bank onto the inside edge: tan(bank) = v^2 / (r * g) = v * yaw_rate / g.
		// Use the requested turn rate to initiate the carve before yaw has built up.
		const float yaw = -steering * settings->turn_rate * (grounded ? myClamp(speed / 3.0f, 0.0f, 1.0f) : 0.6f);
		Vec4f desired_up = normal;
		if(grounded && righting_time <= 0)
		{
			const Vec4f tangent_forward = normalise(forward - normal * dot(forward, normal));
			const Vec4f tangent_right = normalise(crossProduct(tangent_forward, normal));
			const float normal_gravity = myMax(1.f, -dot(toVec4fVec(world.physics_system->GetGravity()), normal));
			const float bank = myClamp(std::atan2(-dot(relative_vel, tangent_forward) * yaw, normal_gravity),
				-degreeToRad(35.f), degreeToRad(35.f));
			desired_up = normal * std::cos(bank) + tangent_right * std::sin(bank);
		}
		Vec4f correction = (grounded || righting_time > 0) ? crossProduct(up, desired_up) * 8.0f : Vec4f(0,0,0,0);
		if(righting_time > 0 && dot(up, desired_up) < -0.8f)
			correction = right * 6.0f; // Cross product alone is zero when exactly upside down.
		const Vec4f angular_vel = toVec4fVec(bodies.GetAngularVelocity(body_id));
		// Account for the board's small moment of inertia about its long axis.
		// Using mass alone here makes thin boards oscillate violently in roll.
		JPH::Mat44 inertia;
		if(inertia.SetInversed3x3(bodies.GetInverseInertia(body_id)))
		{
			// In the air, preserve pitch and roll momentum. Only assist yaw while
			// steering; releasing the controls leaves the board in free rigid-body motion.
			const Vec4f angular_error = (grounded || righting_time > 0) ? correction + normal * yaw - angular_vel :
				(steer_input != 0 ? normal * (yaw - dot(angular_vel, normal)) : Vec4f(0,0,0,0));
			const Vec4f angular_accel = angular_error * myMin(8.0f, 1.0f / dt);
			bodies.AddTorque(body_id, inertia.Multiply3x3(toJoltVec3(angular_accel)));
		}
		if(righting_time > 1.65f)
			bodies.AddForce(body_id, JPH::Vec3(0,0,mass * 12.0f)); // Give a flipped board clearance to rotate.
	}
	if(occupied)
	{
		// Drive the torso from the board as rendered, so the rider reacts to the motion the viewer sees.  For remote boards, network snapshots
		// set the body state directly, and the rendered transform hides the jump with smooth_translation, which decays at SMOOTHING_DECAY_RATE.
		// The current velocity includes any jump impulse from this update.
		Vec4f rendered_vel = getLinearVel(world);
		if(object->physics_object)
			rendered_vel -= object->physics_object->smooth_translation * PhysicsObject::SMOOTHING_DECAY_RATE;
		updateTorsoSpring(getSeatToWorldTransformNoScale(world, 0, /*smoothed=*/true), rendered_vel, dt);
	}

	if(occupied) // Otherwise updateExitSoundFade() controls the sound.
		updateSlideSound(board_to_world, target_glide_level, target_scrape_level, speed, dt);

	righting_time = myMax(0.0f, righting_time - dt);
	if(jump_released)
		jump_charge_time = 0; // A release while airborne discards the charge.
	jump_was_down = jump;
	return VehiclePhysicsUpdateEvents();
}


// Torso offset from the target hip position, in seat space.  When the board's velocity changes, the torso keeps going relative to the board.
// Horizontally a spring pulls it back: braking pushes it forwards along the board, etc.
// Vertically the legs absorb a landing at a steady deceleration (the leg IK flexes the knees), then the rider stands back up.
void SnowboardPhysics::updateTorsoSpring(const Matrix4f& seat_to_world, const Vec4f& board_vel, float dt)
{
	Vec4f board_dv_ss(0,0,0,0); // Board velocity change in seat space.
	if(have_last_board_vel)
	{
		// In the air, ignore the change from gravity, so the rider holds their pose, and a landing arrives all at once.
		// This still sees the impact if the landing step is before the suspension reports ground contact.
		Vec4f dv = board_vel - last_board_vel;
		if(!grounded)
			dv -= toVec4fVec(physics_world->physics_system->GetGravity()) * dt;
		if(dv.length() > torso_max_board_vel_change)
			dv = normalise(dv) * torso_max_board_vel_change;
		for(int axis=0; axis<3; ++axis)
			board_dv_ss[axis] = dot(dv, seat_to_world.getColumn(axis));
		torso_vel_ss -= board_dv_ss; // Relative to the board, the torso moves the opposite way.
	}
	last_board_vel = board_vel;
	have_last_board_vel = true;

	const Vec4f torso_vel_before_legs = torso_vel_ss;

	for(int axis=0; axis<3; ++axis)
	{
		float& offset = torso_offset_ss[axis];
		float& vel = torso_vel_ss[axis];
		if(axis < 2)
		{
			const float omega = Maths::get2Pi<float>() * torso_horizontal_frequency;
			vel += (-omega * omega * offset - 2 * torso_horizontal_damping * omega * vel) * dt; // Semi-implicit Euler.
		}
		else if(vel < 0 && offset <= 0) // Dropping below the stance height: the legs brake the torso steadily, without pushing it back.
		{
			vel = myMin(0.f, vel + torso_absorb_decel * dt);
			if(time_since_landing < landing_hold_window) // Only hold the crouch after landing from the air.
				torso_hold_time = torso_landing_hold_time * myMin(1.f, -offset / torso_landing_hold_full_depth); // Starts counting down once the absorbing stops.
		}
		else if(torso_hold_time > 0) // Stay crouched for a moment after absorbing a landing.
		{
			vel = 0;
			torso_hold_time -= dt;
		}
		else // Stand back up (or settle down), critically damped.
		{
			const float omega = 4.74f / torso_recovery_time; // A critically damped spring settles to about 5% in 4.74 / omega.
			vel += (-omega * omega * offset - 2 * omega * vel) * dt;
		}
		offset += vel * dt;

		// Stop at the limits, e.g. a full knee bend.
		if(torso_offset_ss[axis] < torso_offset_min[axis]) { torso_offset_ss[axis] = torso_offset_min[axis]; torso_vel_ss[axis] = myMax(0.f, torso_vel_ss[axis]); }
		if(torso_offset_ss[axis] > torso_offset_max[axis]) { torso_offset_ss[axis] = torso_offset_max[axis]; torso_vel_ss[axis] = myMin(0.f, torso_vel_ss[axis]); }
	}
	if(!torso_offset_ss.isFinite() || !torso_vel_ss.isFinite())
		torso_offset_ss = torso_vel_ss = Vec4f(0,0,0,0);

	// The shoulders move with the torso.  The torso keeps its world velocity when the board's changes (its relative velocity takes the
	// opposite change above), so the shoulders' world velocity only changes by what the legs and springs apply.
	const Vec4f shoulder_dv_ss = torso_vel_ss - torso_vel_before_legs;
	arm_swing_vel[0] -= arm_swing_per_shoulder_vel_change * shoulder_dv_ss[0]; // Arms lag behind sideways and forwards motion.
	arm_swing_vel[1] -= arm_swing_per_shoulder_vel_change * shoulder_dv_ss[1];
	arm_swing_vel[2] += arm_swing_per_shoulder_vel_change * shoulder_dv_ss[2]; // Shoulders pushed up (e.g. absorbing a landing) make the arms droop.
	const float omega = Maths::get2Pi<float>() * arm_swing_frequency;
	for(int axis=0; axis<3; ++axis)
	{
		arm_swing_vel[axis] += (-omega * omega * arm_swing[axis] - 2 * arm_swing_damping * omega * arm_swing_vel[axis]) * dt;
		arm_swing[axis] += arm_swing_vel[axis] * dt;
		if(arm_swing[axis] < arm_swing_min[axis]) { arm_swing[axis] = arm_swing_min[axis]; arm_swing_vel[axis] = myMax(0.f, arm_swing_vel[axis]); }
		if(arm_swing[axis] > arm_swing_max[axis]) { arm_swing[axis] = arm_swing_max[axis]; arm_swing_vel[axis] = myMin(0.f, arm_swing_vel[axis]); }
	}
	if(!arm_swing.isFinite() || !arm_swing_vel.isFinite())
		arm_swing = arm_swing_vel = Vec4f(0,0,0,0);
}


// Press down the snow under the board.  A flat board leaves a wide, shallow track, and a board on its edge leaves a narrow, deeper one along that edge.
void SnowboardPhysics::addSnowTrack(const Matrix4f& board_to_world, const Vec4f& normal, float edge)
{
	if(!snow_track_map)
		return;

	const Vec4f board_right = board_to_world * Vec4f(1,0,0,0);
	const float edge_side = (dot(board_right, normal) < 0) ? 1.f : -1.f; // Board-space X sign of the lower edge.

	const float edge_frac = Maths::smoothStep(0.1f, 0.5f, myClamp(edge, 0.1f, 0.5f)); // 0 = board flat on the snow, 1 = just the edge in the snow.
	const float edge_half_width = myMin(0.04f, board_half_width);
	const float half_width = board_half_width + (edge_half_width - board_half_width) * edge_frac;
	const float depth = 0.03f + 0.04f * edge_frac; // metres

	// Get the ends of the axis of the capsule-shaped contact area.
	const float x = edge_side * (board_half_width - half_width);
	const float y = myMax(0.f, board_half_length - half_width);
	const Vec4f a = board_to_world * (board_bottom_centre_bs + Vec4f(x, -y, 0, 0));
	const Vec4f b = board_to_world * (board_bottom_centre_bs + Vec4f(x,  y, 0, 0));

	// Add intermediate segments between the last position and this one, so that there are no gaps when moving fast or skidding sideways.
	int num_steps = 1;
	if(have_last_track)
	{
		const float max_movement = myMax((a - last_track_a_ws).length(), (b - last_track_b_ws).length());
		if(max_movement < 0.001f)
			return; // Board is not moving, so the track is already there.
		if(max_movement < 3.f) // Don't join the track across teleports.
			num_steps = myClamp((int)std::ceil(max_movement / half_width), 1, 32);
	}

	for(int i=1; i<=num_steps; ++i)
	{
		const float t = (float)i / num_steps;
		if(num_steps == 1)
			snow_track_map->addCapsuleTrack(a, b, half_width, depth);
		else
			snow_track_map->addCapsuleTrack(last_track_a_ws + (a - last_track_a_ws) * t, last_track_b_ws + (b - last_track_b_ws) * t, half_width, depth);
	}

	last_track_a_ws = a;
	last_track_b_ws = b;
	have_last_track = true;
}


// Stops emitting spray.  Particles that are already in the air are not affected.
void SnowboardPhysics::stopCarveParticles()
{
	if(carve_emitter.nonNull() && (carve_emitter->settings.emission_frac > 0))
	{
		ParticleEmitterSettings emitter_settings = carve_emitter->settings;
		emitter_settings.emission_frac = 0;
		m_opengl_engine->getParticleRenderer().updateEmitter(*carve_emitter, emitter_settings);
	}
}


// Kick up snow or dirt from the lower (contact) edge while carving or skidding sideways.
void SnowboardPhysics::emitCarveParticles(const Matrix4f& board_to_world, const Vec4f& normal, const Vec4f& tangent_right, const Vec4f& tangent_vel, float carve_intensity)
{
	if(carve_emitter.isNull())
		return;

	if(carve_intensity <= carve_min_intensity)
	{
		stopCarveParticles();
		return;
	}

	const Vec4f board_right = board_to_world * Vec4f(1,0,0,0);
	const float edge_side = (dot(board_right, normal) < 0) ? 1.f : -1.f; // Board-space X sign of the lower edge.
	const Vec4f outwards = tangent_right * -edge_side; // Away from the contact edge, to the outside of the turn.

	ParticleEmitterSettings emitter_settings = carve_emitter->settings;
	emitter_settings.emission_frac = (carve_intensity - carve_min_intensity) / (carve_max_intensity - carve_min_intensity);

	// Emit from along the edge, mostly from the rear: from 0.9 of the way to the tail, to 0.5 of the way to the nose.
	emitter_settings.emitter_pos_ws = board_to_world * (board_bottom_centre_bs + Vec4f(edge_side * board_half_width, forward_direction * -0.2f * board_half_length, 0, 0)) + normal * 0.03f;
	emitter_settings.emit_half_axis_ws = board_to_world * Vec4f(0, 0.7f * board_half_length, 0, 0);

	// The edge ploughs material along with it, so spray leaves at about the board's velocity
	// and continues straight on as the board turns inwards, fanning forwards and outwards.
	emitter_settings.initial_vel_ws = tangent_vel * 0.95f + outwards * (carve_intensity * 0.6f) + normal * (carve_intensity * 0.25f);
	emitter_settings.vel_spread = 0.3f + carve_intensity * 0.12f;

	const bool snow = m_opengl_engine->isSnowDrawnInScene(*m_opengl_engine->getCurrentScene());
	emitter_settings.start_albedo = emitter_settings.end_albedo = snow ? Colour3f(0.85f) : Colour3f(0.62f, 0.54f, 0.44f); // Snow, or light dirt, to contrast with the ground.

	m_opengl_engine->getParticleRenderer().updateEmitter(*carve_emitter, emitter_settings);
}


// Position to play the board's sounds from: a little above the board, so that bumps in the ground don't occlude the sound.
Vec4f SnowboardPhysics::getSoundPos(const Matrix4f& board_to_world) const
{
	return board_to_world * board_bottom_centre_bs + Vec4f(0, 0, 0.3f, 0);
}


void SnowboardPhysics::addSlideAudioSource()
{
	if(!audio_engine || slide_audio_source.nonNull())
		return;

	cur_glide_level = cur_scrape_level = 0;
	try
	{
		Reference<glare::AudioSource> source = new glare::AudioSource();
		source->type = glare::AudioSource::SourceType_Streaming;
		source->pos = object->getCentroidWS();
		source->debugname = "snowboard";
		source->occlusion_ignore_body_id = body_id.GetIndexAndSequenceNumber(); // The board shouldn't occlude its own sound.
		source->volume = 0.f;
		source->mix_sources.resize(2);
		source->mix_sources[0].soundfile = audio_engine->getOrLoadSoundFile(sounds_dir + "/snowboard_glide_loop.mp3");
		source->mix_sources[1].soundfile = audio_engine->getOrLoadSoundFile(sounds_dir + "/snowboard_carve_loop.mp3");
		source->mix_sources[0].mix_factor = source->mix_sources[1].mix_factor = 0.f;
		source->sampling_rate = 44100;

		audio_engine->addSource(source);
		slide_audio_source = source;
	}
	catch(glare::Exception& e)
	{
		conPrint("Error loading snowboard sounds: " + e.what());
	}
}


void SnowboardPhysics::removeSlideAudioSource()
{
	if(slide_audio_source)
	{
		audio_engine->removeSource(slide_audio_source);
		slide_audio_source = nullptr;
	}
}


void SnowboardPhysics::updateSlideSound(const Matrix4f& board_to_world, float target_glide_level, float target_scrape_level, float speed, float dt)
{
	if(slide_audio_source.isNull())
		return;

	const float blend = 1 - std::exp(-dt / slide_sound_time_constant);
	cur_glide_level  += (target_glide_level  - cur_glide_level)  * blend;
	cur_scrape_level += (target_scrape_level - cur_scrape_level) * blend;

	// Set mix parameters.  Actual mixing is done in the audio thread.
	{
		Lock lock(audio_engine->mutex);

		// The source sampling rate matches the sound files, so source_delta is just the pitch shift factor.  Sliding faster sounds brighter.
		const float pitch_factor = 0.75f + 0.5f * myMin(1.f, speed / 25.f);
		slide_audio_source->mix_sources[0].source_delta = slide_audio_source->doppler_factor * pitch_factor;
		slide_audio_source->mix_sources[1].source_delta = slide_audio_source->doppler_factor * pitch_factor;
		slide_audio_source->mix_sources[0].mix_factor = cur_glide_level * glide_volume;
		slide_audio_source->mix_sources[1].mix_factor = cur_scrape_level * scrape_volume;
	}

	slide_audio_source->volume = 1;
	audio_engine->sourceVolumeUpdated(*slide_audio_source);

	slide_audio_source->pos = getSoundPos(board_to_world);
	audio_engine->sourcePositionUpdated(*slide_audio_source);
}


// Fades out the sliding sounds after the rider has left the board, then removes the audio source.
void SnowboardPhysics::updateExitSoundFade(PhysicsWorld& world, float dt)
{
	if(slide_audio_source.isNull())
		return;

	exit_fade_time_remaining -= dt;
	if(exit_fade_time_remaining <= 0)
	{
		removeSlideAudioSource();
		return;
	}

	const float gain = Maths::square(exit_fade_time_remaining / exit_sound_fade_time); // Squared, since a linear fade sounds like it drops off suddenly at the end.
	const Matrix4f board_to_world = getBodyTransform(world) * object->vehicle_script->getZUpToModelSpaceTransform();
	updateSlideSound(board_to_world, exit_glide_level * gain, exit_scrape_level * gain, getLinearVel(world).length(), dt);
}


// impact_speed is the speed into the ground, in m/s.
void SnowboardPhysics::playLandingSound(const Matrix4f& board_to_world, float impact_speed)
{
	if(!audio_engine || !(impact_speed >= landing_min_speed))
		return;

	const Vec4f pos = getSoundPos(board_to_world);
	if(!pos.isFinite())
		return;

	try
	{
		glare::SoundFileRef sound = audio_engine->getOrLoadSoundFile(sounds_dir + "/snowboard_land.mp3");

		glare::AudioSourceRef source = new glare::AudioSource();
		source->type = glare::AudioSource::SourceType_NonStreaming;
		source->sampling_rate = sound->sample_rate;
		source->shared_buffer = sound->buf;
		source->paused = false;
		source->looping = false;
		source->remove_on_finish = true;
		source->occlusion_ignore_body_id = body_id.GetIndexAndSequenceNumber();
		source->volume = landing_volume * myMin(1.f, impact_speed / landing_full_volume_speed);
		source->pos = pos;
		source->debugname = "snowboard landing";
		audio_engine->addSource(source);
	}
	catch(glare::Exception& e)
	{
		conPrint("Error playing snowboard landing sound: " + e.what());
	}
}


void SnowboardPhysics::updateDopplerEffect(const Vec4f& listener_linear_vel, const Vec4f& listener_pos)
{
	if(slide_audio_source)
		slide_audio_source->updateDopplerEffectFactor(getLinearVel(*physics_world), listener_linear_vel, listener_pos);
}


Matrix4f SnowboardPhysics::getBodyTransform(PhysicsWorld& world) const
{
	JPH::Float4 cols[4];
	world.physics_system->GetBodyInterface().GetWorldTransform(body_id).StoreFloat4x4(cols);
	return Matrix4f(&cols[0].x);
}


Matrix4f SnowboardPhysics::getObjectToWorldTransformNoScale(PhysicsWorld& world, bool smoothed) const
{
	return smoothed && object->physics_object ? object->physics_object->getSmoothedObToWorldNoScaleMatrix() : getBodyTransform(world);
}


Matrix4f SnowboardPhysics::getSeatToWorldTransformNoScale(PhysicsWorld& world, uint32 seat_index, bool smoothed) const
{
	assert(seat_index == 0);
	// Unlike a chair seat, this origin is on the deck. AvatarGraphics fits the legs to it.
	return getObjectToWorldTransformNoScale(world, smoothed) * Matrix4f::translationMatrix(settings->seat_settings[0].seat_position) *
		object->vehicle_script->getZUpToModelSpaceTransform() * Matrix4f::rotationAroundZAxis(Maths::pi_2<float>());
}


Vec4f SnowboardPhysics::getFirstPersonCamPos(PhysicsWorld& world, uint32 seat_index, bool smoothed) const
{
	return getSeatToWorldTransformNoScale(world, seat_index, smoothed) * Vec4f(0,0,1.55f - crouch * 0.25f,1);
}


Vec4f SnowboardPhysics::getLinearVel(PhysicsWorld& world) const
{
	return toVec4fVec(world.physics_system->GetBodyInterface().GetLinearVelocity(body_id));
}


void SnowboardPhysics::updateRiderPose(PoseConstraint& pose) const
{
	// Use the supplied (possibly smoothed) seat transform for both the avatar and
	// model-space targets, so the feet do not lag behind the rendered bindings.
	const Scripting::SeatSettings& seat = settings->seat_settings[0];
	const Matrix4f seat_to_model = Matrix4f::translationMatrix(seat.seat_position) *
		object->vehicle_script->getZUpToModelSpaceTransform() * Matrix4f::rotationAroundZAxis(Maths::pi_2<float>());
	Matrix4f model_to_seat;
	seat_to_model.getInverseForAffine3Matrix(model_to_seat);
	const Matrix4f model_to_world = pose.seat_to_world * model_to_seat;
	pose.left_foot_point_ws = isFinite(seat.left_foot_point_os[0]) ? model_to_world * seat.left_foot_point_os : Vec4f(std::numeric_limits<float>::quiet_NaN());
	pose.right_foot_point_ws = isFinite(seat.right_foot_point_os[0]) ? model_to_world * seat.right_foot_point_os : Vec4f(std::numeric_limits<float>::quiet_NaN());
	pose.snowboarding = true;
	pose.snowboard_crouch = crouch;
	pose.snowboard_steer = steering;
	pose.snowboard_lean = rider_lean;
	pose.upper_body_rot_angle = -0.08f - 0.22f * crouch;
	pose.upper_leg_rot_angle = 0.3f + 0.5f * crouch;
	pose.lower_leg_rot_angle = -2.0f * pose.upper_leg_rot_angle;
	pose.upper_leg_rot_around_thigh_bone_angle = 0;
	pose.upper_leg_apart_angle = 0.15f;
	pose.lower_leg_apart_angle = 0;
	pose.rotate_foot_out_angle = 0;
	const float arm_crouch = myMin(crouch, 1.f); // Jump charging only deepens the body and leg crouch.
	pose.arm_down_angle = 2.7f - 0.8f * arm_crouch;
	pose.arm_out_angle = 1.2f;
	pose.upper_arm_shoulder_lift_angle = 0;
	pose.lower_arm_up_angle = 0.25f + 0.3f * arm_crouch;
	pose.left_hand_hold_point_ws = pose.right_hand_hold_point_ws = Vec4f(std::numeric_limits<float>::quiet_NaN());

	// Spring-mass torso: move the hips by the torso offset (leg IK keeps the feet on the bindings), and tilt the chest with the horizontal offset.
	pose.snowboard_pelvis_delta_ss = Matrix4f::translationMatrix(torso_offset_ss);
	const Vec4f horizontal_offset(torso_offset_ss[0], torso_offset_ss[1], 0, 0);
	if(horizontal_offset.length() > 1.e-4f)
		pose.snowboard_chest_rot_ss = Quatf::fromAxisAndAngle(normalise(crossProduct(Vec4f(0,0,1,0), horizontal_offset)), torso_chest_tilt_per_metre * horizontal_offset.length());

	// Arm swing, around the shoulders in seat space.  Rotating around X moves a hanging arm towards +Y, and around Y moves it towards -X.
	// The left arm is out towards -X, so lowering it is a negative rotation around Y, and lowering the right arm is a positive one.
	for(int side=0; side<2; ++side)
	{
		const float lower_sign = (side == 0) ? -1.f : 1.f;
		const Quatf upper_arm_rot = Quatf::xAxisRot(arm_swing[1]) * Quatf::yAxisRot(-arm_swing[0] + lower_sign * arm_swing[2]);
		const Quatf forearm_rot = Quatf::xAxisRot(forearm_swing_fraction * arm_swing[1]) * Quatf::yAxisRot(forearm_swing_fraction * (-arm_swing[0] + lower_sign * arm_swing[2]));
		pose.snowboard_upper_arm_rot_ss[side] = upper_arm_rot;
		pose.snowboard_forearm_rot_ss[side] = forearm_rot;
	}
}


void SnowboardPhysics::setDebugVisEnabled(bool enabled, OpenGLEngine& opengl_engine)
{
	show_debug_vis_obs = enabled;
	m_opengl_engine = &opengl_engine;
	if(!enabled)
		removeVisualisationObs();
}


void SnowboardPhysics::updateDebugVisObjects()
{
	if(!show_debug_vis_obs)
		return;

	const Matrix4f ob_to_world = getObjectToWorldTransformNoScale(*physics_world, true);

	// Display the active hull's object-space AABB, rotated with the snowboard.
	{
		JPH::BodyLockRead lock(physics_world->physics_system->GetBodyLockInterface(), body_id);
		if(lock.Succeeded())
		{
			if(!collision_aabb_gl_ob)
			{
				collision_aabb_gl_ob = m_opengl_engine->makeCuboidEdgeAABBObject(Vec4f(0,0,0,1), Vec4f(1,1,1,1), Colour4f(1,0.5f,0,1), 0.02f);
				m_opengl_engine->addObject(collision_aabb_gl_ob);
			}
			const JPH::Shape* shape = lock.GetBody().GetShape();
			const JPH::AABox bounds = shape->GetLocalBounds();
			const JPH::Vec3 min_os = bounds.mMin + shape->GetCenterOfMass(); // Jolt local bounds are relative to the centre of mass.
			const JPH::Vec3 size = bounds.mMax - bounds.mMin;
			collision_aabb_gl_ob->ob_to_world_matrix = ob_to_world * Matrix4f::translationMatrix(toVec4fPos(min_os)) * Matrix4f::scaleMatrix(size.GetX(), size.GetY(), size.GetZ());
			m_opengl_engine->updateObjectTransformData(*collision_aabb_gl_ob);
		}
		else
			checkRemoveObAndSetRefToNull(*m_opengl_engine, collision_aabb_gl_ob);
	}

	const Scripting::SeatSettings& seat = settings->seat_settings[0];
	const Vec4f pos_os[2] = { seat.left_foot_point_os, seat.right_foot_point_os };
	for(size_t i=0; i<2; ++i)
	{
		if(isFinite(pos_os[i][0]))
		{
			const float radius = 0.04f;
			if(!foot_point_gl_obs[i])
			{
				foot_point_gl_obs[i] = m_opengl_engine->makeSphereObject(radius, Colour4f(0,1,1,1));
				m_opengl_engine->addObject(foot_point_gl_obs[i]);
			}
			const Vec4f pos_ws = ob_to_world * pos_os[i];
			foot_point_gl_obs[i]->ob_to_world_matrix = Matrix4f::translationMatrix(pos_ws) * Matrix4f::uniformScaleMatrix(radius);
			m_opengl_engine->updateObjectTransformData(*foot_point_gl_obs[i]);
		}
		else
			checkRemoveObAndSetRefToNull(*m_opengl_engine, foot_point_gl_obs[i]);
	}

}


void SnowboardPhysics::removeVisualisationObs()
{
	if(m_opengl_engine)
	{
		for(size_t i=0; i<2; ++i)
			checkRemoveObAndSetRefToNull(*m_opengl_engine, foot_point_gl_obs[i]);
		checkRemoveObAndSetRefToNull(*m_opengl_engine, collision_aabb_gl_ob);
	}
}


std::string SnowboardPhysics::getUIInfoMsg()
{
	return "W / Up: push, S / Down / B: brake, A / D: steer, C: crouch, Space: hold and release to jump";
}


#if BUILD_TESTS
#include <utils/StackAllocator.h>
#include <utils/TaskManager.h>
#include <utils/TestUtils.h>


void SnowboardPhysics::test()
{
	// Exercise real suspension contacts on two separate terrain bodies, including
	// a small height mismatch. No terrain-edge rejection is enabled for the board.
	for(int seam_axis=0; seam_axis<2; ++seam_axis)
	for(int direction=-1; direction<=1; direction+=2)
	{
		glare::TaskManager task_manager(1);
		glare::StackAllocator stack_allocator(32 * 1024 * 1024);
		PhysicsWorld world(&task_manager, &stack_allocator, /*low_memory_mode=*/false);
		// Check every ordered layer pair, including symmetry and non-collidable layers.
		const bool expected_collisions[Layers::NUM_LAYERS][Layers::NUM_LAYERS] = {
			{false, true,  false, false},
			{true,  true,  false, false},
			{false, false, false, false},
			{false, false, false, false}
		};
		for(int a=0; a<Layers::NUM_LAYERS; ++a)
			for(int b=0; b<Layers::NUM_LAYERS; ++b)
				testAssert(world.physics_system->GetDefaultLayerFilter((JPH::ObjectLayer)a).ShouldCollide((JPH::ObjectLayer)b) == expected_collisions[a][b]);
		Array2D<float> heights(8, 8);
		heights.setAllElems(0.f);
		const PhysicsShape terrain_shape = PhysicsWorld::createJoltHeightFieldShape(8, heights, 1.f);
		PhysicsObjectRef terrain[2];
		for(int i=0; i<2; ++i)
		{
			terrain[i] = new PhysicsObject(true);
			terrain[i]->shape = terrain_shape;
			terrain[i]->pos = seam_axis == 0 ? Vec4f(-7.f + i*7.f,-3.5f,i*0.005f,1) : Vec4f(-3.5f,-7.f + i*7.f,i*0.005f,1);
			terrain[i]->rot = Quatf::fromAxisAndAngle(Vec3f(1,0,0), Maths::pi_2<float>());
			terrain[i]->scale = Vec3f(1.f);
			terrain[i]->restitution = 0;
			world.addObject(terrain[i]);
			testAssert(world.physics_system->GetBodyInterface().GetObjectLayer(terrain[i]->jolt_body_id) == Layers::NON_MOVING);
		}

		WorldObjectRef object = new WorldObject();
		object->mass = 80.f;
		Reference<Scripting::SnowboardScriptSettings> settings = new Scripting::SnowboardScriptSettings();
		settings->model_to_y_forwards_rot_1 = Quatf::identity();
		settings->model_to_y_forwards_rot_2 = Quatf::identity();
		settings->seat_settings.push_back(Scripting::SeatSettings());
		object->vehicle_script = new Scripting::SnowboardScript();
		object->vehicle_script->settings = settings;
		object->physics_object = new PhysicsObject(true);
		PhysicsObject& physics_ob = *object->physics_object;
		physics_ob.shape.jolt_shape = new JPH::BoxShape(JPH::Vec3(0.15f,0.8f,0.04f), 0.01f);
		physics_ob.motion_type = PhysicsObject::MotionType_dynamic;
		physics_ob.mass = object->mass;
		physics_ob.restitution = 0;
		physics_ob.scale = Vec3f(1.f);
		const Vec4f travel_dir = seam_axis == 0 ? Vec4f((float)direction,0,0,0) : Vec4f(0,(float)direction,0,0);
		physics_ob.pos = Vec4f(0,0,0.1f,1) - travel_dir * 2.f;
		physics_ob.rot = Quatf::fromAxisAndAngle(Vec3f(0,0,1), std::atan2(-travel_dir[0], travel_dir[1]));
		world.addObject(object->physics_object);
		JPH::BodyInterface& bodies = world.physics_system->GetBodyInterface();
		const JPH::RefConst<JPH::Shape> old_shape = bodies.GetShape(physics_ob.jolt_body_id);
		const float old_friction = bodies.GetFriction(physics_ob.jolt_body_id);
		{
			SnowboardPhysics controller(object.ptr(), settings, world, /*opengl_engine=*/nullptr, /*snow_track_map=*/nullptr, /*audio_engine=*/nullptr, /*base_dir_path=*/"");
			controller.userEnteredVehicle(0);
			testAssert(bodies.GetObjectLayer(physics_ob.jolt_body_id) == Layers::MOVING);
			testAssert(bodies.GetShape(physics_ob.jolt_body_id).GetPtr() == controller.raised_riding_shape.GetPtr());
			PlayerPhysicsInput input;
			const float dt = 1.f / 120.f;
			for(int i=0; i<120; ++i)
			{
				controller.update(world, input, dt);
				world.think(dt);
			}
			bodies.SetLinearVelocity(physics_ob.jolt_body_id, toJoltVec3(travel_dir * 3.f));
			for(int i=0; i<240; ++i)
			{
				controller.update(world, input, dt);
				world.think(dt);
				testAssert(controller.getBodyTransform(world).getColumn(3)[2] > 0.045f); // Underside stays clear of the terrain.

				// The spring-mass torso stays within its limits.
				for(int axis=0; axis<3; ++axis)
					testAssert(controller.torso_offset_ss[axis] >= torso_offset_min[axis] && controller.torso_offset_ss[axis] <= torso_offset_max[axis]);
			}
			testAssert(dot(controller.getBodyTransform(world).getColumn(3), travel_dir) > 1.f);
			testAssert(dot(controller.getLinearVel(world), travel_dir) > 1.5f);

			input.S_down = true;
			for(int i=0; i<120; ++i)
			{
				controller.update(world, input, dt);
				world.think(dt);
			}
			testAssert(controller.getLinearVel(world).length() < 0.2f);

			controller.userExitedVehicle(0);
			testAssert(!controller.suspension_enabled);
			testAssert(bodies.GetShape(physics_ob.jolt_body_id).GetPtr() == old_shape.GetPtr());
			testAssert(bodies.GetFriction(physics_ob.jolt_body_id) == old_friction);
			testAssert(bodies.GetObjectLayer(physics_ob.jolt_body_id) == Layers::MOVING);
			input.clear();
			bodies.SetLinearVelocity(physics_ob.jolt_body_id, toJoltVec3(travel_dir * 2.f));
			for(int i=0; i<120; ++i)
			{
				controller.update(world, input, dt);
				world.think(dt);
			}
			testAssert(controller.getLinearVel(world).length() < 0.1f);
			const Vec4f parked_pos = controller.getBodyTransform(world).getColumn(3);
			for(int i=0; i<120; ++i)
			{
				controller.update(world, input, dt);
				world.think(dt);
			}
			testAssert((controller.getBodyTransform(world).getColumn(3) - parked_pos).length() < 0.02f);
			controller.userEnteredVehicle(0);
			testAssert(controller.suspension_enabled);
			input.clear();
			for(int i=0; i<120; ++i)
			{
				controller.update(world, input, dt);
				world.think(dt);
			}
			// A tap gives a small jump, on release.
			input.space_down = true;
			controller.update(world, input, dt);
			world.think(dt);
			testAssert(controller.getLinearVel(world)[2] < 0.5f); // No jump while held.
			input.space_down = false;
			controller.update(world, input, dt);
			const float tap_jump_vz = controller.getLinearVel(world)[2];
			testAssert(tap_jump_vz > 1.f && tap_jump_vz < 2.5f);
			world.think(dt);
			for(int i=0; i<180; ++i) // Land and settle.
			{
				controller.update(world, input, dt);
				world.think(dt);
			}
			// Holding past the full-charge time gives the full jump_speed on release.
			input.space_down = true;
			for(int i=0; i<90; ++i)
			{
				controller.update(world, input, dt);
				world.think(dt);
				testAssert(controller.getLinearVel(world)[2] < 0.5f);
			}
			testAssert(controller.crouch > 1.2f); // Deeper than the full riding crouch.
			input.space_down = false;
			controller.update(world, input, dt);
			testAssert(controller.getLinearVel(world)[2] > 3.f);
			world.think(dt);
			input.W_down = true;
			const float forward_speed = dot(controller.getLinearVel(world), travel_dir);
			for(int i=0; i<12; ++i)
			{
				controller.update(world, input, dt);
				world.think(dt);
			}
			testAssert(dot(controller.getLinearVel(world), travel_dir) < forward_speed + 0.05f); // No airborne push.
			testAssert(controller.getLinearVel(world)[2] < 4.1f); // One impulse per release.

			// An inverted landing must use the hull, then return to suspension when righted.
			input.clear();
			bodies.SetPositionAndRotation(physics_ob.jolt_body_id, JPH::RVec3(0,0,1),
				JPH::Quat::sRotation(JPH::Vec3::sAxisX(), Maths::pi<float>()), JPH::EActivation::Activate);
			bodies.SetLinearAndAngularVelocity(physics_ob.jolt_body_id, JPH::Vec3::sZero(), JPH::Vec3::sZero());
			for(int i=0; i<240; ++i)
			{
				controller.update(world, input, dt);
				testAssert(bodies.GetObjectLayer(physics_ob.jolt_body_id) == Layers::MOVING);
				world.think(dt);
				testAssert(controller.getBodyTransform(world).getColumn(3)[2] > 0.f);
			}
			bodies.SetPositionAndRotation(physics_ob.jolt_body_id, JPH::RVec3(0,0,0.1f),
				JPH::Quat::sIdentity(), JPH::EActivation::Activate);
			controller.update(world, input, dt);
			testAssert(bodies.GetObjectLayer(physics_ob.jolt_body_id) == Layers::MOVING);
			testAssert(bodies.GetShape(physics_ob.jolt_body_id).GetPtr() == controller.raised_riding_shape.GetPtr());

			// Both turn directions should bank onto the inside edge, rather than stay flat.
			for(int turn=-1; turn<=1; turn+=2)
			{
				input.clear();
				bodies.SetPositionAndRotation(physics_ob.jolt_body_id, JPH::RVec3(0,0,0.1f),
					JPH::Quat::sIdentity(), JPH::EActivation::Activate);
				bodies.SetLinearAndAngularVelocity(physics_ob.jolt_body_id, JPH::Vec3::sZero(), JPH::Vec3::sZero());
				for(int i=0; i<120; ++i)
				{
					controller.update(world, input, dt);
					world.think(dt);
				}
				bodies.SetLinearVelocity(physics_ob.jolt_body_id, JPH::Vec3(0,4,0));
				input.axis_left_x = (float)turn;
				for(int i=0; i<90; ++i)
				{
					controller.update(world, input, dt);
					world.think(dt);
				}
				const Matrix4f transform = controller.getBodyTransform(world);
				const Vec4f turn_right = normalise(crossProduct(transform.getColumn(1), Vec4f(0,0,1,0)));
				testAssert(dot(transform.getColumn(2), turn_right) * turn > 0.1f);
				testAssert(transform.getColumn(3)[2] > 0.f);
			}
		}
		testAssert(bodies.GetShape(physics_ob.jolt_body_id).GetPtr() == old_shape.GetPtr());
		testAssert(bodies.GetFriction(physics_ob.jolt_body_id) == old_friction);
		testAssert(bodies.GetObjectLayer(physics_ob.jolt_body_id) == Layers::MOVING);
		world.removeObject(object->physics_object);
		for(int i=0; i<2; ++i)
			world.removeObject(terrain[i]);
	}
}
#endif

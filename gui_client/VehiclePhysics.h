/*=====================================================================
VehiclePhysics.h
----------------
Copyright Glare Technologies Limited 2023 -
=====================================================================*/
#pragma once


#include "PlayerPhysicsInput.h"
#include "PhysicsObject.h"
#include "Scripting.h"
#include "../maths/Vec4f.h"
#include "../maths/vec3.h"


class CameraController;
class PhysicsWorld;
struct PoseConstraint;


struct VehiclePhysicsUpdateEvents
{
};


/*=====================================================================
VehiclePhysics
--------------
A physics controller for vehicles
=====================================================================*/
class VehiclePhysics : public RefCounted
{
public:
	GLARE_ALIGNED_16_NEW_DELETE

	VehiclePhysics() : last_physics_input_bitflags(0) {}
	virtual ~VehiclePhysics() {}

	virtual WorldObject* getControlledObject() = 0;

	virtual void vehicleSummoned() {} // Set engine revs to zero etc.
	
	virtual void startRightingVehicle() = 0;

	virtual void userEnteredVehicle(int seat_index) = 0;

	virtual void userExitedVehicle(int old_seat_index) = 0;

	virtual VehiclePhysicsUpdateEvents update(PhysicsWorld& physics_world, const PlayerPhysicsInput& physics_input, float dtime) = 0;

	virtual Vec4f getFirstPersonCamPos(PhysicsWorld& physics_world, uint32 seat_index, bool use_smoothed_network_transform) const = 0;

	virtual Vec4f getThirdPersonCamTargetTranslation() const = 0; // A vector to translate from getFirstPersonCamPos() to where the third person camera should look at.

	virtual float getThirdPersonCamTraceSelfAvoidanceDist() const = 0; // How far to ignore hits for when tracing backwards.

	// The object-to-world transform for the Jolt physics object for the vehicle.
	// Note that this does not have any scaling, as any scaling is baked into the object shape when creating it as a scaled shape.
	virtual Matrix4f getBodyTransform(PhysicsWorld& physics_world) const = 0;

	// Return a transformation from seat space to world space.  The transformation should just rotate and translate, but not scale.
	// Sitting position is (0,0,0) in seat space, forwards is (0,1,0), right is (1,0,0), up is (0,0,1).
	virtual Matrix4f getSeatToWorldTransformNoScale(PhysicsWorld& physics_world, uint32 seat_index, bool use_smoothed_network_transform) const = 0;

	virtual Matrix4f getObjectToWorldTransformNoScale(PhysicsWorld& physics_world, bool use_smoothed_network_transform) const = 0;

	virtual Vec4f getLinearVel(PhysicsWorld& physics_world) const = 0;

	virtual JPH::BodyID getBodyID() const = 0; // ID of vehicle physics object.

	virtual const Scripting::VehicleScriptedSettings& getSettings() const = 0;

	// Optional dynamic rider pose, applied after the common seat settings for local and remote avatars.
	virtual void updateRiderPose(PoseConstraint& pose) const {}

	virtual void setDebugVisEnabled(bool enabled, OpenGLEngine& opengl_engine) {}
	virtual void updateDebugVisObjects() {}

	virtual void updateDopplerEffect(const Vec4f& listener_linear_vel, const Vec4f& listener_pos) {}

	// Wind sound for people in the vehicle: silent below the min speed, and at full volume from the max speed up.  In m/s.
	static constexpr float DEFAULT_WIND_SOUND_MIN_SPEED = 20.f;
	static constexpr float DEFAULT_WIND_SOUND_MAX_SPEED = 86.7f;
	virtual float getWindSoundMinSpeed() const { return DEFAULT_WIND_SOUND_MIN_SPEED; }
	virtual float getWindSoundMaxSpeed() const { return DEFAULT_WIND_SOUND_MAX_SPEED; }

	virtual std::string getUIInfoMsg() { return std::string(); }

	uint32 last_physics_input_bitflags;
protected:
};

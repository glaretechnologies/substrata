/*=====================================================================
LuaStringAtoms.h
----------------
Copyright Glare Technologies Limited 2026 -
=====================================================================*/
#pragma once


// String atoms.  Used for fast selection of table fields without having to do string comparisons.
// Luau assigns each string an atom when the string is created, using the useratom callback set in SubstrataLuaVM::SubstrataLuaVM(),
// which looks the string up in the string_atoms table in SubstrataLuaVM.cpp.  Strings that aren't in the table get atom -1.
// Use LuaUtils::getStringAndAtom() or lua_tostringatom() to get a string's atom, then switch on it.
// Each enum value needs a matching entry in string_atoms.
enum StringAtomEnum
{
	// Common
	Atom_uid,
	Atom_idx,

	// WorldObject
	Atom_model_url,
	Atom_pos,
	Atom_axis,
	Atom_angle,
	Atom_scale,
	Atom_collidable,
	Atom_dynamic,
	Atom_sensor,
	Atom_content,
	Atom_target_url,
	Atom_video_autoplay,
	Atom_video_loop,
	Atom_video_muted,
	Atom_mass,
	Atom_friction,
	Atom_restitution,
	Atom_centre_of_mass_offset_os,
	Atom_audio_source_url,
	Atom_audio_volume,
	Atom_getNumMaterials,
	Atom_getMaterial,
	Atom_script,
	Atom_audio_loop,
	Atom_materials,
	Atom_playAudio, // resets cur read index to start of audio, starts playing the audio (unpauses if paused)
	Atom_isPlayingAudio,
	Atom_stopAudio,
	Atom_pauseAudio,
	Atom_resumeAudio,
	Atom_getAudioPlaybackTime,
	Atom_playSound, // Play a sound identified by a resource URL
	Atom_startPlayingAnimation,
	Atom_getAnimationIndex,
	Atom_moveTo,
	Atom_rotateTo,
	Atom_particle_params,

	// Object, Avatar
	Atom_linear_velocity,

	// WorldMaterial
	Atom_colour,
	Atom_colour_texture_url,
	Atom_emission_rgb,
	Atom_emission_texture_url,
	Atom_normal_map_url,
	Atom_roughness_val,
	Atom_roughness_texture_url,
	Atom_metallic_fraction_val,
	Atom_opacity_val,
	Atom_tex_matrix,
	Atom_emission_lum_flux_or_lum,
	Atom_hologram,
	Atom_double_sided,

	// Avatar
	Atom_name,
	Atom_vehicle_inside,

	// Events
	Atom_onUserUsedObject,
	Atom_onUserTouchedObject,
	Atom_onUserMovedNearToObject,
	Atom_onUserMovedAwayFromObject,
	Atom_onUserEnteredParcel,
	Atom_onUserExitedParcel,
	Atom_onUserEnteredVehicle,
	Atom_onUserExitedVehicle,
	Atom_onChatMessage,

	// Particle parameter tables and emitter handles (see LuaParticleFunctions.cpp).  'pos' uses Atom_pos.
	Atom_object,
	Atom_offset,
	Atom_destroy,
	Atom_num_particles,
	Atom_emit_radius,
	Atom_velocity,
	Atom_velocity_spread,
	Atom_buoyancy,
	Atom_drag,
	Atom_min_life,
	Atom_max_life,
	Atom_start_radius,
	Atom_end_radius,
	Atom_start_albedo,
	Atom_end_albedo,
	Atom_start_alpha,
	Atom_end_alpha,
	Atom_start_emission_colour,
	Atom_end_emission_colour,
	Atom_start_luminance,
	Atom_end_luminance,
	Atom_texture_url,
};

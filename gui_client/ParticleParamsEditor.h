/*=====================================================================
ParticleParamsEditor.h
----------------------
Copyright Glare Technologies Limited 2026 -
=====================================================================*/
#pragma once


#include "ui_ParticleParamsEditor.h"
#include <maths/vec3.h>
struct ParticleParams;
class QPushButton;


/*=====================================================================
ParticleParamsEditor
--------------------
Controls for editing a ParticleParams.
Shown in the object editor for particle emitter objects (see ObjectEditor), and in WorldSettingsWidget for precipitation.
=====================================================================*/
class ParticleParamsEditor : public QWidget, public Ui::ParticleParamsEditor
{
	Q_OBJECT
public:
	ParticleParamsEditor(QWidget* parent = nullptr);
	~ParticleParamsEditor();

	void setFromParams(const ParticleParams& params);
	void toParams(ParticleParams& params_out);

	void setMaxNumParticles(int max_num_particles); // Sets the maximum of the num particles spin box.  ParticleParams::MAX_NUM_PARTICLES by default.

	void setControlsEditable(bool editable);

signals:;
	void paramsChanged();

private slots:
	void on_startAlbedoPushButton_clicked(bool checked);
	void on_endAlbedoPushButton_clicked(bool checked);
	void on_startEmissionColourPushButton_clicked(bool checked);
	void on_endEmissionColourPushButton_clicked(bool checked);

private:
	void updateColourButtons();
	void pickColour(Vec3f& col); // Shows a colour dialog.  If the user picks a colour, sets col and emits paramsChanged().

	bool editable;

	// Non-linear sRGB colours in [0, 1], shown on the colour buttons.
	Vec3f start_albedo, end_albedo;
	Vec3f start_emission_colour, end_emission_colour;
};

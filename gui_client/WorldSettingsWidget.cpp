/*=====================================================================
WorldSettingsWidget.cpp
-----------------------
Copyright Glare Technologies Limited 2023 -
=====================================================================*/
#include "WorldSettingsWidget.h"


#include "MainWindow.h"
#include "ClientThread.h"
#include "../qt/SignalBlocker.h"
#include "../shared/ResourceManager.h"
#include "../shared/Protocol.h"
#include "../shared/MessageUtils.h"
#include <qt/QtUtils.h>
#include <FileUtils.h>
#include <FileChecksum.h>
#include <QtCore/QSettings>
#include <QtWidgets/QMessageBox>


WorldSettingsWidget::WorldSettingsWidget(QWidget* parent)
:	QWidget(parent),
	main_window(NULL)
{
	setupUi(this);

	connect(this->newTerrainSectionPushButton, SIGNAL(clicked()), this, SLOT(newTerrainSectionPushButtonClicked()));

	connect(this->applyPushButton, SIGNAL(clicked()), this, SLOT(applySettingsSlot()));

	this->waterZDoubleSpinBox->setMinimum(-std::numeric_limits<double>::infinity());
	this->waterZDoubleSpinBox->setMaximum( std::numeric_limits<double>::infinity());

	this->defaultTerrainZDoubleSpinBox->setMinimum(-std::numeric_limits<double>::infinity());
	this->defaultTerrainZDoubleSpinBox->setMaximum( std::numeric_limits<double>::infinity());

	this->precipitationParticleParamsEditor->setMaxNumParticles(WorldSettings::MAX_NUM_PRECIPITATION_PARTICLES);


	connect(this->waterTurbidityRealControl,	SIGNAL(valueChanged(double)),		this, SLOT(settingsChangedSlot()));
	connect(this->sunThetaSettingRealControl,	SIGNAL(valueChanged(double)),		this, SLOT(settingsChangedSlot()));
	connect(this->sunPhiSettingRealControl,		SIGNAL(valueChanged(double)),		this, SLOT(settingsChangedSlot()));
	connect(this->layer0ASpinBox,				SIGNAL(valueChanged(double)),		this, SLOT(settingsChangedSlot()));
	connect(this->layer0HeightScaleSpinBox,		SIGNAL(valueChanged(double)),		this, SLOT(settingsChangedSlot()));
	connect(this->layer1ASpinBox,				SIGNAL(valueChanged(double)),		this, SLOT(settingsChangedSlot()));
	connect(this->layer1HeightScaleSpinBox,		SIGNAL(valueChanged(double)),		this, SLOT(settingsChangedSlot()));
	connect(this->spawnPointCheckBox,			SIGNAL(toggled(bool)),				this, SLOT(settingsChangedSlot()));
	connect(this->spawnXDoubleSpinBox,			SIGNAL(valueChanged(double)),		this, SLOT(settingsChangedSlot()));
	connect(this->spawnYDoubleSpinBox,			SIGNAL(valueChanged(double)),		this, SLOT(settingsChangedSlot()));
	connect(this->spawnZDoubleSpinBox,			SIGNAL(valueChanged(double)),		this, SLOT(settingsChangedSlot()));
	connect(this->snowCoverCheckBox,			SIGNAL(toggled(bool)),				this, SLOT(settingsChangedSlot()));
	connect(this->precipitationEnabledCheckBox,			SIGNAL(toggled(bool)),		this, SLOT(settingsChangedSlot()));
	connect(this->precipitationParticleParamsEditor,	SIGNAL(paramsChanged()),	this, SLOT(settingsChangedSlot()));

	connect(this->terrainMaskPaintingCheckBox,				SIGNAL(toggled(bool)),				this, SLOT(terrainMaskPaintSettingsChangedSlot()));
	connect(this->terrainMaskPaintMapComboBox,				SIGNAL(currentIndexChanged(int)),	this, SLOT(terrainMaskPaintSettingsChangedSlot()));
	connect(this->terrainMaskBrushShapeComboBox,			SIGNAL(currentIndexChanged(int)),	this, SLOT(terrainMaskPaintSettingsChangedSlot()));
	connect(this->terrainMaskBrushRadiusDoubleSpinBox,		SIGNAL(valueChanged(double)),		this, SLOT(terrainMaskPaintSettingsChangedSlot()));
	connect(this->terrainMaskBrushStrengthDoubleSpinBox,	SIGNAL(valueChanged(double)),		this, SLOT(terrainMaskPaintSettingsChangedSlot()));
	connect(this->undoTerrainMaskStrokePushButton,			SIGNAL(clicked()),					this, SLOT(undoTerrainMaskStrokeSlot()));
	connect(this->publishTerrainMaskEditsPushButton,		SIGNAL(clicked()),					this, SLOT(publishTerrainMaskEditsSlot()));
}


WorldSettingsWidget::~WorldSettingsWidget()
{}


void WorldSettingsWidget::init(MainWindow* main_window_)
{
	main_window = main_window_;

	updateControlsEditable();

	terrainMaskPaintSettingsChangedSlot(); // Set the initial brush settings in GUIClient from the UI.
}


void WorldSettingsWidget::setFromWorldSettings(const WorldSettings& world_settings)
{
	QSignalBlocker blocker(this);

	QtUtils::ClearLayout(terrainSectionScrollAreaWidgetContents->layout(), /*delete widgets=*/true);

	for(size_t i=0; i<world_settings.terrain_spec.section_specs.size(); ++i)
	{
		const TerrainSpecSection& section_spec = world_settings.terrain_spec.section_specs[i];

		TerrainSpecSectionWidget* new_section_widget = new TerrainSpecSectionWidget(this);
		new_section_widget->xSpinBox->setValue(section_spec.x);
		new_section_widget->ySpinBox->setValue(section_spec.y);
		new_section_widget->heightmapURLFileSelectWidget->setFilename(QtUtils::toQString(section_spec.heightmap_URL));
		new_section_widget->maskMapURLFileSelectWidget->setFilename(QtUtils::toQString(section_spec.mask_map_URL));
		new_section_widget->treeMaskMapURLFileSelectWidget->setFilename(QtUtils::toQString(section_spec.tree_mask_map_URL));

		const bool editable = main_window->connectedToUsersWorldOrGodUser();
		new_section_widget->updateControlsEditable(editable);

		terrainSectionScrollAreaWidgetContents->layout()->addWidget(new_section_widget);
		connect(new_section_widget, SIGNAL(removeButtonClickedSignal()), this, SLOT(removeTerrainSectionButtonClickedSlot()));
	}

	detailColMapURLs0FileSelectWidget->setFilename(QtUtils::toQString(world_settings.terrain_spec.detail_col_map_URLs[0]));
	detailColMapURLs1FileSelectWidget->setFilename(QtUtils::toQString(world_settings.terrain_spec.detail_col_map_URLs[1]));
	detailColMapURLs2FileSelectWidget->setFilename(QtUtils::toQString(world_settings.terrain_spec.detail_col_map_URLs[2]));
	detailColMapURLs3FileSelectWidget->setFilename(QtUtils::toQString(world_settings.terrain_spec.detail_col_map_URLs[3]));

	detailHeightMapURLs0FileSelectWidget->setFilename(QtUtils::toQString(world_settings.terrain_spec.detail_height_map_URLs[0]));
	detailNormalMapURLs3FileSelectWidget->setFilename(QtUtils::toQString(world_settings.terrain_spec.detail_normal_map_URLs[3]));

	terrainSectionWidthDoubleSpinBox->setValue(world_settings.terrain_spec.terrain_section_width_m);
	terrainHeightScaleDoubleSpinBox->setValue(world_settings.terrain_spec.terrain_height_scale);
	defaultTerrainZDoubleSpinBox->setValue(world_settings.terrain_spec.default_terrain_z);
	waterZDoubleSpinBox->setValue(world_settings.terrain_spec.water_z);
	waterCheckBox->setChecked(BitUtils::isBitSet(world_settings.terrain_spec.flags, TerrainSpec::WATER_ENABLED_FLAG));
	SignalBlocker::setValue(this->waterTurbidityRealControl, world_settings.water_turbidity);

	SignalBlocker::setValue(this->sunThetaSettingRealControl, ::radToDegree(world_settings.sun_theta));
	SignalBlocker::setValue(this->sunPhiSettingRealControl,   ::radToDegree(world_settings.sun_phi));

	SignalBlocker::setValue(layer0ASpinBox,           world_settings.fog_settings.layer_0_A);
	SignalBlocker::setValue(layer0HeightScaleSpinBox, world_settings.fog_settings.layer_0_scale_height);
	SignalBlocker::setValue(layer1ASpinBox,           world_settings.fog_settings.layer_1_A);
	SignalBlocker::setValue(layer1HeightScaleSpinBox, world_settings.fog_settings.layer_1_scale_height);

	SignalBlocker::setChecked(spawnPointCheckBox, BitUtils::isBitSet(world_settings.flags, WorldSettings::USE_SPAWN_POINT_FLAG));
	SignalBlocker::setValue(spawnXDoubleSpinBox, world_settings.spawn_point.x);
	SignalBlocker::setValue(spawnYDoubleSpinBox, world_settings.spawn_point.y);
	SignalBlocker::setValue(spawnZDoubleSpinBox, world_settings.spawn_point.z);

	spawnXDoubleSpinBox->setEnabled(BitUtils::isBitSet(world_settings.flags, WorldSettings::USE_SPAWN_POINT_FLAG));
	spawnYDoubleSpinBox->setEnabled(BitUtils::isBitSet(world_settings.flags, WorldSettings::USE_SPAWN_POINT_FLAG));
	spawnZDoubleSpinBox->setEnabled(BitUtils::isBitSet(world_settings.flags, WorldSettings::USE_SPAWN_POINT_FLAG));

	SignalBlocker::setChecked(snowCoverCheckBox, BitUtils::isBitSet(world_settings.flags, WorldSettings::SNOW_COVER_FLAG));

	SignalBlocker::setChecked(precipitationEnabledCheckBox, BitUtils::isBitSet(world_settings.flags, WorldSettings::PRECIPITATION_ENABLED_FLAG));
	{
		QSignalBlocker params_editor_blocker(precipitationParticleParamsEditor);
		precipitationParticleParamsEditor->setFromParams(world_settings.precipitation_particle_params);
	}
}


URLString WorldSettingsWidget::getURLForFileSelectWidget(FileSelectWidget* widget)
{
	std::string current_URL_or_path = QtUtils::toStdString(widget->filename());

	// Copy all dependencies into resource directory if they are not there already.
	if(FileUtils::fileExists(current_URL_or_path)) // If this was a local path:
	{
		const std::string local_path = current_URL_or_path;
		const URLString URL = ResourceManager::URLForPathAndHash(local_path, FileChecksum::fileChecksum(local_path));

		// Copy model to local resources dir.
		main_window->gui_client.resource_manager->copyLocalFileToResourceDir(local_path, URL);

		return URL;
	}
	else
	{
		return toURLString(current_URL_or_path);
	}
}


void WorldSettingsWidget::toWorldSettings(WorldSettings& world_settings_out)
{
	world_settings_out.terrain_spec.section_specs.resize(0);
	for(int i=0; i<terrainSectionScrollAreaWidgetContents->layout()->count(); ++i)
	{
		QWidget* widget = terrainSectionScrollAreaWidgetContents->layout()->itemAt(i)->widget();
		TerrainSpecSectionWidget* section_widget = dynamic_cast<TerrainSpecSectionWidget*>(widget);
		if(section_widget)
		{
			TerrainSpecSection section;
			section.x = section_widget->xSpinBox->value();
			section.y = section_widget->ySpinBox->value();
			section.heightmap_URL = getURLForFileSelectWidget(section_widget->heightmapURLFileSelectWidget);
			section.mask_map_URL = getURLForFileSelectWidget(section_widget->maskMapURLFileSelectWidget);
			section.tree_mask_map_URL = getURLForFileSelectWidget(section_widget->treeMaskMapURLFileSelectWidget);

			world_settings_out.terrain_spec.section_specs.push_back(section);
		}
	}

	world_settings_out.terrain_spec.detail_col_map_URLs[0] = getURLForFileSelectWidget(detailColMapURLs0FileSelectWidget);
	world_settings_out.terrain_spec.detail_col_map_URLs[1] = getURLForFileSelectWidget(detailColMapURLs1FileSelectWidget);
	world_settings_out.terrain_spec.detail_col_map_URLs[2] = getURLForFileSelectWidget(detailColMapURLs2FileSelectWidget);
	world_settings_out.terrain_spec.detail_col_map_URLs[3] = getURLForFileSelectWidget(detailColMapURLs3FileSelectWidget);

	world_settings_out.terrain_spec.detail_height_map_URLs[0] = getURLForFileSelectWidget(detailHeightMapURLs0FileSelectWidget);
	world_settings_out.terrain_spec.detail_normal_map_URLs[3] = getURLForFileSelectWidget(detailNormalMapURLs3FileSelectWidget);

	world_settings_out.terrain_spec.terrain_section_width_m = (float)terrainSectionWidthDoubleSpinBox->value();
	world_settings_out.terrain_spec.terrain_height_scale = (float)terrainHeightScaleDoubleSpinBox->value();
	world_settings_out.terrain_spec.default_terrain_z = (float)defaultTerrainZDoubleSpinBox->value();
	world_settings_out.terrain_spec.water_z = (float)waterZDoubleSpinBox->value();
	world_settings_out.terrain_spec.flags = (waterCheckBox->isChecked() ? TerrainSpec::WATER_ENABLED_FLAG : 0);
	world_settings_out.water_turbidity = (float)this->waterTurbidityRealControl->value();

	world_settings_out.sun_theta = ::degreeToRad(this->sunThetaSettingRealControl->value());
	world_settings_out.sun_phi   = ::degreeToRad(this->sunPhiSettingRealControl  ->value());

	world_settings_out.fog_settings.layer_0_A            = layer0ASpinBox->value();
	world_settings_out.fog_settings.layer_0_scale_height = layer0HeightScaleSpinBox->value();
	world_settings_out.fog_settings.layer_1_A            = layer1ASpinBox->value();
	world_settings_out.fog_settings.layer_1_scale_height = layer1HeightScaleSpinBox->value();

	world_settings_out.flags = 0;
	if(spawnPointCheckBox->isChecked())
		BitUtils::setBit(world_settings_out.flags, WorldSettings::USE_SPAWN_POINT_FLAG);
	world_settings_out.spawn_point.x = spawnXDoubleSpinBox->value();
	world_settings_out.spawn_point.y = spawnYDoubleSpinBox->value();
	world_settings_out.spawn_point.z = spawnZDoubleSpinBox->value();

	if(snowCoverCheckBox->isChecked())
		BitUtils::setBit(world_settings_out.flags, WorldSettings::SNOW_COVER_FLAG);

	if(precipitationEnabledCheckBox->isChecked())
		BitUtils::setBit(world_settings_out.flags, WorldSettings::PRECIPITATION_ENABLED_FLAG);
	precipitationParticleParamsEditor->toParams(world_settings_out.precipitation_particle_params);
	world_settings_out.precipitation_particle_params.texture_url = getURLForFileSelectWidget(precipitationParticleParamsEditor->textureFileSelectWidget); // Copies a local file into the resource dir, and converts the path to a URL.
}


void WorldSettingsWidget::updateControlsEditable()
{
	const bool editable = main_window && main_window->connectedToUsersWorldOrGodUser();

	for(int i=0; i<terrainSectionScrollAreaWidgetContents->layout()->count(); ++i)
	{
		QWidget* widget = terrainSectionScrollAreaWidgetContents->layout()->itemAt(i)->widget();
		TerrainSpecSectionWidget* section_widget = dynamic_cast<TerrainSpecSectionWidget*>(widget);
		if(section_widget)
			section_widget->updateControlsEditable(editable);
	}

	newTerrainSectionPushButton->setEnabled(editable);

	detailColMapURLs0FileSelectWidget->setReadOnly(!editable);
	detailColMapURLs1FileSelectWidget->setReadOnly(!editable);
	detailColMapURLs2FileSelectWidget->setReadOnly(!editable);
	detailColMapURLs3FileSelectWidget->setReadOnly(!editable);
	
	detailHeightMapURLs0FileSelectWidget->setReadOnly(!editable);
	detailNormalMapURLs3FileSelectWidget->setReadOnly(!editable);

	terrainSectionWidthDoubleSpinBox->setReadOnly(!editable);
	terrainHeightScaleDoubleSpinBox->setReadOnly(!editable);
	defaultTerrainZDoubleSpinBox->setReadOnly(!editable);
	waterZDoubleSpinBox->setReadOnly(!editable);
	waterCheckBox->setEnabled(editable);
	waterTurbidityRealControl->setEnabled(editable);

	sunThetaSettingRealControl->setEnabled(editable);
	sunPhiSettingRealControl  ->setEnabled(editable);

	layer0ASpinBox->setReadOnly(!editable);
	layer0HeightScaleSpinBox->setReadOnly(!editable);
	layer1ASpinBox->setReadOnly(!editable);
	layer1HeightScaleSpinBox->setReadOnly(!editable);

	spawnPointCheckBox->setEnabled(editable);
	spawnXDoubleSpinBox->setReadOnly(!editable);
	spawnYDoubleSpinBox->setReadOnly(!editable);
	spawnZDoubleSpinBox->setReadOnly(!editable);

	snowCoverCheckBox->setEnabled(editable);
	precipitationEnabledCheckBox->setEnabled(editable);
	precipitationParticleParamsEditor->setControlsEditable(editable);

	applyPushButton->setEnabled(editable);

	if(!editable)
		terrainMaskPaintingCheckBox->setChecked(false);
	terrainMaskPaintingCheckBox->setEnabled(editable);
	undoTerrainMaskStrokePushButton->setEnabled(editable);
	publishTerrainMaskEditsPushButton->setEnabled(editable);
}


void WorldSettingsWidget::newTerrainSectionPushButtonClicked()
{
	TerrainSpecSectionWidget* new_section_widget = new TerrainSpecSectionWidget(this);

	terrainSectionScrollAreaWidgetContents->layout()->addWidget(new_section_widget);

	connect(new_section_widget, SIGNAL(removeButtonClickedSignal()), this, SLOT(removeTerrainSectionButtonClickedSlot()));
}


void WorldSettingsWidget::removeTerrainSectionButtonClickedSlot()
{
	QObject* sender_ob = QObject::sender();

	terrainSectionScrollAreaWidgetContents->layout()->removeWidget((QWidget*)sender_ob);

	sender_ob->deleteLater();
}


void WorldSettingsWidget::applySettingsSlot()
{
	settingsChangedSlot();
}


void WorldSettingsWidget::settingsChangedSlot()
{
	try
	{
		spawnXDoubleSpinBox->setEnabled(spawnPointCheckBox->isChecked());
		spawnYDoubleSpinBox->setEnabled(spawnPointCheckBox->isChecked());
		spawnZDoubleSpinBox->setEnabled(spawnPointCheckBox->isChecked());

		emit settingsChangedSignal();
	}
	catch(glare::Exception& e)
	{
		QMessageBox msgBox;
		msgBox.setWindowTitle("Error");
		msgBox.setText(QtUtils::toQString(e.what()));
		msgBox.exec();
	}
}


void WorldSettingsWidget::terrainMaskPaintSettingsChangedSlot()
{
	if(!main_window)
		return;

	TerrainMaskBrush& brush = main_window->gui_client.terrain_mask_brush;
	switch(terrainMaskPaintMapComboBox->currentIndex())
	{
	case 0: brush.map_type = TerrainMaskMapType_Mask;     brush.channel = 2; break; // Vegetation
	case 1: brush.map_type = TerrainMaskMapType_Mask;     brush.channel = 1; break; // Sediment
	default: brush.map_type = TerrainMaskMapType_TreeMask; brush.channel = 0; break;
	}
	brush.shape = (terrainMaskBrushShapeComboBox->currentIndex() == 1) ? TerrainMaskBrushShape_Rectangle : TerrainMaskBrushShape_Circle;
	brush.radius_m = (float)terrainMaskBrushRadiusDoubleSpinBox->value();
	brush.strength = (float)terrainMaskBrushStrengthDoubleSpinBox->value();

	terrainMaskBrushRadiusDoubleSpinBox->setEnabled(brush.shape == TerrainMaskBrushShape_Circle); // The rectangle brush has no radius.

	main_window->gui_client.setTerrainMaskPaintingEnabled(terrainMaskPaintingCheckBox->isChecked());
}


void WorldSettingsWidget::undoTerrainMaskStrokeSlot()
{
	if(main_window)
		main_window->gui_client.undoTerrainMaskStroke();
}


void WorldSettingsWidget::publishTerrainMaskEditsSlot()
{
	if(main_window)
		main_window->gui_client.publishTerrainMaskEdits();
}

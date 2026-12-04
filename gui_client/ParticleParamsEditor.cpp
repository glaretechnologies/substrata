/*=====================================================================
ParticleParamsEditor.cpp
------------------------
Copyright Glare Technologies Limited 2026 -
=====================================================================*/
#include "ParticleParamsEditor.h"


#include "../shared/ParticleParams.h"
#include "../qt/SignalBlocker.h"
#include "../qt/QtUtils.h"
#include <maths/mathstypes.h>
#include <QtWidgets/QColorDialog>
#include <QtGui/QImage>
#include <QtGui/QIcon>
#include <QtGui/QPixmap>


ParticleParamsEditor::ParticleParamsEditor(QWidget* parent)
:	QWidget(parent),
	editable(true)
{
	setupUi(this);

	connect(this->numParticlesSpinBox,			SIGNAL(valueChanged(int)),		this, SIGNAL(paramsChanged()));
	connect(this->emitRadiusDoubleSpinBox,		SIGNAL(valueChanged(double)),	this, SIGNAL(paramsChanged()));
	connect(this->velocityXDoubleSpinBox,		SIGNAL(valueChanged(double)),	this, SIGNAL(paramsChanged()));
	connect(this->velocityYDoubleSpinBox,		SIGNAL(valueChanged(double)),	this, SIGNAL(paramsChanged()));
	connect(this->velocityZDoubleSpinBox,		SIGNAL(valueChanged(double)),	this, SIGNAL(paramsChanged()));
	connect(this->velocitySpreadDoubleSpinBox,	SIGNAL(valueChanged(double)),	this, SIGNAL(paramsChanged()));
	connect(this->buoyancyDoubleSpinBox,		SIGNAL(valueChanged(double)),	this, SIGNAL(paramsChanged()));
	connect(this->dragDoubleSpinBox,			SIGNAL(valueChanged(double)),	this, SIGNAL(paramsChanged()));
	connect(this->minLifeDoubleSpinBox,			SIGNAL(valueChanged(double)),	this, SIGNAL(paramsChanged()));
	connect(this->maxLifeDoubleSpinBox,			SIGNAL(valueChanged(double)),	this, SIGNAL(paramsChanged()));
	connect(this->startRadiusDoubleSpinBox,		SIGNAL(valueChanged(double)),	this, SIGNAL(paramsChanged()));
	connect(this->endRadiusDoubleSpinBox,		SIGNAL(valueChanged(double)),	this, SIGNAL(paramsChanged()));
	connect(this->startAlphaRealControl,		SIGNAL(valueChanged(double)),	this, SIGNAL(paramsChanged()));
	connect(this->endAlphaRealControl,			SIGNAL(valueChanged(double)),	this, SIGNAL(paramsChanged()));
	connect(this->startLuminanceDoubleSpinBox,	SIGNAL(valueChanged(double)),	this, SIGNAL(paramsChanged()));
	connect(this->endLuminanceDoubleSpinBox,	SIGNAL(valueChanged(double)),	this, SIGNAL(paramsChanged()));
	connect(this->textureFileSelectWidget,		SIGNAL(filenameChanged(QString&)),	this, SIGNAL(paramsChanged()));

	setFromParams(ParticleParams());
}


ParticleParamsEditor::~ParticleParamsEditor()
{
}


void ParticleParamsEditor::setFromParams(const ParticleParams& p)
{
	SignalBlocker::setValue(this->numParticlesSpinBox,			p.num_particles);
	SignalBlocker::setValue(this->emitRadiusDoubleSpinBox,		p.emit_radius);
	SignalBlocker::setValue(this->velocityXDoubleSpinBox,		p.velocity.x);
	SignalBlocker::setValue(this->velocityYDoubleSpinBox,		p.velocity.y);
	SignalBlocker::setValue(this->velocityZDoubleSpinBox,		p.velocity.z);
	SignalBlocker::setValue(this->velocitySpreadDoubleSpinBox,	p.velocity_spread);
	SignalBlocker::setValue(this->buoyancyDoubleSpinBox,		p.buoyancy);
	SignalBlocker::setValue(this->dragDoubleSpinBox,			p.drag);
	SignalBlocker::setValue(this->minLifeDoubleSpinBox,			p.min_life);
	SignalBlocker::setValue(this->maxLifeDoubleSpinBox,			p.max_life);
	SignalBlocker::setValue(this->startRadiusDoubleSpinBox,		p.start_radius);
	SignalBlocker::setValue(this->endRadiusDoubleSpinBox,		p.end_radius);
	SignalBlocker::setValue(this->startAlphaRealControl,		p.start_alpha);
	SignalBlocker::setValue(this->endAlphaRealControl,			p.end_alpha);
	SignalBlocker::setValue(this->startLuminanceDoubleSpinBox,	p.start_luminance);
	SignalBlocker::setValue(this->endLuminanceDoubleSpinBox,	p.end_luminance);
	{
		QSignalBlocker blocker(this->textureFileSelectWidget);
		this->textureFileSelectWidget->setFilename(QtUtils::toQString(p.texture_url));
	}

	this->start_albedo			= p.start_albedo;
	this->end_albedo			= p.end_albedo;
	this->start_emission_colour	= p.start_emission_colour;
	this->end_emission_colour	= p.end_emission_colour;
	updateColourButtons();
}


void ParticleParamsEditor::toParams(ParticleParams& p_out)
{
	p_out.num_particles		= this->numParticlesSpinBox->value();
	p_out.emit_radius		= (float)this->emitRadiusDoubleSpinBox->value();
	p_out.velocity			= Vec3f((float)this->velocityXDoubleSpinBox->value(), (float)this->velocityYDoubleSpinBox->value(), (float)this->velocityZDoubleSpinBox->value());
	p_out.velocity_spread	= (float)this->velocitySpreadDoubleSpinBox->value();
	p_out.buoyancy			= (float)this->buoyancyDoubleSpinBox->value();
	p_out.drag				= (float)this->dragDoubleSpinBox->value();
	p_out.min_life			= (float)this->minLifeDoubleSpinBox->value();
	p_out.max_life			= (float)this->maxLifeDoubleSpinBox->value();
	p_out.start_radius		= (float)this->startRadiusDoubleSpinBox->value();
	p_out.end_radius		= (float)this->endRadiusDoubleSpinBox->value();
	p_out.start_albedo		= this->start_albedo;
	p_out.end_albedo		= this->end_albedo;
	p_out.start_alpha		= (float)this->startAlphaRealControl->value();
	p_out.end_alpha			= (float)this->endAlphaRealControl->value();
	p_out.start_emission_colour	= this->start_emission_colour;
	p_out.end_emission_colour	= this->end_emission_colour;
	p_out.start_luminance	= (float)this->startLuminanceDoubleSpinBox->value();
	p_out.end_luminance		= (float)this->endLuminanceDoubleSpinBox->value();
	p_out.texture_url		= QtUtils::toIndString(this->textureFileSelectWidget->filename()); // May be a local path, which the caller converts to a URL when uploading.
}


void ParticleParamsEditor::setMaxNumParticles(int max_num_particles)
{
	this->numParticlesSpinBox->setMaximum(max_num_particles);
}


void ParticleParamsEditor::setControlsEditable(bool editable_)
{
	this->editable = editable_;

	this->numParticlesSpinBox->setReadOnly(!editable);
	this->emitRadiusDoubleSpinBox->setReadOnly(!editable);
	this->velocityXDoubleSpinBox->setReadOnly(!editable);
	this->velocityYDoubleSpinBox->setReadOnly(!editable);
	this->velocityZDoubleSpinBox->setReadOnly(!editable);
	this->velocitySpreadDoubleSpinBox->setReadOnly(!editable);
	this->buoyancyDoubleSpinBox->setReadOnly(!editable);
	this->dragDoubleSpinBox->setReadOnly(!editable);
	this->minLifeDoubleSpinBox->setReadOnly(!editable);
	this->maxLifeDoubleSpinBox->setReadOnly(!editable);
	this->startRadiusDoubleSpinBox->setReadOnly(!editable);
	this->endRadiusDoubleSpinBox->setReadOnly(!editable);
	this->startAlphaRealControl->setReadOnly(!editable);
	this->endAlphaRealControl->setReadOnly(!editable);
	this->startLuminanceDoubleSpinBox->setReadOnly(!editable);
	this->endLuminanceDoubleSpinBox->setReadOnly(!editable);
	this->textureFileSelectWidget->setReadOnly(!editable);
	// The colour buttons stay enabled so the colours can still be seen, but pickColour() doesn't open the colour dialog if !editable.
}


static QColor toQColor(const Vec3f& col)
{
	return QColor(
		(int)(myClamp(col.x, 0.f, 1.f) * 255),
		(int)(myClamp(col.y, 0.f, 1.f) * 255),
		(int)(myClamp(col.z, 0.f, 1.f) * 255)
	);
}


static void setColourButtonColour(QPushButton* button, const Vec3f& col)
{
	const int COLOUR_BUTTON_W = 30;
	QImage image(COLOUR_BUTTON_W, COLOUR_BUTTON_W, QImage::Format_RGB32);
	image.fill(toQColor(col));
	button->setIcon(QIcon(QPixmap::fromImage(image)));
	button->setIconSize(QSize(COLOUR_BUTTON_W, COLOUR_BUTTON_W));
}


void ParticleParamsEditor::updateColourButtons()
{
	setColourButtonColour(this->startAlbedoPushButton,			this->start_albedo);
	setColourButtonColour(this->endAlbedoPushButton,			this->end_albedo);
	setColourButtonColour(this->startEmissionColourPushButton,	this->start_emission_colour);
	setColourButtonColour(this->endEmissionColourPushButton,	this->end_emission_colour);
}


void ParticleParamsEditor::pickColour(Vec3f& col)
{
	if(!editable)
		return;

	QColorDialog d(toQColor(col), this);
	if(d.exec() == QDialog::Accepted)
	{
		const QColor new_col = d.currentColor();
		col = Vec3f(new_col.red() / 255.f, new_col.green() / 255.f, new_col.blue() / 255.f);

		updateColourButtons();

		emit paramsChanged();
	}
}


void ParticleParamsEditor::on_startAlbedoPushButton_clicked(bool /*checked*/)
{
	pickColour(this->start_albedo);
}


void ParticleParamsEditor::on_endAlbedoPushButton_clicked(bool /*checked*/)
{
	pickColour(this->end_albedo);
}


void ParticleParamsEditor::on_startEmissionColourPushButton_clicked(bool /*checked*/)
{
	pickColour(this->start_emission_colour);
}


void ParticleParamsEditor::on_endEmissionColourPushButton_clicked(bool /*checked*/)
{
	pickColour(this->end_emission_colour);
}

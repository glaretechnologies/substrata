/*=====================================================================
ScriptEditorWindow.cpp
----------------------
Copyright Glare Technologies Limited 2019 -
=====================================================================*/
#include "ScriptEditorWindow.h"


#include "WinterShaderEvaluator.h"
#include "Scripting.h"
#include "ObjectPathController.h"
#include "../shared/ResourceManager.h"
#include "../shared/FileTypes.h"
#include "../shared/SubstrataLuaScript.h"
#include "../shared/WorldObject.h"
#include <QtCore/QTimer>
#include <QtWidgets/QFileDialog>
#include <QtWidgets/QDialog>
#include <QtWidgets/QVBoxLayout>
#include <QtWidgets/QHBoxLayout>
#include <QtWidgets/QLineEdit>
#include <QtWidgets/QApplication>
#include <QtGui/QClipboard>
#include <QtWidgets/QSpinBox>
#include <QtWidgets/QLabel>
#include <QtWidgets/QPushButton>
#include <QtWidgets/QColorDialog>
#include <QtGui/QCloseEvent>
#include <QtGui/QKeyEvent>
#include <QtGui/QTextBlock>
#include <QtGui/QTextCursor>
#include <QtGui/QTextDocument>
#include <QtWidgets/QMessageBox>
#include <QtCore/QSettings>
#include <qt/QtUtils.h>

#include "../../maths/mathstypes.h"
#include <string>
#include "../../utils/StringUtils.h"
#include "../../utils/Exception.h"
#include "../../utils/Timer.h"
#include "../../utils/Parser.h"
#include "../../utils/FileUtils.h"
#include "../../dll/IndigoStringUtils.h"

#include <lua/LuaVM.h>
#include <lua/LuaScript.h>


const int SHADER_EDIT_TIMEOUT = 300;
const int SYNTAX_HIGHLIGHT_TIMEOUT = 100;


ScriptEditorWindow::ScriptEditorWindow(QWidget* parent, std::string base_dir_path_)
:	QMainWindow(parent),
	resource_manager(NULL),
	base_dir_path(base_dir_path_),
	text_has_changed(false),
	text_edited_since_apply(false)
{
	setupUi(this);

	this->buildOutputTextEdit    ->script_editor_window = this;
	this->executionOutputTextEdit->script_editor_window = this;

	QSettings settings("Glare Technologies", "Cyberspace");
	this->restoreGeometry(settings.value("shadereditor/geometry").toByteArray());

	emit_shader_changed_timer = new QTimer(this);
	connect(emit_shader_changed_timer, SIGNAL(timeout()), this, SLOT(emitShaderChangedTimerFired()));
	emit_shader_changed_timer->setSingleShot(true);

	syntax_highlight_timer = new QTimer(this);
	connect(syntax_highlight_timer, SIGNAL(timeout()), this, SLOT(buildCodeAndShowResults()));
	syntax_highlight_timer->setSingleShot(true);

	flash_output_timer = new QTimer(this);
	connect(flash_output_timer, SIGNAL(timeout()), this, SLOT(flashExecOutputTimerFired()));
	flash_output_timer->setSingleShot(true);

	connect(shaderEdit, SIGNAL(cursorPositionChanged()), this, SLOT(shaderEditCursorPositionChanged()));


	highlighter = new ISLSyntaxHighlighter(shaderEdit->document());

	shaderEdit->installEventFilter(this); // For Tab with a selection, see eventFilter().

	int tab_size = this->shaderEdit->fontMetrics().horizontalAdvance("eval");
	this->shaderEdit->setTabStopDistance(tab_size);

	cursorPositionLabel->setText(QString());

	// Blocked notice, in the row with the 'Add file as Resource' button.  Hidden until setScriptUIBlockedNotice() shows it.
	script_ui_blocked_label = new QLabel(this);
	script_ui_blocked_label->setTextFormat(Qt::RichText);
	script_ui_blocked_label->setStyleSheet("QLabel { color: rgb(230, 120, 0); }");
	script_ui_blocked_label->hide();
	connect(script_ui_blocked_label, &QLabel::linkActivated, this, [this]() { emit unblockScriptUISignal(); });
	resourcesHorizontalLayout->addWidget(script_ui_blocked_label);
}


void ScriptEditorWindow::setScriptUIBlockedNotice(bool object_blocked, bool creator_blocked, const std::string& creator_name)
{
	QString text;
	if(object_blocked && creator_blocked)
		text = "You have blocked on-screen items from this object, and from all of " + QtUtils::toQString(creator_name).toHtmlEscaped() + "'s objects.";
	else if(object_blocked)
		text = "You have blocked on-screen items from this object.";
	else if(creator_blocked)
		text = "You have blocked on-screen items from all of " + QtUtils::toQString(creator_name).toHtmlEscaped() + "'s objects.";

	script_ui_blocked_label->setText(text + " <a href=\"#unblock\">Unblock</a>");
	script_ui_blocked_label->setVisible(object_blocked || creator_blocked);
}


ScriptEditorWindow::~ScriptEditorWindow()
{
}


void ScriptEditorWindow::initialise(const std::string& shader)
{
	this->blockSignals(true);

	shaderEdit->blockSignals(true);
	shaderEdit->setPlainText(QtUtils::toQString(shader));
	shaderEdit->blockSignals(false);
	text_edited_since_apply = false;

	buildOutputTextEdit->clear();
	executionOutputTextEdit->clear();

	this->blockSignals(false);

	buildCodeAndShowResults();
}


void ScriptEditorWindow::update(const std::string& shader)
{
	this->blockSignals(true);
	shaderEdit->blockSignals(true);
	shaderEdit->setPlainText(QtUtils::toQString(shader));
	shaderEdit->blockSignals(false);
	text_edited_since_apply = false;
	this->blockSignals(false);
}


QString ScriptEditorWindow::getShaderText()
{
	return shaderEdit->document()->toPlainText();
}


void ScriptEditorWindow::mouseDoubleClickedInOutput(ScriptEditorOutputTextEdit* sender, QMouseEvent* e)
{
	if(sender == buildOutputTextEdit)
	{
		QTextCursor output_cursor = buildOutputTextEdit->cursorForPosition(e->pos());

		const int output_line_num = output_cursor.blockNumber();

		if(output_line_num >= 0 && output_line_num < (int)error_locations.size())
		{
			const ErrorLocation& loc = error_locations[output_line_num];

			// See https://stackoverflow.com/questions/40081248/qt-how-to-move-textedit-cursor-to-specific-col-and-row
			QTextCursor cursor = shaderEdit->textCursor();
	
			cursor.movePosition(QTextCursor::Start);
			cursor.movePosition(QTextCursor::Down,  QTextCursor::MoveAnchor, loc.begin.line_num);
			cursor.movePosition(QTextCursor::Right, QTextCursor::MoveAnchor, loc.begin.char_num);
	
			shaderEdit->setTextCursor(cursor);

			shaderEdit->setFocus();
		}
	}
	else if(sender == executionOutputTextEdit)
	{
		const QTextCursor output_cursor = executionOutputTextEdit->cursorForPosition(e->pos());

		const std::string line = QtUtils::toStdString(output_cursor.block().text());

		int line_num;
		if(parseLuaErrorLineNum(line, line_num))
		{
			// Move cursor to line where error occurred.
			QTextCursor cursor = shaderEdit->textCursor();

			cursor.movePosition(QTextCursor::Start);
			cursor.movePosition(QTextCursor::Down,  QTextCursor::MoveAnchor, line_num - 1);

			shaderEdit->setTextCursor(cursor);

			shaderEdit->setFocus();
		}
	}
}


// Gets the 1-based script line number from a Lua runtime error message.  Returns false if the message doesn't contain one.
bool ScriptEditorWindow::parseLuaErrorLineNum(const std::string& msg, int& line_num_out)
{
	// Example runtime error messages:
	// Error while creating Lua script: [string "script"]:10: attempt to call a nil value
	// Lua, func: [top level code], line: 67
	// Lua, func: someFunc, line: 67

	std::string location_marker = "[string \"script\"]:";
	size_t offset = msg.find(location_marker);
	if(offset == std::string::npos)
	{
		location_marker = ", line: ";
		offset = msg.find(location_marker);
	}
	if(offset == std::string::npos)
		return false;

	const size_t num_start = offset + location_marker.size();
	Parser parser(msg.data() + num_start, msg.size() - num_start);
	int line_num = 0;
	if(!parser.parseInt(line_num) || (line_num < 1))
		return false;

	line_num_out = line_num;
	return true;
}


void ScriptEditorWindow::setReadOnly(bool read_only)
{
	shaderEdit->setReadOnly(read_only);

	// Use a light grey background for read-only scripts, so it's clear they can't be edited.
	QPalette p = shaderEdit->palette();
	p.setColor(QPalette::Base, read_only ? QColor(248, 248, 248) : QApplication::palette().color(QPalette::Base));
	shaderEdit->setPalette(p);

	applyChangesPushButton->setEnabled(!read_only);
	addFileAsResourcePushButton->setEnabled(!read_only);
}


void ScriptEditorWindow::closeWithoutApplying()
{
	text_has_changed = false;
	emit_shader_changed_timer->stop();
	close();
}


void ScriptEditorWindow::keyPressEvent(QKeyEvent* event)
{
	if(event->key() == Qt::Key_Escape)
	{
		this->close();
	}
	else QMainWindow::keyPressEvent(event);
}


// In shaderEdit:
// * Pressing Tab while text is selected indents the selected lines, instead of replacing the selection with a tab.
// * Pressing Shift+Tab unindents the selected lines, or the cursor's line if nothing is selected.
bool ScriptEditorWindow::eventFilter(QObject* watched, QEvent* event)
{
	if(watched == shaderEdit && event->type() == QEvent::KeyPress && !shaderEdit->isReadOnly())
	{
		const QKeyEvent* key_event = static_cast<const QKeyEvent*>(event);
		if(key_event->key() == Qt::Key_Tab && key_event->modifiers() == Qt::NoModifier && shaderEdit->textCursor().hasSelection())
		{
			changeIndentOfSelectedLines(/*indent=*/true);
			return true; // Event handled, don't pass it on to shaderEdit.
		}
		if(key_event->key() == Qt::Key_Backtab && key_event->modifiers() == Qt::ShiftModifier) // Shift+Tab gives Key_Backtab.
		{
			changeIndentOfSelectedLines(/*indent=*/false);
			return true; // Event handled, don't pass it on to shaderEdit.
		}
	}

	return QMainWindow::eventFilter(watched, event);
}


void ScriptEditorWindow::changeIndentOfSelectedLines(bool indent)
{
	QTextDocument* doc = shaderEdit->document();
	QTextCursor cursor = shaderEdit->textCursor();

	const bool had_selection = cursor.hasSelection();
	const int sel_start = cursor.selectionStart();
	const int sel_end   = cursor.selectionEnd();

	const int first_line = doc->findBlock(sel_start).blockNumber();
	int last_line = doc->findBlock(sel_end).blockNumber();

	// If the selection ends at the start of a line, as it does when whole lines are selected by dragging down to the start of the next line, that line isn't changed.
	const bool sel_ends_at_line_start = (last_line > first_line) && (sel_end == doc->findBlockByNumber(last_line).position());
	if(sel_ends_at_line_start)
		last_line--;

	cursor.beginEditBlock(); // Make the change a single undo step.
	for(int line = first_line; line <= last_line; ++line)
	{
		const QTextBlock block = doc->findBlockByNumber(line);
		if(indent)
		{
			cursor.setPosition(block.position());
			cursor.insertText("\t");
		}
		else
		{
			// Remove a leading tab, or if the line starts with spaces, up to 4 of them.
			const QString text = block.text();
			int num_to_remove = 0;
			if(text.startsWith('\t'))
				num_to_remove = 1;
			else
				while(num_to_remove < 4 && num_to_remove < text.size() && text[num_to_remove] == ' ')
					num_to_remove++;

			if(num_to_remove > 0)
			{
				cursor.setPosition(block.position());
				cursor.setPosition(block.position() + num_to_remove, QTextCursor::KeepAnchor);
				cursor.removeSelectedText();
			}
		}
	}
	cursor.endEditBlock();

	// With no selection (Shift+Tab on the cursor's line), shaderEdit's cursor has been moved along with the text, so leave it where it is.
	if(!had_selection)
		return;

	// Select the changed lines: from the start of the first line, to the end of the last line (or the start of the following line, if the selection ended there).
	const QTextBlock last_block = doc->findBlockByNumber(last_line);
	const int new_sel_end = sel_ends_at_line_start ? last_block.next().position() : (last_block.position() + last_block.length() - 1); // length() includes the line separator.
	cursor.setPosition(doc->findBlockByNumber(first_line).position());
	cursor.setPosition(new_sel_end, QTextCursor::KeepAnchor);
	shaderEdit->setTextCursor(cursor);
}


void ScriptEditorWindow::closeEvent(QCloseEvent* event)
{
	if(text_has_changed)
		emit shaderChanged();

	QSettings settings("Glare Technologies", "Cyberspace");
	settings.setValue("shadereditor/geometry", saveGeometry());

	event->accept();
}


void ScriptEditorWindow::mouseDoubleClickEvent(QMouseEvent* e)
{

}


void ScriptEditorWindow::on_shaderEdit_textChanged()
{
	text_has_changed = true;
	text_edited_since_apply = true;
	emit_shader_changed_timer->start(SHADER_EDIT_TIMEOUT);
	syntax_highlight_timer->start(SYNTAX_HIGHLIGHT_TIMEOUT);
}


void ScriptEditorWindow::on_applyChangesPushButton_clicked()
{
	syntax_highlight_timer->stop(); // We build now, and a pending build would clear any runtime error underline from the applied script.
	buildCodeAndShowResults();

	text_edited_since_apply = false;

	this->executionOutputTextEdit->clear();

	// Only show runtime output if the build succeeded
	if(!error_locations.empty()) // If there were build errors:
	{
		// Flash build output red
		QPalette p = buildOutputTextEdit->palette(); // Get current palette
		p.setColor(QPalette::Base, QColor(250, 200, 200)); // Set background colour
		buildOutputTextEdit->setPalette(p); // Update palette
	}
	else // else if no errors:
	{
		// Flash runtime output grey
		QPalette p = executionOutputTextEdit->palette(); // Get current palette
		p.setColor(QPalette::Base, QColor(220, 220, 220)); // Set background colour
		executionOutputTextEdit->setPalette(p); // Update palette
	}

	// Start timer to restore background colour
	const int FLASH_TIME_MS = 100;
	flash_output_timer->start(FLASH_TIME_MS);

	emit shaderChanged();
}


static void showResourceAddedDialog(QWidget* parent, const URLString& URL, const std::string& script_note)
{
	QDialog dialog(parent);
	dialog.setWindowTitle("Added file as Resource");

	QVBoxLayout* layout = new QVBoxLayout(&dialog);

	layout->addWidget(new QLabel("Resource URL:", &dialog));

	const QString URL_qstring = QtUtils::toQString(URL);

	QLineEdit* URL_line_edit = new QLineEdit(URL_qstring, &dialog);
	URL_line_edit->setReadOnly(true);
	URL_line_edit->setMinimumWidth(400);
	URL_line_edit->selectAll();
	layout->addWidget(URL_line_edit);

	QLabel* note_label = new QLabel(QtUtils::toQString(script_note), &dialog);
	note_label->setWordWrap(true);
	layout->addWidget(note_label);

	QHBoxLayout* button_layout = new QHBoxLayout();
	button_layout->addStretch();
	QPushButton* copy_button = new QPushButton("Copy URL", &dialog);
	QPushButton* close_button = new QPushButton("Close", &dialog);
	button_layout->addWidget(copy_button);
	button_layout->addWidget(close_button);
	layout->addLayout(button_layout);

	QObject::connect(copy_button, &QPushButton::clicked, &dialog, [URL_qstring]() { QApplication::clipboard()->setText(URL_qstring); });
	QObject::connect(close_button, &QPushButton::clicked, &dialog, &QDialog::accept);
	close_button->setDefault(true);

	dialog.exec();
}


void ScriptEditorWindow::on_addFileAsResourcePushButton_clicked()
{
	if(!resource_manager)
		return;

	QSettings settings("Glare Technologies", "Cyberspace");
	const QString last_dir = settings.value("shadereditor/lastAddFileAsResourceDir").toString();

	const QString selected_filename = QFileDialog::getOpenFileName(this,
		tr("Select file to add as resource..."),
		last_dir,
		tr("Images, models and audio (*.jpg *.jpeg *.png *.exr *.gif *.ktx *.ktx2 *.basis *.webp *.bmesh *.vox *.obj *.stl *.glb *.vrm *.igmesh *.subvox *.sog *.mp3 *.wav);;All files (*)")
	);
	if(selected_filename.isEmpty())
		return;

	const std::string path = QtUtils::toStdString(selected_filename);

	settings.setValue("shadereditor/lastAddFileAsResourceDir", QtUtils::toQString(FileUtils::getDirectory(path)));

	try
	{
		if(!FileTypes::hasSupportedExtension(path))
			throw glare::Exception("Unsupported file type: '" + FileUtils::getFilename(path) + "'");

		// Copy the file into the local resources dir.  It is uploaded to the server when the server requests it, which happens when an object that depends on it (for example by declaring it with @resource) is saved.
		const URLString URL = resource_manager->copyLocalFileToResourceDirAndReturnURL(path);

		std::string script = QtUtils::toIndString(shaderEdit->document()->toPlainText());

		DependencyURLVector declared_URLs;
		SubstrataLuaScript::appendScriptResourceURLs(script, /*allocator=*/nullptr, declared_URLs);
		bool already_declared = false;
		for(size_t i=0; i<declared_URLs.size(); ++i)
			if(declared_URLs[i].URL == URL)
				already_declared = true;

		std::string script_note;
		if(already_declared)
		{
			script_note = "The script already declares this resource.";
		}
		else if(declared_URLs.size() >= SubstrataLuaScript::MAX_NUM_RESOURCE_URLS)
		{
			script_note = "The script already declares the maximum of " + toString(SubstrataLuaScript::MAX_NUM_RESOURCE_URLS) + " resources, so the @resource line was not added.  "
				"The file will be uploaded once an object script declares it with an @resource line.";
		}
		else if(!SubstrataLuaScript::addScriptResourceDeclaration(script, URL))
		{
			script_note = "The script is not a Lua script (it doesn't start with '--lua'), so the @resource line was not added.  "
				"The file will be uploaded once an object script declares it with an @resource line.";
		}
		else if(script.size() > WorldObject::MAX_SCRIPT_SIZE)
		{
			script_note = "Adding the @resource line would make the script too long, so it was not added.";
		}
		else
		{
			// Replace the text through a cursor, so the change can be undone in the editor.  This emits textChanged(), so the script is saved as for a manual edit.
			QTextCursor cursor(shaderEdit->document());
			cursor.select(QTextCursor::Document);
			cursor.insertText(QtUtils::toQString(script));

			script_note = "Added an @resource line for it to the script.  The file will be uploaded to the server when the script is applied (click Apply or close the editor).";
		}

		showResourceAddedDialog(this, URL, script_note);
	}
	catch(glare::Exception& e)
	{
		QtUtils::showErrorMessageDialog("Failed to add file as resource: " + e.what(), this);
	}
}


void ScriptEditorWindow::emitShaderChangedTimerFired()
{
	const std::string shader = QtUtils::toIndString(shaderEdit->document()->toPlainText());
	if(hasPrefix(shader, "--lua"))
	{
		// For Lua scripts, don't emit shaderChanged and hence reload script immediately, rather wait until the shader editor is closed.
	}
	else
		emit shaderChanged();
}


void ScriptEditorWindow::flashExecOutputTimerFired()
{
	// Restore output widget background colours to white
	{
		QPalette p = buildOutputTextEdit->palette(); // Get current palette
		p.setColor(QPalette::Base, Qt::white); // Set background colour
		buildOutputTextEdit->setPalette(p); // Update palette
	}
	{
		QPalette p = executionOutputTextEdit->palette(); // Get current palette
		p.setColor(QPalette::Base, Qt::white); // Set background colour
		executionOutputTextEdit->setPalette(p); // Update palette
	}
}


void ScriptEditorWindow::buildCodeAndShowResults()
{
	const QSize status_label_size(60, 4);

	this->error_locations.clear();

	const std::string shader = QtUtils::toIndString(shaderEdit->document()->toPlainText());
	if(hasPrefix(shader, "<?xml"))
	{
		buildResultsLabel->setText("Build Results (parsing as XML):");
		// Try and parse script as XML
		try
		{
			Reference<ObjectPathController> path_controller;
			Reference<Scripting::VehicleScript> vehicle_script;
			Scripting::parseXMLScript(NULL, shader, 0.0, path_controller, vehicle_script);


			this->buildOutputTextEdit->setPlainText("XML script built successfully.");
			this->executionOutputTextEdit->clear();

			shaderEdit->blockSignals(true); // Block signals so a text edited signal is not emitted when highlighting text.
			this->highlighter->clearError();
			this->highlighter->doRehighlight();
			shaderEdit->blockSignals(false);

			QPixmap p(status_label_size);
			p.fill(Qt::green);
			this->buildStatusLabel->setPixmap(p);
		}
		catch(glare::Exception& e)
		{
			this->buildOutputTextEdit->setPlainText(QtUtils::toQString(e.what())); // + Winter::Diagnostics::positionString(error_pos)));

			// Use error pos:
			shaderEdit->blockSignals(true);
			//this->highlighter->showErrorAtCharIndex((int)error_pos.pos, (int)error_pos.len);
			shaderEdit->blockSignals(false);

			QPixmap p(status_label_size);
			p.fill(Qt::red);
			this->buildStatusLabel->setPixmap(p);
		}
	}
	else if(hasPrefix(shader, "--lua"))
	{
		// Try and parse script as Lua

		buildResultsLabel->setText("Build Results (parsing as Lua):");
		highlighter->setCurLang(ISLSyntaxHighlighter::Lang_Lua);

		try
		{
			LuaVM lua_vm;
			lua_vm.setAsNotIndependentlyHeapAllocated();
			lua_vm.finishInitAndSandbox();

			LuaScriptOptions options;
			options.max_num_interrupts = 100000;
			LuaScript lua_script(&lua_vm, options, /*script src=*/shader);

			this->buildOutputTextEdit->setPlainText("Lua script built successfully.");

			shaderEdit->blockSignals(true);
			this->highlighter->clearError();
			this->highlighter->doRehighlight();
			shaderEdit->blockSignals(false);

			QPixmap p(status_label_size);
			p.fill(Qt::green);
			this->buildStatusLabel->setPixmap(p);
		}
		catch(LuaScriptExcepWithLocation& e)
		{
			this->highlighter->clearError();

			std::string combined_msg;
			for(size_t i=0; i<e.errors.size(); ++i)
			{
				const Luau::Location location = e.errors[i].location; // With zero-based indices
				combined_msg += "Line " + toString(location.begin.line + 1) + ": " + e.errors[i].msg + "\n";
				
				try
				{
					const size_t begin_char_index = StringUtils::getCharIndexForLinePosition(shader, location.begin.line, location.begin.column);
					const size_t end_char_index   = StringUtils::getCharIndexForLinePosition(shader, location.end.line,   location.end.column);
					this->highlighter->addErrorAtCharIndex((int)begin_char_index, (int)(end_char_index - begin_char_index));

					ErrorLocation loc;
					loc.begin = SrcPosition({(int)location.begin.line, (int)location.begin.column});
					loc.end   = SrcPosition({(int)location.end.line,   (int)location.end.column});
					error_locations.push_back(loc);
				}
				catch(glare::Exception& ) // getCharIndexForLinePosition may throw
				{
					//assert(false);
				}
			}
			this->buildOutputTextEdit->setPlainText(QtUtils::toQString(combined_msg));

			shaderEdit->blockSignals(true); // Block signals so a text edited signal is not emitted when highlighting text.
			this->highlighter->doRehighlight();
			shaderEdit->blockSignals(false);

			QPixmap p(status_label_size);
			p.fill(Qt::red);
			this->buildStatusLabel->setPixmap(p);
		}
		catch(glare::Exception& e)
		{
			this->buildOutputTextEdit->setPlainText(QtUtils::toQString(e.what()));

			QPixmap p(status_label_size);
			p.fill(Qt::red);
			this->buildStatusLabel->setPixmap(p);
		}
	}
	else
	{
		// Try and parse script as Winter

		buildResultsLabel->setText("Build Results (parsing as Winter):");
		highlighter->setCurLang(ISLSyntaxHighlighter::Lang_Winter);

		try
		{
			Timer build_timer;

			Winter::VirtualMachineRef vm;
			WinterShaderEvaluator::EVAL_ROTATION_TYPE jitted_evalRotation;
			WinterShaderEvaluator::EVAL_TRANSLATION_TYPE jitted_evalTranslation;
			std::string error_msg;
			Winter::BufferPosition error_pos(NULL, 0, 0);

			WinterShaderEvaluator::build(base_dir_path, shader, vm, jitted_evalRotation, jitted_evalTranslation, error_msg, error_pos);

			if(error_msg.empty())
			{
				this->buildOutputTextEdit->setPlainText("Script built successfully."); // QtUtils::toQString("Script built successfully."));// in " + build_timer.elapsedString()));

				shaderEdit->blockSignals(true);
				this->highlighter->clearError();
				this->highlighter->doRehighlight();
				shaderEdit->blockSignals(false);

				QPixmap p(status_label_size);
				p.fill(Qt::green);
				this->buildStatusLabel->setPixmap(p);
			}
			else
			{
				this->buildOutputTextEdit->setPlainText(QtUtils::toQString(error_msg)); // + Winter::Diagnostics::positionString(error_pos)));

				// Use error pos:
				shaderEdit->blockSignals(true);
				this->highlighter->clearError();
				this->highlighter->addErrorAtCharIndex((int)error_pos.pos, (int)error_pos.len);
				this->highlighter->doRehighlight();
				shaderEdit->blockSignals(false);

				QPixmap p(status_label_size);
				p.fill(Qt::red);
				this->buildStatusLabel->setPixmap(p);
			}
		}
		catch(glare::Exception& e)
		{
			this->buildOutputTextEdit->setPlainText(QtUtils::toQString(e.what()));
		}
	}
}


void ScriptEditorWindow::shaderEditCursorPositionChanged()
{
	const int line_num = shaderEdit->textCursor().blockNumber() + 1;

	const int col_num = shaderEdit->textCursor().positionInBlock() + 1;

	cursorPositionLabel->setText(QtUtils::toQString("Line: " + toString(line_num) + ", Col: " + toString(col_num)));
}


void ScriptEditorWindow::on_openServerScriptLogLabel_linkActivated(const QString& link)
{
	// Emit a signal instead of opening the link directly, so that MainWindow can get the hostname we are connected to and use that in the URL.
	emit openServerScriptLogSignal();
}


void ScriptEditorWindow::printFromLuaScript(const std::string& msg)
{
	// Only show runtime output if the build succeeded
	if(error_locations.empty())
	{
		this->executionOutputTextEdit->moveCursor(QTextCursor::End);

		// Change text colour to black
		QTextCharFormat format = this->executionOutputTextEdit->currentCharFormat();
		format.setForeground(QBrush(QColor(0, 0, 0)));
		this->executionOutputTextEdit->setCurrentCharFormat(format);

		this->executionOutputTextEdit->insertPlainText(QtUtils::toQString(msg + "\n"));
	}
}


void ScriptEditorWindow::luaWarningOccurred(const std::string& msg)
{
	// Only show runtime output if the build succeeded
	if(error_locations.empty())
	{
		this->executionOutputTextEdit->moveCursor(QTextCursor::End);

		// Change text colour to orange
		QTextCharFormat format = this->executionOutputTextEdit->currentCharFormat();
		format.setForeground(QBrush(QColor(181, 99, 0)));
		this->executionOutputTextEdit->setCurrentCharFormat(format);

		this->executionOutputTextEdit->insertPlainText(QtUtils::toQString(msg + "\n"));
	}
}


void ScriptEditorWindow::luaErrorOccurred(const std::string& msg, bool underline_error_line)
{
	// Only show runtime errors if the build succeeded
	if(error_locations.empty())
	{
		this->executionOutputTextEdit->moveCursor(QTextCursor::End);

		// Change text colour to red
		QTextCharFormat format = this->executionOutputTextEdit->currentCharFormat();
		format.setForeground(QBrush(QColor(255, 0, 0)));
		this->executionOutputTextEdit->setCurrentCharFormat(format);

		this->executionOutputTextEdit->insertPlainText(QtUtils::toQString(msg + "\n"));

		// Underline the line the error occurred on.  The cursor isn't moved, as errors can arrive at any time, e.g. from event handlers, while the user is typing.
		// If the text has been edited since it was applied, the running script is an older version, so its line numbers may not match the editor text.
		int line_num;
		if(underline_error_line && !text_edited_since_apply && parseLuaErrorLineNum(msg, line_num))
		{
			const QTextBlock block = shaderEdit->document()->findBlockByNumber(line_num - 1);
			if(block.isValid())
			{
				const QString line_text = block.text();
				int first_non_space = 0;
				while(first_non_space < line_text.size() && line_text[first_non_space].isSpace())
					first_non_space++;

				if(first_non_space < line_text.size())
				{
					shaderEdit->blockSignals(true); // Block signals so a text edited signal is not emitted when highlighting text.
					this->highlighter->addErrorAtCharIndex(block.position() + first_non_space, line_text.size() - first_non_space);
					this->highlighter->doRehighlight();
					shaderEdit->blockSignals(false);
				}
			}
		}
	}
}

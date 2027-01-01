#include "WidgetTextInput.h"
#include <ui/style/ComputedValues.h>
#include <ui/dom/Context.h>
#include <ui/dom/ElementScroll.h>
#include <ui/dom/ElementText.h>
#include <ui/dom/ElementUtilities.h>
#include <ui/widgets/ElementFormControl.h>
#include <ui/widgets/ElementFormControlInput.h>
#include <ui/widgets/ElementFormControlTextArea.h>
#include <ui/dom/Factory.h>
#include <ui/font/FontEngineInterface.h>
#include <ui/base/Input.h>
#include <ui/base/Math.h>
#include <ui/paint/MeshUtilities.h>
#include <ui/base/StringUtilities.h>
#include <ui/base/SystemInterface.h>
#include <ui/base/TextInputContext.h>
#include <ui/base/TextInputHandler.h>
#include "base/Clock.h"
#include <ui/paint/RenderManager.h>
#include "dom/SelectionHighlight.h"
#include "dom/ElementTextSelection.h"
#include <algorithm>
#include <limits.h>

namespace ui {

static constexpr float CURSOR_BLINK_TIME = 0.7f;          // [s]
static constexpr float OVERFLOW_TOLERANCE = 0.5f;         // [px]
static constexpr float COMPOSITION_UNDERLINE_WIDTH = 2.f; // [px]

enum class CharacterClass { Word, Punctuation, Newline, Whitespace, Undefined };
static CharacterClass GetCharacterClass(char c) {
  if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' ||
      ((unsigned char)c >= 128))
    return CharacterClass::Word;
  if ((c >= '!' && c <= '/') || (c >= ':' && c <= '@') || (c >= '[' && c <= '`') || (c >= '{' && c <= '~'))
    return CharacterClass::Punctuation;
  if (c == '\n')
    return CharacterClass::Newline;
  return CharacterClass::Whitespace;
}

static bool IsEventForWidget(const Event& event, Element* parent) {
  Element* target = event.GetTargetElement();
  if (target == parent)
    return true;
  return target && target->GetParentNode() == parent;
}

// Whether the element is a text field, whose focus raises the on-screen keyboard (ElementFormControlInput gives every
// input type but these a text widget).
static bool TakesTyping(Element* element) {
  if (ui_dynamic_cast<ElementFormControlTextArea*>(element))
    return true;
  if (!ui_dynamic_cast<ElementFormControlInput*>(element))
    return false;
  const String type = element->GetAttribute<String>("type", "text");
  return type != "radio" && type != "checkbox" && type != "range" && type != "submit" && type != "button";
}

static constexpr size_t UNDO_HISTORY_LIMIT = 100;
static constexpr double UNDO_TYPING_PAUSE = 1.0; // [s] A longer pause between typed characters starts a new undo step.

static bool IsAsciiSpace(char c) {
  return c == ' ' || c == '\t' || c == '\n' || c == '\r';
}

// Marks the widget's own writes to the value, which must not clear the undo history.
struct HistorySuspend {
  explicit HistorySuspend(int& counter) : counter(counter) { ++counter; }
  ~HistorySuspend() { --counter; }
  HistorySuspend(const HistorySuspend&) = delete;
  HistorySuspend& operator=(const HistorySuspend&) = delete;
  int& counter;
};

// Text positions are byte indices into UTF-8 and must never fall inside a character: an insert or erase there splits it
// into invalid UTF-8, which is shaped and drawn as replacement glyphs. Every position that edits the text goes through
// this: clamped into the value and moved back to the start of the character it falls in.
static int SnapToCharacterStart(const String& value, int index) {
  index = Math::Clamp(index, 0, (int)value.size());
  while (index > 0 && index < (int)value.size() && ((unsigned char)value[(size_t)index] & 0xC0) == 0x80)
    --index;
  return index;
}

[[maybe_unused]] static bool IsCharacterStart(const String& value, int index) {
  return index >= 0 && index <= (int)value.size() && SnapToCharacterStart(value, index) == index;
}

// Clamps the value to the given maximum number of unicode code points. Returns true if the value was changed.
static bool ClampValue(String& value, int max_length) {
  if (max_length >= 0) {
    int max_byte_length = StringUtilities::ConvertCharacterOffsetToByteOffset(value, max_length);
    if (max_byte_length < (int)value.size()) {
      value.erase((size_t)max_byte_length);
      return true;
    }
  }
  return false;
}

class WidgetTextInputContext final : public TextInputContext {
public:
  WidgetTextInputContext(TextInputHandler* handler, WidgetTextInput* _owner, ElementFormControl* _element);
  ~WidgetTextInputContext();

  bool GetBoundingBox(Rectanglef& out_rectangle) const override;
  void GetSelectionRange(int& start, int& end) const override;
  void SetSelectionRange(int start, int end) override;
  void SetCursorPosition(int position) override;
  void SetText(StringView text, int start, int end) override;
  void SetCompositionRange(int start, int end) override;
  void GetCompositionRange(int& start, int& end) const override;
  void CommitComposition(StringView composition) override;

private:
  TextInputHandler* handler;
  WidgetTextInput* owner;
  ElementFormControl* element;
};

WidgetTextInputContext::WidgetTextInputContext(TextInputHandler* handler, WidgetTextInput* owner,
                                               ElementFormControl* element)
    : handler(handler), owner(owner), element(element) {}

WidgetTextInputContext::~WidgetTextInputContext() {
  handler->OnDestroy(this);
}

bool WidgetTextInputContext::GetBoundingBox(Rectanglef& out_rectangle) const {
  return ElementUtilities::GetBoundingBox(out_rectangle, element, BoxArea::Border);
}

void WidgetTextInputContext::GetSelectionRange(int& start, int& end) const {
  owner->GetSelection(&start, &end, nullptr);
}

void WidgetTextInputContext::SetSelectionRange(int start, int end) {
  owner->SetSelectionRange(start, end);
}

void WidgetTextInputContext::SetCursorPosition(int position) {
  SetSelectionRange(position, position);
}

void WidgetTextInputContext::SetText(StringView text, int start, int end) {
  String value = owner->GetAttributeValue();

  start = SnapToCharacterStart(value, StringUtilities::ConvertCharacterOffsetToByteOffset(value, start));
  end = SnapToCharacterStart(value, StringUtilities::ConvertCharacterOffsetToByteOffset(value, end));

  UI_ASSERTMSG(end >= start, "Invalid end character offset.");
  value.replace(start, end - start, text.begin(), text.size());

  owner->SetImeValue(value);
}

void WidgetTextInputContext::SetCompositionRange(int start, int end) {
  owner->SetCompositionRange(start, end);
}

void WidgetTextInputContext::GetCompositionRange(int& start, int& end) const {
  int start_byte, end_byte;
  owner->GetCompositionRange(start_byte, end_byte);
  const String value = owner->GetAttributeValue();
  start = StringUtilities::ConvertByteOffsetToCharacterOffset(value, start_byte);
  end = StringUtilities::ConvertByteOffsetToCharacterOffset(value, end_byte);
}

void WidgetTextInputContext::CommitComposition(StringView composition) {
  int start_byte, end_byte;
  owner->GetCompositionRange(start_byte, end_byte);

  // No composition to commit.
  if (start_byte == 0 && end_byte == 0)
    return;

  String value = owner->GetAttributeValue();
  start_byte = SnapToCharacterStart(value, start_byte);
  end_byte = SnapToCharacterStart(value, end_byte);

  // If the text input has a length restriction, we have to shorten the composition string.
  if (owner->GetMaxLength() >= 0) {
    int start = StringUtilities::ConvertByteOffsetToCharacterOffset(value, start_byte);
    int end = StringUtilities::ConvertByteOffsetToCharacterOffset(value, end_byte);

    int value_length = (int)StringUtilities::LengthUTF8(value);
    int composition_length = (int)StringUtilities::LengthUTF8(composition);

    // The requested text value would exceed the length restriction after replacing the original value.
    if (value_length + composition_length - (start - end) > owner->GetMaxLength()) {
      int new_length = owner->GetMaxLength() - (value_length - composition_length);
      int new_length_byte = StringUtilities::ConvertCharacterOffsetToByteOffset(composition, Math::Max(new_length, 0));
      composition = StringView(composition.begin(), composition.begin() + new_length_byte);
    }
  }

  UI_ASSERTMSG(end_byte >= start_byte, "Invalid end character offset.");
  value.replace(start_byte, end_byte - start_byte, composition.begin(), composition.size());

  owner->CommitImeValue(value);
}

WidgetTextInput::WidgetTextInput(ElementFormControl* _parent) {
  keyboard_showed = false;

  parent = _parent;
  parent->Style().SetProperty(PropertyId::WhiteSpace, Property(Style::WhiteSpace::Pre));
  parent->Style().SetProperty(PropertyId::OverflowX, Property(Style::Overflow::Hidden));
  parent->Style().SetProperty(PropertyId::OverflowY, Property(Style::Overflow::Hidden));
  parent->Style().SetProperty(PropertyId::Drag, Property(Style::Drag::Drag));
  parent->Style().SetProperty(PropertyId::WordBreak, Property(Style::WordBreak::BreakWord));
  parent->Style().SetProperty(PropertyId::TextTransform, Property(Style::TextTransform::None));
  parent->Style().SetProperty(PropertyId::Clip, Property(Style::Clip::Type::Auto));

  parent->Events().AttachEvent(EventId::Keydown, this, true);
  parent->Events().AttachEvent(EventId::Textinput, this, true);
  parent->Events().AttachEvent(EventId::Focus, this, true);
  parent->Events().AttachEvent(EventId::Blur, this, true);
  parent->Events().AttachEvent(EventId::Mousedown, this, true);
  parent->Events().AttachEvent(EventId::Dblclick, this, true);
  parent->Events().AttachEvent(EventId::Drag, this, true);
  parent->Events().AttachEvent(EventId::Dragend, this, true);
  parent->Events().AttachEvent(EventId::Mouseup, this, true);
  parent->Events().AttachEvent(EventId::Click, this, true);

  ElementPtr unique_text = Factory::InstanceElement(parent, "#text", "#text", XMLAttributes());
  text_element = ui_dynamic_cast<ElementText*>(unique_text.get());
  ElementPtr unique_selected_text = Factory::InstanceElement(parent, "#text", "#text", XMLAttributes());
  selected_text_element = ui_dynamic_cast<ElementText*>(unique_selected_text.get());
  if (text_element) {
    text_element->SuppressAutoLayout();
    parent->AppendChild(std::move(unique_text), false);

    selected_text_element->SuppressAutoLayout();
    parent->AppendChild(std::move(unique_selected_text), false);
  }

  // Create the dummy selection element.
  ElementPtr unique_selection = Factory::InstanceElement(parent, "#selection", "selection", XMLAttributes());
  if (ElementTextSelection* text_selection_element = ui_dynamic_cast<ElementTextSelection*>(unique_selection.get())) {
    selection_element = text_selection_element;
    text_selection_element->SetClient(this);
    parent->AppendChild(std::move(unique_selection), false);
  }

  absolute_cursor_index = 0;
  cursor_wrap_down = false;
  ideal_cursor_position_to_the_right_of_cursor = true;
  cancel_next_drag = false;
  force_formatting_on_next_layout = false;

  ideal_cursor_position = 0;

  max_length = -1;

  selection_anchor_index = 0;
  selection_begin_index = 0;
  selection_length = 0;

  ime_composition_begin_index = 0;
  ime_composition_end_index = 0;

  last_update_time = 0;
  ink_overflow = false;

  ShowCursor(false);
}

WidgetTextInput::~WidgetTextInput() {
  parent->Events().DetachEvent(EventId::Keydown, this, true);
  parent->Events().DetachEvent(EventId::Textinput, this, true);
  parent->Events().DetachEvent(EventId::Focus, this, true);
  parent->Events().DetachEvent(EventId::Blur, this, true);
  parent->Events().DetachEvent(EventId::Mousedown, this, true);
  parent->Events().DetachEvent(EventId::Dblclick, this, true);
  parent->Events().DetachEvent(EventId::Drag, this, true);
  parent->Events().DetachEvent(EventId::Dragend, this, true);
  parent->Events().DetachEvent(EventId::Mouseup, this, true);
  parent->Events().DetachEvent(EventId::Click, this, true);

  // This widget might be parented by an input element, which may now be constructing a completely different type.
  // Thus, remove all properties set by this widget so they don't affect the new type.
  parent->Style().RemoveProperty(PropertyId::WhiteSpace);
  parent->Style().RemoveProperty(PropertyId::OverflowX);
  parent->Style().RemoveProperty(PropertyId::OverflowY);
  parent->Style().RemoveProperty(PropertyId::Drag);
  parent->Style().RemoveProperty(PropertyId::WordBreak);
  parent->Style().RemoveProperty(PropertyId::TextTransform);
  parent->SetPseudoClass("composing", false);

  // Remove all the children added by the text widget.
  parent->RemoveChild(text_element);
  parent->RemoveChild(selected_text_element);
  parent->RemoveChild(selection_element);
}

void WidgetTextInput::SetValue(String value) {
  const size_t initial_size = value.size();
  SanitizeValue(value);

  if (initial_size != value.size()) {
    parent->SetAttribute("value", value);
    DispatchChangeEvent();
    return;
  }

  const String untransformed = value;
  TransformValue(value);

  // Skip reformatting when the displayed value is unchanged. Data-model write-back
  // (DirtyVariable → data-value) often re-applies the same string; resetting IME /
  // cursor there makes characters appear to mutate while typing.
  if (value == GetValue())
    return;

  // The same write-back while an IME composes: listeners never see the composition, so a bound value catching up
  // with the text last reported to them arrives without it (a commit and the next syllable in one event batch). That
  // is not a new value; keep the composition and put it back into the attribute the IME edits. Any other value, an
  // emptied composer included, replaces the text and ends the composition.
  if (history_suspend == 0 && IsComposing() && value == untransformed && value == reported_value) {
    String committed = GetValue();
    committed.erase((size_t)ime_composition_begin_index,
                    size_t(ime_composition_end_index - ime_composition_begin_index));
    if (value == committed) {
      parent->SetAttribute("value", GetValue());
      return;
    }
  }

  // Not our own write, so the app replaced the text (for example emptied the composer after sending): the old
  // states must not come back through undo.
  if (history_suspend == 0)
    ClearUndoHistory();

  text_element->SetText(value);

  // Reset the IME composition range when the value changes.
  ime_composition_begin_index = 0;
  ime_composition_end_index = 0;
  UpdateComposingPseudoClass();

  // The caret and selection are byte indices into the old text. In the new one they may fall inside a character,
  // and text typed there would split it into invalid UTF-8 (garbled characters). Move them to a character start.
  SnapIndicesToCharacters();

  FormatElement();
  UpdateCursorPosition(true);
}

void WidgetTextInput::TransformValue(String& /*value*/) {}

void WidgetTextInput::SnapIndicesToCharacters() {
  const String& value = GetValue();
  const int selection_end_index = SnapToCharacterStart(value, selection_begin_index + selection_length);
  absolute_cursor_index = SnapToCharacterStart(value, absolute_cursor_index);
  selection_anchor_index = SnapToCharacterStart(value, selection_anchor_index);
  selection_begin_index = SnapToCharacterStart(value, selection_begin_index);
  selection_length = Math::Max(0, selection_end_index - selection_begin_index);
}

int WidgetTextInput::DisplayIndexToAttributeIndex(int display_index, const String& /*attribute_value*/) {
  return display_index;
}

int WidgetTextInput::AttributeIndexToDisplayIndex(int attribute_index, const String& /*attribute_value*/) {
  return attribute_index;
}

void WidgetTextInput::SetMaxLength(int _max_length) {
  if (max_length != _max_length) {
    max_length = _max_length;

    String value = GetValue();
    if (ClampValue(value, max_length))
      GetElement()->SetAttribute("value", value);
  }
}

int WidgetTextInput::GetMaxLength() const {
  return max_length;
}

int WidgetTextInput::GetLength() const {
  size_t result = StringUtilities::LengthUTF8(GetValue());
  return (int)result;
}

void WidgetTextInput::Select() {
  SetSelectionRange(0, INT_MAX);
}

void WidgetTextInput::SetSelectionRange(int selection_start, int selection_end) {
  const String& value = GetValue();
  const int byte_start = StringUtilities::ConvertCharacterOffsetToByteOffset(value, selection_start);
  const int byte_end = StringUtilities::ConvertCharacterOffsetToByteOffset(value, selection_end);
  const bool is_selecting = (byte_start != byte_end);

  cursor_wrap_down = true;
  absolute_cursor_index = byte_end;

  bool selection_changed = false;
  if (is_selecting) {
    selection_anchor_index = byte_start;
    selection_changed = UpdateSelection(true);
  } else {
    selection_changed = UpdateSelection(false);
  }

  UpdateCursorPosition(true);
  // Allow programmatic caret placement while unfocused (e.g. emoji insert into
  // the composer while the in-app emoji keyboard panel has focus). Only show the
  // caret / activate the OSK when this widget is already focused.
  if (IsFocused())
    ShowCursor(true, true);

  if (selection_changed)
    FormatText();
}

void WidgetTextInput::GetSelection(int* selection_start, int* selection_end, String* selected_text) const {
  const String& value = GetValue();
  if (selection_start)
    *selection_start = StringUtilities::ConvertByteOffsetToCharacterOffset(value, selection_begin_index);
  if (selection_end)
    *selection_end =
        StringUtilities::ConvertByteOffsetToCharacterOffset(value, selection_begin_index + selection_length);
  if (selected_text)
    *selected_text =
        value.substr(Math::Min((size_t)selection_begin_index, (size_t)value.size()), (size_t)selection_length);
}

void WidgetTextInput::SetCompositionRange(int range_start, int range_end) {
  const String& value = GetValue();
  const int byte_start =
      SnapToCharacterStart(value, StringUtilities::ConvertCharacterOffsetToByteOffset(value, range_start));
  const int byte_end =
      SnapToCharacterStart(value, StringUtilities::ConvertCharacterOffsetToByteOffset(value, range_end));

  if (byte_end > byte_start) {
    ime_composition_begin_index = byte_start;
    ime_composition_end_index = byte_end;
  } else {
    ime_composition_begin_index = 0;
    ime_composition_end_index = 0;
  }
  UpdateComposingPseudoClass();

  FormatText();
}

void WidgetTextInput::UpdateComposingPseudoClass() {
  // The field's value stays unchanged for listeners while an IME composes (no change event), so a stylesheet that
  // shows a placeholder label over the empty field needs this to hide it under the composition: `input:composing ~ label`.
  parent->SetPseudoClass("composing", IsComposing());
}

void WidgetTextInput::GetCompositionRange(int& range_start, int& range_end) const {
  range_start = ime_composition_begin_index;
  range_end = ime_composition_end_index;
}

void WidgetTextInput::OnSelectionStyleChanged() {
  UpdateSelectionColours();
  FormatText();
}

void WidgetTextInput::UpdateSelectionColours() {
  Colourb selected_text_color;
  ResolveSelectionBackground(parent, selection_colour, &selected_text_color, SelectionColorFallback::EditorInverse);
  selected_text_element->Style().SetProperty(PropertyId::Color, Property(selected_text_color, Unit::COLOUR));

  // Color may have changed, so we update the cursor geometry.
  GenerateCursor();
}

void WidgetTextInput::OnUpdate() {
  if (cursor_timer > 0) {
    double current_time = Clock::GetElapsedTime();
    cursor_timer -= float(current_time - last_update_time);
    last_update_time = current_time;

    while (cursor_timer <= 0) {
      cursor_timer += CURSOR_BLINK_TIME;
      cursor_visible = !cursor_visible;
    }

    if (parent->IsVisible(true)) {
      if (Context* ctx = parent->GetContext())
        ctx->RequestNextUpdate(cursor_timer);
    }
  }
}

void WidgetTextInput::OnResize() {
  GenerateCursor();

  Vector2f text_position = parent->BoxModel().GetBox().GetPosition(BoxArea::Content);
  text_element->BoxModel().SetOffset(text_position, parent);
  selected_text_element->BoxModel().SetOffset(text_position, parent);

  ForceFormattingOnNextLayout();
}

void WidgetTextInput::OnRender() {
  ElementUtilities::SetClippingRegion(text_element);

  Vector2f text_translation = parent->BoxModel().GetAbsoluteOffset() -
                              Vector2f(parent->Scroll().GetScrollLeft(), parent->Scroll().GetScrollTop());
  selection_composition_geometry.Render(text_translation);

  if (cursor_visible && selection_length <= 0 && !parent->IsDisabled()) {
    cursor_geometry.Render(text_translation + cursor_position);
  }
}

void WidgetTextInput::OnRenderOverlays() {
  RenderSelectionHandlesAbsolute();
}

void WidgetTextInput::RenderSelectionHandlesAbsolute() {
  const bool show_handles = selection_length > 0 && (handle_drag != SelectionHandleSide::None || !pointer_selecting);
  if (!show_handles)
    return;

  Context* context = parent->GetContext();
  if (!context)
    return;

  RenderManager& render_manager = context->GetRenderManager();
  const RenderState saved_state = render_manager.GetState();

  render_manager.SetTransform(nullptr);
  render_manager.DisableClipMask();
  render_manager.SetScissorRegion(Rectanglei::FromSize(render_manager.GetViewport()));

#if defined(UI_DEBUG_SELECTION_HANDLES)
  const float dp_ratio = context->GetDensityIndependentPixelRatio();
  const Vector2f start_pos = GetAbsolutePositionForByteIndex(selection_begin_index, true);
  const Vector2f end_pos = GetAbsolutePositionForByteIndex(selection_begin_index + selection_length);
  RenderSelectionHandleDebugMarker(render_manager, start_pos, dp_ratio);
  RenderSelectionHandleDebugMarker(render_manager, end_pos, dp_ratio);
#endif

  RenderSelectionHandleGeometry(handle_start_geometry, {});
  RenderSelectionHandleGeometry(handle_end_geometry, {});

  render_manager.SetState(saved_state);
}

void WidgetTextInput::OnLayout() {
  if (force_formatting_on_next_layout) {
    internal_dimensions = parent->BoxModel().GetBox().GetSize(BoxArea::Content);
    FormatElement();
    UpdateCursorPosition(true);
    force_formatting_on_next_layout = false;
  }
}

Element* WidgetTextInput::GetElement() const {
  return parent;
}

TextInputHandler* WidgetTextInput::GetTextInputHandler() const {
  if (Context* context = parent->GetContext())
    return context->GetTextInputHandler();
  return nullptr;
}

bool WidgetTextInput::IsFocused() const {
  return cursor_timer > 0;
}

void WidgetTextInput::DispatchChangeEvent(bool linebreak) {
  Dictionary parameters;
  reported_value = GetAttributeValue();
  parameters["value"] = reported_value;
  parameters["linebreak"] = Variant(linebreak);
  GetElement()->DispatchEvent(EventId::Change, parameters);
}

class WidgetTextInput::UserEditScope {
public:
  /// @param[in] typed The text being typed, to find word boundaries.
  /// @param[in] before_override State to record instead of the current one (an IME composition started earlier).
  UserEditScope(WidgetTextInput& widget, EditKind kind, const String* typed = nullptr,
                const UndoState* before_override = nullptr)
      : widget(widget), kind(kind), active(!widget.in_edit_scope) {
    if (!active)
      return;
    widget.in_edit_scope = true;
    epoch = widget.undo_epoch;
    before = before_override ? *before_override : widget.CaptureUndoState();
    // An edit of its own supersedes a composition that never got committed.
    if (!before_override)
      widget.ime_edit_pending = false;
    // A typed space after a word ends the word's undo step.
    if (kind == EditKind::Typing && typed && !typed->empty() && IsAsciiSpace((*typed)[0]) && before.cursor > 0 &&
        (size_t)before.cursor <= before.value.size())
      word_boundary = !IsAsciiSpace(before.value[(size_t)before.cursor - 1]);
  }
  ~UserEditScope() {
    if (!active)
      return;
    widget.in_edit_scope = false;
    // Skip when nothing changed, or when the history was cleared meanwhile (a change listener replaced the text).
    if (epoch == widget.undo_epoch && widget.GetAttributeValue() != before.value)
      widget.RecordUserEdit(before, kind, word_boundary);
  }
  UserEditScope(const UserEditScope&) = delete;
  UserEditScope& operator=(const UserEditScope&) = delete;

private:
  WidgetTextInput& widget;
  EditKind kind;
  bool active;
  bool word_boundary = false;
  int epoch = 0;
  UndoState before;
};

WidgetTextInput::UndoState WidgetTextInput::CaptureUndoState() const {
  UndoState state;
  state.value = GetAttributeValue();
  state.cursor = absolute_cursor_index;
  state.selection_begin = selection_begin_index;
  state.selection_length = selection_length;
  return state;
}

void WidgetTextInput::ApplyUndoState(const UndoState& state) {
  {
    const HistorySuspend suspend(history_suspend);
    parent->SetAttribute("value", state.value);
  }

  const String& value = GetValue();
  const auto to_character = [&](int byte_index) {
    return StringUtilities::ConvertByteOffsetToCharacterOffset(value, Math::Clamp(byte_index, 0, (int)value.size()));
  };
  const int cursor = to_character(state.cursor);
  if (state.selection_length > 0) {
    const int begin = to_character(state.selection_begin);
    const int end = to_character(state.selection_begin + state.selection_length);
    // The caret sits at the end of the selection it was made towards.
    if (state.cursor <= state.selection_begin)
      SetSelectionRange(end, begin);
    else
      SetSelectionRange(begin, end);
  } else
    SetSelectionRange(cursor, cursor);
}

void WidgetTextInput::RecordUserEdit(const UndoState& before, EditKind kind, bool word_boundary) {
  const double now = GetSystemInterface()->GetElapsedTime();

  // Typing or deleting continues the previous step if it picks up where that one stopped, without a pause.
  const bool merge = kind != EditKind::Atomic && !word_boundary && edit_has_last && edit_last_kind == kind &&
                     !undo_stack.empty() && before.selection_length == 0 && before.cursor == edit_last_cursor &&
                     now - edit_last_time <= UNDO_TYPING_PAUSE;

  if (!merge) {
    undo_stack.push_back(before);
    if (undo_stack.size() > UNDO_HISTORY_LIMIT)
      undo_stack.erase(undo_stack.begin());
  }
  redo_stack.clear();

  edit_has_last = (kind != EditKind::Atomic);
  edit_last_kind = kind;
  edit_last_time = now;
  edit_last_cursor = absolute_cursor_index;
}

void WidgetTextInput::ClearUndoHistory() {
  undo_stack.clear();
  redo_stack.clear();
  edit_has_last = false;
  ime_edit_pending = false;
  ++undo_epoch;
}

void WidgetTextInput::Undo() {
  // An IME composition is not part of the history yet.
  if (undo_stack.empty() || IsComposing())
    return;

  redo_stack.push_back(CaptureUndoState());
  const UndoState state = std::move(undo_stack.back());
  undo_stack.pop_back();
  edit_has_last = false;

  ApplyUndoState(state);
  DispatchChangeEvent();
  ShowCursor(true);
}

void WidgetTextInput::Redo() {
  if (redo_stack.empty() || IsComposing())
    return;

  undo_stack.push_back(CaptureUndoState());
  if (undo_stack.size() > UNDO_HISTORY_LIMIT)
    undo_stack.erase(undo_stack.begin());
  const UndoState state = std::move(redo_stack.back());
  redo_stack.pop_back();
  edit_has_last = false;

  ApplyUndoState(state);
  DispatchChangeEvent();
  ShowCursor(true);
}

void WidgetTextInput::SetImeValue(const String& value) {
  // The first change of a composition remembers the state before it; the commit records the step.
  if (!ime_edit_pending) {
    ime_edit_before = CaptureUndoState();
    ime_edit_pending = true;
  }
  const HistorySuspend suspend(history_suspend);
  parent->SetValue(value);
}

void WidgetTextInput::CommitImeValue(const String& value) {
  const UndoState pending_before = ime_edit_before;
  const bool had_pending = ime_edit_pending;
  ime_edit_pending = false;

  UserEditScope edit(*this, EditKind::Atomic, nullptr, had_pending ? &pending_before : nullptr);
  {
    const HistorySuspend suspend(history_suspend);
    parent->SetValue(value);
  }
  // Listeners do not see the composition; the committed text reaches them like typed text.
  DispatchChangeEvent();
}

void WidgetTextInput::ProcessEvent(Event& event) {
  if (parent->IsDisabled())
    return;

  switch (event.GetId()) {
    case EventId::Keydown: {
      // While an IME composes, its keys edit the composition; acting on them here would also edit the committed text.
      if (IsComposing()) {
        event.StopPropagation();
        break;
      }

      Input::KeyIdentifier key_identifier = (Input::KeyIdentifier)event.GetParameter<int>("key_identifier", 0);
      bool numlock = event.GetParameter<int>("num_lock_key", 0) > 0;
      bool shift = event.GetParameter<int>("shift_key", 0) > 0;
      bool ctrl = event.GetParameter<int>("ctrl_key", 0) > 0;
      // The command key (macOS) is reported as meta; it triggers the same clipboard shortcuts as ctrl.
      bool command = ctrl || event.GetParameter<int>("meta_key", 0) > 0;
      bool alt = event.GetParameter<int>("alt_key", 0) > 0;
      bool selection_changed = false;
      bool out_of_bounds = false;

      switch (key_identifier) {
          // clang-format off
		case Input::KI_NUMPAD4: if (numlock) break; //-fallthrough
		case Input::KI_LEFT:    selection_changed = MoveCursorHorizontal(ctrl ? CursorMovement::PreviousWord : CursorMovement::Left, shift, out_of_bounds); break;

		case Input::KI_NUMPAD6: if (numlock) break; //-fallthrough
		case Input::KI_RIGHT:   selection_changed = MoveCursorHorizontal(ctrl ? CursorMovement::NextWord : CursorMovement::Right, shift, out_of_bounds); break;

		case Input::KI_NUMPAD8: if (numlock) break; //-fallthrough
		case Input::KI_UP:      selection_changed = MoveCursorVertical(-1, shift, out_of_bounds); break;

		case Input::KI_NUMPAD2: if (numlock) break; //-fallthrough
		case Input::KI_DOWN:    selection_changed = MoveCursorVertical(1, shift, out_of_bounds); break;

		case Input::KI_NUMPAD7: if (numlock) break; //-fallthrough
		case Input::KI_HOME:    selection_changed = MoveCursorHorizontal(ctrl ? CursorMovement::Begin : CursorMovement::BeginLine, shift, out_of_bounds); break;

		case Input::KI_NUMPAD1: if (numlock) break; //-fallthrough
		case Input::KI_END:     selection_changed = MoveCursorHorizontal(ctrl ? CursorMovement::End : CursorMovement::EndLine, shift, out_of_bounds); break;

		case Input::KI_NUMPAD9: if (numlock) break; //-fallthrough
		case Input::KI_PRIOR:   selection_changed = MoveCursorVertical(-int(internal_dimensions.y / GetLineHeight()) + 1, shift, out_of_bounds); break;

		case Input::KI_NUMPAD3: if (numlock) break; //-fallthrough
		case Input::KI_NEXT:    selection_changed = MoveCursorVertical(int(internal_dimensions.y / GetLineHeight()) - 1, shift, out_of_bounds); break;

		case Input::KI_BACK:
		{
			CursorMovement direction = (ctrl ? CursorMovement::PreviousWord : CursorMovement::Left);
			UserEditScope edit(*this, ctrl ? EditKind::Atomic : EditKind::Deleting);
			DeleteCharacters(direction);
			ShowCursor(true);
		}
		break;

		case Input::KI_DECIMAL:	if (numlock) break; //-fallthrough
		case Input::KI_DELETE:
		{
			CursorMovement direction = (ctrl ? CursorMovement::NextWord : CursorMovement::Right);
			UserEditScope edit(*this, ctrl ? EditKind::Atomic : EditKind::Deleting);
			DeleteCharacters(direction);
			ShowCursor(true);
		}
		break;
          // clang-format on

        case Input::KI_NUMPADENTER:
        case Input::KI_RETURN: {
          LineBreak();
        } break;

        case Input::KI_A: {
          if (command && !alt)
            Select();
        } break;

        case Input::KI_C: {
          if (command && selection_length > 0)
            CopySelection();
        } break;

        case Input::KI_X: {
          if (command && selection_length > 0) {
            CopySelection();
            UserEditScope edit(*this, EditKind::Atomic);
            DeleteSelection();
            DispatchChangeEvent();
            ShowCursor(true);
          }
        } break;

        case Input::KI_Z: {
          if (command && !alt) {
            if (shift)
              Redo();
            else
              Undo();
          }
        } break;

        case Input::KI_Y: {
          if (ctrl && !alt && !shift)
            Redo();
        } break;

        case Input::KI_V: {
          if (command && !alt) {
            String clipboard_text;
            GetSystemInterface()->GetClipboardText(clipboard_text);

            UserEditScope edit(*this, EditKind::Atomic);
            AddCharacters(clipboard_text);
            ShowCursor(true);
          }
        } break;

        // Ignore tabs so input fields can be navigated through with keys.
        case Input::KI_TAB:
          return;

        default:
          break;
      }

      if (shift || ctrl || !out_of_bounds || selection_changed)
        event.StopPropagation();
      if (selection_changed)
        FormatText();
    } break;

    case EventId::Textinput: {
      // Only process the text if no modifier keys are pressed.
      if (event.GetParameter<int>("ctrl_key", 0) == 0 && event.GetParameter<int>("alt_key", 0) == 0 &&
          event.GetParameter<int>("meta_key", 0) == 0) {
        String text = event.GetParameter("text", String{});
        UserEditScope edit(*this, text.find('\n') != String::npos ? EditKind::Atomic : EditKind::Typing, &text);
        AddCharacters(text);
      }

      ShowCursor(true);
      event.StopPropagation();
    } break;
    case EventId::Focus: {
      if (IsEventForWidget(event, parent)) {
        parent->SetPseudoClass("focus-visible", true);
        if (UpdateSelection(false))
          FormatText();
        ShowCursor(true, false);

        if (TextInputHandler* handler = GetTextInputHandler()) {
          // Lazily instance the text input context for this widget.
          if (!text_input_context)
            text_input_context = MakeUnique<WidgetTextInputContext>(handler, this, parent);

          handler->OnActivate(text_input_context.get());
        }
      }
    } break;
    case EventId::Blur: {
      if (IsEventForWidget(event, parent)) {
        // Focus moving straight to another text field keeps the on-screen keyboard: that field's focus takes it
        // over. Stopping text input here and starting it again there closed the keyboard on iPhone (TODO #84,
        // #100). A composition still in flight ends with the keyboard, so it cannot spill into the next field.
        Element* next_focus = static_cast<Element*>(event.GetParameter<void*>("next_focus", nullptr));
        const bool hand_over_keyboard = !IsComposing() && TakesTyping(next_focus);
        if (TextInputHandler* handler = GetTextInputHandler())
          handler->OnDeactivate(text_input_context.get());
        if (ClearSelection())
          FormatText();
        ShowCursor(false, false, hand_over_keyboard);
        if (hand_over_keyboard)
          keyboard_showed = false;
      }
    } break;
    case EventId::Drag:
      if (cancel_next_drag) {
        // We currently ignore drag events right after a double click. They would need to be handled
        // specially by selecting whole words at a time, which is not yet implemented.
        break;
      }
      if (IsEventForWidget(event, parent) && handle_drag != SelectionHandleSide::None) {
        Vector2f absolute_mouse_position =
            Vector2f(event.GetParameter<float>("mouse_x", 0), event.GetParameter<float>("mouse_y", 0));
        Vector2f mouse_position = absolute_mouse_position;
        mouse_position -= text_element->BoxModel().GetAbsoluteOffset();
        // text_element's absolute offset already moves with the scroll position: no scroll term here.

        const int cursor_line_index = CalculateLineIndex(mouse_position.y);
        const int cursor_character_index = CalculateCharacterIndex(cursor_line_index, mouse_position.x);
        SetCursorFromRelativeIndices(cursor_line_index, cursor_character_index);
        MoveCursorToCharacterBoundaries(false);

        if (UpdateSelection(true))
          FormatText();

        // Only the caret hides while a handle is dragged. Closing the keyboard here made the on-screen
        // keyboard, and the layout lifted above it, flap on every drag step.
        ShowCursor(false, true, true);
        UpdateTextLoupe(absolute_mouse_position);
        event.StopPropagation();
        break;
      }
      //-fallthrough
    case EventId::Mousedown: {
      if (IsEventForWidget(event, parent)) {
        Vector2f absolute_mouse_position =
            Vector2f(event.GetParameter<float>("mouse_x", 0), event.GetParameter<float>("mouse_y", 0));
        Vector2f mouse_position = absolute_mouse_position;

        if (selection_length > 0) {
          const SelectionHandleSide handle = HitTestSelectionHandle(absolute_mouse_position);
          if (handle != SelectionHandleSide::None) {
            handle_drag = handle;
            pointer_selecting = false;
            // A double click (or the menu's Select) leaves this set; grabbing a handle is a new gesture.
            cancel_next_drag = false;
            selection_anchor_index = (handle == SelectionHandleSide::Start) ? selection_begin_index + selection_length
                                                                            : selection_begin_index;
            // The press must keep propagating: the context only makes this element the drag target, and so
            // sends the Drag events that move the handle, for a press that was not stopped.
            UpdateTextLoupe(absolute_mouse_position);
            break;
          }
        }

        const int click_count = event.GetParameter<int>("click_count", 1);
        const bool touch = parent->GetContext() && parent->GetContext()->HasActiveTouch();
        touch_caret_pending = false;
        if (event == EventId::Mousedown && touch && click_count == 1) {
          // A finger only places the caret once it lifts as a tap (the Click below): it may still swipe to scroll.
          touch_caret_pending = true;
          break;
        }

        pointer_selecting = true;
        mouse_position -= text_element->BoxModel().GetAbsoluteOffset();

        if (event == EventId::Drag || event == EventId::Mousedown)
          ScrollForPointerDrag(mouse_position.y);

        const int cursor_line_index = CalculateLineIndex(mouse_position.y);
        const int cursor_character_index = CalculateCharacterIndex(cursor_line_index, mouse_position.x);

        SetCursorFromRelativeIndices(cursor_line_index, cursor_character_index);

        MoveCursorToCharacterBoundaries(false);
        UpdateCursorPosition(true);

        if (event == EventId::Mousedown && click_count >= 3) {
          ExpandSelectionToParagraph();
          ShowCursor(true, true);
          cancel_next_drag = true;
          break;
        }

        // A finger dragged through the text (after a hold) moves the caret, as on a phone; a selection is made by a
        // double tap or the menu and adjusted with the handles. A mouse drag selects.
        if (UpdateSelection((event == EventId::Drag && !touch) || event.GetParameter<int>("shift_key", 0) > 0))
          FormatText();

        const bool move_to_cursor = (event == EventId::Drag);
        ShowCursor(true, move_to_cursor);
        cancel_next_drag = false;

        if (event == EventId::Drag)
          UpdateTextLoupe(absolute_mouse_position);
      }
    } break;
    case EventId::Click: {
      if (IsEventForWidget(event, parent) && touch_caret_pending) {
        touch_caret_pending = false;
        const Vector2f mouse_position =
            Vector2f(event.GetParameter<float>("mouse_x", 0), event.GetParameter<float>("mouse_y", 0)) -
            text_element->BoxModel().GetAbsoluteOffset();
        const int cursor_line_index = CalculateLineIndex(mouse_position.y);
        SetCursorFromRelativeIndices(cursor_line_index, CalculateCharacterIndex(cursor_line_index, mouse_position.x));
        MoveCursorToCharacterBoundaries(false);
        UpdateCursorPosition(true);
        if (UpdateSelection(false))
          FormatText();
        ShowCursor(true, false);
      }
    } break;
    case EventId::Dblclick: {
      if (IsEventForWidget(event, parent)) {
        ExpandSelection();
        pointer_selecting = false;
        cancel_next_drag = true;
      }
    } break;
    // Dragend as well: the pointer may be released outside the field, where no Mouseup reaches it.
    case EventId::Dragend:
    case EventId::Mouseup: {
      if (IsEventForWidget(event, parent)) {
        ClearTextLoupeIfTouch();
        EndHandleDrag();
      }
    } break;

    default:
      break;
  }
}

bool WidgetTextInput::AddCharacters(String string) {
  SanitizeValue(string);

  if (selection_length > 0)
    DeleteSelection();

  if (max_length >= 0)
    ClampValue(string, Math::Max(max_length - GetLength(), 0));

  if (string.empty())
    return false;

  SnapIndicesToCharacters();
  String value = GetAttributeValue();
  const int attribute_insert_index =
      SnapToCharacterStart(value, DisplayIndexToAttributeIndex(absolute_cursor_index, value));
  UI_ASSERT(IsCharacterStart(value, attribute_insert_index));
  value.insert((size_t)attribute_insert_index, string);

  const int new_cursor_attribute_index =
      AttributeIndexToDisplayIndex(attribute_insert_index + (int)string.size(), value);
  absolute_cursor_index = new_cursor_attribute_index;
  {
    const HistorySuspend suspend(history_suspend);
    parent->SetAttribute("value", value);
  }

  if (UpdateSelection(false))
    FormatText();

  DispatchChangeEvent();
  return true;
}

bool WidgetTextInput::DeleteCharacters(CursorMovement direction) {
  bool out_of_bounds;
  // We set a selection of characters according to direction, and then delete it.
  // If we already have a selection, we delete that first.
  if (selection_length <= 0) {
    if (direction == CursorMovement::Left) {
      // Backspace: an emoji goes whole, a letter's marks one at a time (StringUtilities::SeekBackwardForBackspace).
      // No snap to a cluster boundary after it, which would take the whole cluster.
      const String& value = GetValue();
      const char* p_begin = value.data();
      const int cursor = Math::Min(absolute_cursor_index, (int)value.size());
      selection_anchor_index = cursor;
      absolute_cursor_index = int(StringUtilities::SeekBackwardForBackspace(p_begin + cursor, p_begin) - p_begin);
      UpdateCursorPosition(true);
      UpdateSelection(true);
    } else
      MoveCursorHorizontal(direction, true, out_of_bounds);
  }

  if (selection_length > 0) {
    DeleteSelection();
    DispatchChangeEvent();

    return true;
  }

  return false;
}

void WidgetTextInput::CopySelection() {
  const String& value = GetValue();
  const String snippet =
      value.substr(Math::Min((size_t)selection_begin_index, (size_t)value.size()), (size_t)selection_length);
  GetSystemInterface()->SetClipboardText(snippet);
}

bool WidgetTextInput::MoveCursorHorizontal(CursorMovement movement, bool select, bool& out_of_bounds) {
  out_of_bounds = false;

  const String& value = GetValue();

  int cursor_line_index = 0, cursor_character_index = 0;
  GetRelativeCursorIndices(cursor_line_index, cursor_character_index);

  // By default the cursor wraps down when located on softbreaks. This may be overridden by setting the cursor using relative indices.
  cursor_wrap_down = true;

  // Whether to seek forward or back to align to utf8 boundaries later.
  bool seek_forward = false;

  switch (movement) {
    case CursorMovement::Begin:
      absolute_cursor_index = 0;
      break;
    case CursorMovement::BeginLine:
      SetCursorFromRelativeIndices(cursor_line_index, 0);
      break;
    case CursorMovement::PreviousWord: {
      // First skip whitespace, then skip all characters of the same class as the first non-whitespace character.
      CharacterClass skip_character_class = CharacterClass::Whitespace;
      const char* p_rend = value.data();
      const char* p_rbegin = p_rend + absolute_cursor_index;
      const char* p = p_rbegin - 1;
      for (; p > p_rend; --p) {
        const CharacterClass character_class = GetCharacterClass(*p);
        if (character_class != skip_character_class) {
          if (skip_character_class == CharacterClass::Whitespace)
            skip_character_class = character_class;
          else
            break;
        }
      }
      if (p != p_rend)
        ++p;
      absolute_cursor_index += int(p - p_rbegin);
    } break;
    case CursorMovement::Left:
      if (!select && selection_length > 0)
        absolute_cursor_index = selection_begin_index;
      else {
        const char* boundary =
            StringUtilities::SeekBackwardGraphemeCluster(value.data() + absolute_cursor_index, value.data());
        absolute_cursor_index = int(boundary - value.data());
      }
      break;
    case CursorMovement::Right:
      seek_forward = true;
      if (!select && selection_length > 0)
        absolute_cursor_index = selection_begin_index + selection_length;
      else {
        const char* boundary = StringUtilities::SeekForwardGraphemeCluster(value.data() + absolute_cursor_index,
                                                                           value.data() + value.size());
        absolute_cursor_index = int(boundary - value.data());
      }
      break;
    case CursorMovement::NextWord: {
      // First skip all characters of the same class as the first character, then skip any whitespace.
      CharacterClass skip_character_class = CharacterClass::Undefined;
      const char* p_begin = value.data() + absolute_cursor_index;
      const char* p_end = value.data() + value.size();
      const char* p = p_begin;
      for (; p < p_end; ++p) {
        const CharacterClass character_class = GetCharacterClass(*p);
        if (skip_character_class == CharacterClass::Undefined)
          skip_character_class = character_class;

        if (character_class != skip_character_class) {
          if (character_class == CharacterClass::Whitespace)
            skip_character_class = CharacterClass::Whitespace;
          else
            break;
        }
      }
      absolute_cursor_index += int(p - p_begin);
    } break;
    case CursorMovement::EndLine:
      SetCursorFromRelativeIndices(cursor_line_index, lines[cursor_line_index].editable_length);
      break;
    case CursorMovement::End:
      absolute_cursor_index = (int)GetValue().size();
      break;
  }

  const int unclamped_absolute_cursor_index = absolute_cursor_index;
  absolute_cursor_index = Math::Clamp(absolute_cursor_index, 0, (int)GetValue().size());
  out_of_bounds = (unclamped_absolute_cursor_index != absolute_cursor_index);

  MoveCursorToCharacterBoundaries(seek_forward);
  UpdateCursorPosition(true);

  bool selection_changed = UpdateSelection(select);
  ShowCursor(true);

  return selection_changed;
}

bool WidgetTextInput::MoveCursorVertical(int distance, bool select, bool& out_of_bounds) {
  int cursor_line_index = 0, cursor_character_index = 0;
  out_of_bounds = false;
  GetRelativeCursorIndices(cursor_line_index, cursor_character_index);

  cursor_line_index += distance;

  if (cursor_line_index < 0) {
    out_of_bounds = true;
    cursor_line_index = 0;
    cursor_character_index = 0;
  } else if (cursor_line_index >= (int)lines.size()) {
    out_of_bounds = true;
    cursor_line_index = (int)lines.size() - 1;
    cursor_character_index = (int)lines[cursor_line_index].editable_length;
  } else
    cursor_character_index = CalculateCharacterIndex(cursor_line_index, ideal_cursor_position);

  SetCursorFromRelativeIndices(cursor_line_index, cursor_character_index);

  MoveCursorToCharacterBoundaries(false);
  UpdateCursorPosition(false);

  bool selection_changed = UpdateSelection(select);
  ShowCursor(true);

  return selection_changed;
}

void WidgetTextInput::MoveCursorToCharacterBoundaries(bool forward) {
  const String& value = GetValue();
  absolute_cursor_index = Math::Min(absolute_cursor_index, (int)value.size());

  const char* p_begin = value.data();
  const char* p_end = p_begin + value.size();
  const char* p_cursor = p_begin + absolute_cursor_index;

  // Step to the nearest grapheme cluster boundary in the direction given, so a cluster (an emoji sequence, a flag, a
  // letter and its marks, an Indic conjunct, CR LF) is never split. The text's two ends are boundaries.
  const auto is_boundary = [&](const char* q) {
    const bool code_point_start = q == p_begin || q == p_end || (*q & 0b1100'0000) != 0b1000'0000;
    return code_point_start && StringUtilities::IsGraphemeClusterBoundary(p_begin, q, p_end);
  };
  const char* p = p_cursor;
  while (!is_boundary(p))
    p += forward ? 1 : -1;
  absolute_cursor_index = int(p - p_begin);
}

void WidgetTextInput::ExpandSelection() {
  const String& value = GetValue();
  const char* const p_begin = value.data();
  const char* const p_end = p_begin + value.size();
  const char* const p_index = p_begin + absolute_cursor_index;

  // The first character encountered defines the character class to expand.
  CharacterClass expanding_character_class = CharacterClass::Undefined;

  auto character_is_wrong_type = [&expanding_character_class](const char* p) -> bool {
    const CharacterClass character_class = GetCharacterClass(*p);
    if (expanding_character_class == CharacterClass::Undefined)
      expanding_character_class = character_class;
    else if (character_class != expanding_character_class)
      return true;
    return false;
  };

  auto search_left = [&]() -> const char* {
    const char* p = p_index;
    for (; p > p_begin; p--)
      if (character_is_wrong_type(p - 1))
        break;
    return p;
  };
  auto search_right = [&]() -> const char* {
    const char* p = p_index;
    for (; p < p_end; p++)
      if (character_is_wrong_type(p))
        break;
    return p;
  };

  const char* p_left = p_index;
  const char* p_right = p_index;

  if (ideal_cursor_position_to_the_right_of_cursor) {
    p_right = search_right();
    p_left = search_left();
  } else {
    p_left = search_left();
    p_right = search_right();
  }

  cursor_wrap_down = true;
  absolute_cursor_index -= int(p_index - p_left);
  MoveCursorToCharacterBoundaries(false);
  bool selection_changed = UpdateSelection(false);

  absolute_cursor_index += int(p_right - p_left);
  MoveCursorToCharacterBoundaries(true);
  selection_changed |= UpdateSelection(true);

  if (selection_changed)
    FormatText();

  UpdateCursorPosition(true);
}

void WidgetTextInput::ExpandSelectionToParagraph() {
  const String& value = GetValue();
  const char* const p_begin = value.data();
  const char* const p_end = p_begin + value.size();
  const char* const p_index = p_begin + absolute_cursor_index;

  const char* p_left = p_begin;
  for (const char* p = p_index; p > p_begin;) {
    --p;
    if (p + 1 < p_end && p[0] == '\n' && p[1] == '\n') {
      p_left = p + 2;
      break;
    }
  }

  const char* p_right = p_end;
  for (const char* p = p_index; p < p_end; ++p) {
    if (p + 1 < p_end && p[0] == '\n' && p[1] == '\n') {
      p_right = p;
      break;
    }
  }

  cursor_wrap_down = true;
  absolute_cursor_index -= int(p_index - p_left);
  MoveCursorToCharacterBoundaries(false);
  bool selection_changed = UpdateSelection(false);

  absolute_cursor_index += int(p_right - p_left);
  MoveCursorToCharacterBoundaries(true);
  selection_changed |= UpdateSelection(true);

  if (selection_changed)
    FormatText();

  UpdateCursorPosition(true);
}

void WidgetTextInput::ScrollForPointerDrag(float content_y) {
  const float available_height = GetAvailableHeight();
  if (available_height <= 0.f)
    return;

  float edge_margin = 12.f;
  if (Context* context = parent->GetContext())
    edge_margin *= context->GetDensityIndependentPixelRatio();

  const float scroll_top = parent->Scroll().GetScrollTop();
  const float max_scroll = Math::Max(0.f, parent->Scroll().GetScrollHeight() - available_height);

  if (content_y < scroll_top + edge_margin)
    parent->Scroll().SetScrollTop(Math::Max(0.f, scroll_top - edge_margin));
  else if (content_y > scroll_top + available_height - edge_margin)
    parent->Scroll().SetScrollTop(Math::Min(max_scroll, scroll_top + edge_margin));
}

const String& WidgetTextInput::GetValue() const {
  return text_element->GetText();
}

String WidgetTextInput::GetAttributeValue() const {
  return parent->GetAttribute("value", String());
}

void WidgetTextInput::GetRelativeCursorIndices(int& out_cursor_line_index, int& out_cursor_character_index) const {
  int line_begin = 0;

  for (size_t i = 0; i < lines.size(); i++) {
    const int cursor_relative_line_end = absolute_cursor_index - (line_begin + lines[i].editable_length);

    // Test if the absolute index is located on the editable part of this line, otherwise we wrap down to the next line. We may have additional
    // characters after the editable length, such as the newline character '\n'. We also wrap down if the cursor is located to the right of any
    // such characters.
    if (cursor_relative_line_end <= 0) {
      const bool soft_wrapped_line = (lines[i].editable_length == lines[i].size);

      // If we are located exactly on a soft break (due to word wrapping) then the cursor wrap state determines whether or not we wrap down.
      if (cursor_relative_line_end == 0 && soft_wrapped_line && cursor_wrap_down && (int)i + 1 < (int)lines.size()) {
        out_cursor_line_index = (int)i + 1;
        out_cursor_character_index = 0;
      } else {
        out_cursor_line_index = (int)i;
        out_cursor_character_index = Math::Max(absolute_cursor_index - line_begin, 0);
      }
      return;
    }

    line_begin += lines[i].size;
  }

  // We shouldn't ever get here; this means we actually couldn't find where the absolute cursor said it was. So we'll
  // just set the relative cursors to the very end of the text field.
  out_cursor_line_index = (int)lines.size() - 1;
  out_cursor_character_index = lines[out_cursor_line_index].editable_length;
}

void WidgetTextInput::SetCursorFromRelativeIndices(int cursor_line_index, int cursor_character_index) {
  UI_ASSERT(cursor_line_index < (int)lines.size())

  absolute_cursor_index = cursor_character_index;

  for (int i = 0; i < cursor_line_index; i++)
    absolute_cursor_index += lines[i].size;
  absolute_cursor_index = SnapToCharacterStart(GetValue(), absolute_cursor_index);

  // Only wrap down if we're not located at the end of the line.
  cursor_wrap_down = (cursor_character_index < lines[cursor_line_index].editable_length);
}

int WidgetTextInput::CalculateLineIndex(float position) const {
  const float top_to_baseline = GetTopToBaseline();
  const float line_height = GetLineHeight();
  int line_index = 0;
  if (position > top_to_baseline - line_height * 0.5f)
    line_index = int((position - top_to_baseline + line_height * 0.5f) / line_height);
  return Math::Clamp(line_index, 0, (int)(lines.size() - 1));
}

float WidgetTextInput::GetAlignmentSpecificTextOffset(const Line& line) const {
  // Callback to avoid expensive calculation in the cases where it is not needed.
  auto RemainingWidth = [this](StringView editable_line_string) {
    const float total_width = (float)ElementUtilities::GetStringWidth(text_element, editable_line_string);
    return GetAvailableWidth() - total_width;
  };

  const String& value = GetValue();
  StringView editable_line_string(value, line.value_offset, line.editable_length);

  switch (parent->GetComputedValues().text_align()) {
    case Style::TextAlign::Left:
      return 0;
    case Style::TextAlign::Right: {
      // For right alignment with soft-wrapped newlines, remove up to a single space to align the last word to the right edge.
      const bool is_last_line = (line.value_offset + line.size == (int)value.size());
      const bool is_soft_wrapped = (!is_last_line && line.editable_length == line.size);
      if (is_soft_wrapped && !editable_line_string.empty() && *(editable_line_string.end() - 1) == ' ') {
        editable_line_string = StringView(editable_line_string.begin(), editable_line_string.end() - 1);
      }
      return Math::Max(0.0f, RemainingWidth(editable_line_string));
    }
    case Style::TextAlign::Center:
      return Math::Max(0.0f, 0.5f * RemainingWidth(editable_line_string));
    case Style::TextAlign::Justify:
      return 0;
  }
  return 0;
}

int WidgetTextInput::CalculateCharacterIndex(int line_index, float position) {
  int prev_offset = 0;
  float prev_line_width = 0;

  ideal_cursor_position_to_the_right_of_cursor = true;

  const Line& line = lines[line_index];
  const char* p_begin = GetValue().data() + line.value_offset;
  const char* p_end = p_begin + line.editable_length;

  position -= GetAlignmentSpecificTextOffset(line);

  for (auto it = StringIteratorU8(p_begin, p_begin, p_end); it;) {
    ++it;
    const int offset = (int)it.offset();

    const float line_width =
        (float)ElementUtilities::GetStringWidth(text_element, StringView(p_begin, p_begin + offset));
    if (line_width > position) {
      if (position - prev_line_width < line_width - position) {
        return prev_offset;
      } else {
        ideal_cursor_position_to_the_right_of_cursor = false;
        return offset;
      }
    }

    prev_line_width = line_width;
    prev_offset = offset;
  }

  return prev_offset;
}

void WidgetTextInput::ShowCursor(bool show, bool move_to_cursor, bool keep_keyboard) {
  if (show) {
    cursor_visible = true;
    cursor_timer = CURSOR_BLINK_TIME;
    last_update_time = GetSystemInterface()->GetElapsedTime();

    // Shift the cursor into view.
    if (move_to_cursor) {
      float minimum_scroll_top =
          Math::Min((cursor_position.y + cursor_size.y) - GetAvailableHeight(), cursor_position.y);
      if (parent->Scroll().GetScrollTop() < minimum_scroll_top)
        parent->Scroll().SetScrollTop(minimum_scroll_top);
      else if (parent->Scroll().GetScrollTop() > cursor_position.y)
        parent->Scroll().SetScrollTop(cursor_position.y);

      const bool word_wrap = parent->GetComputedValues().white_space() == Style::WhiteSpace::Prewrap;
      float minimum_scroll_left =
          Math::Min((cursor_position.x + cursor_size.x) - GetAvailableWidth(), cursor_position.x);
      if (word_wrap)
        parent->Scroll().SetScrollLeft(0.f);
      else if (parent->Scroll().GetScrollLeft() < minimum_scroll_left)
        parent->Scroll().SetScrollLeft(minimum_scroll_left);
      else if (parent->Scroll().GetScrollLeft() > cursor_position.x)
        parent->Scroll().SetScrollLeft(cursor_position.x);
    }

    SetKeyboardActive(true);
    keyboard_showed = true;
  } else {
    cursor_visible = false;
    cursor_timer = -1;
    last_update_time = 0;
    if (keyboard_showed && !keep_keyboard) {
      SetKeyboardActive(false);
      keyboard_showed = false;
    }
  }
}

void WidgetTextInput::FormatElement() {
  using namespace Style;
  ElementScroll& scroll = parent->Scroll();
  float width = parent->BoxModel().GetBox().GetSize(BoxArea::Padding).x;

  const Overflow x_overflow_property = parent->GetComputedValues().overflow_x();
  const Overflow y_overflow_property = parent->GetComputedValues().overflow_y();
  const bool word_wrap = (parent->GetComputedValues().white_space() == WhiteSpace::Prewrap);

  if (x_overflow_property == Overflow::Scroll)
    scroll.EnableScrollbar(ElementScroll::HORIZONTAL, width);
  else
    scroll.DisableScrollbar(ElementScroll::HORIZONTAL);

  if (y_overflow_property == Overflow::Scroll)
    scroll.EnableScrollbar(ElementScroll::VERTICAL, width);
  else
    scroll.DisableScrollbar(ElementScroll::VERTICAL);

  // If the formatting produces scrollbars we need to format again later, this constraint enables early exit for the first formatting round.
  const float formatting_height_constraint = (y_overflow_property == Overflow::Auto ? GetAvailableHeight() : FLT_MAX);

  // Format the text and determine its total area.
  Vector2f content_area = FormatText(formatting_height_constraint);

  // If we're set to automatically generate horizontal scrollbars, check for that now.
  if (!word_wrap && x_overflow_property == Overflow::Auto && content_area.x > GetAvailableWidth() + OVERFLOW_TOLERANCE)
    scroll.EnableScrollbar(ElementScroll::HORIZONTAL, width);

  // Now check for vertical overflow. If we do turn on the scrollbar, this will cause a reflow.
  if (y_overflow_property == Overflow::Auto && content_area.y > GetAvailableHeight() + OVERFLOW_TOLERANCE) {
    scroll.EnableScrollbar(ElementScroll::VERTICAL, width);
    content_area = FormatText();

    if (!word_wrap && x_overflow_property == Overflow::Auto &&
        content_area.x > GetAvailableWidth() + OVERFLOW_TOLERANCE)
      scroll.EnableScrollbar(ElementScroll::HORIZONTAL, width);
  }

  // For text elements, make the content and padding on all sides reachable by scrolling.
  const Vector2f padding_size = parent->BoxModel().GetBox().GetFrameSize(BoxArea::Padding);
  parent->SetScrollableOverflowRectangle(content_area + padding_size, true);
  scroll.FormatScrollbars();
}

Vector2f WidgetTextInput::FormatText(float height_constraint) {
  Vector2f content_area(0, 0);

  const FontFaceHandle font_handle = parent->GetFontFaceHandle();
  if (!font_handle)
    return content_area;

  const FontMetrics& font_metrics = GetFontEngineInterface()->GetFontMetrics(font_handle);

  // Clear the old lines, and all the lines in the text elements.
  lines.clear();
  text_element->ClearLines();
  selected_text_element->ClearLines();

  // Determine the line-height of the text element.
  const float line_height = GetLineHeight();

  const float half_leading = 0.5f * (line_height - (font_metrics.ascent + font_metrics.descent));
  const float top_to_baseline = font_metrics.ascent + half_leading;

  // When the selection contains endlines, we expand the selection area by this width.
  const int endline_font_width = int(0.4f * parent->GetComputedValues().font_size());

  const float available_width = GetAvailableWidth();
  int line_begin = 0;
  Vector2f line_position = {0, top_to_baseline};
  bool last_line = false;

  float max_selection_right_edge = 0;

  // Clear the selection background and IME composition geometry, and get the vertices and indices so the new geometry can be generated.
  Mesh selection_composition_mesh = selection_composition_geometry.Release(Geometry::ReleaseMode::ClearMesh);

  // Keep generating lines until all the text content is placed.
  do {
    const float maximum_line_width = available_width - cursor_size.x;
    if (maximum_line_width <= 0.f) {
      lines.push_back(Line{});
      break;
    }

    Line line = {};
    line.value_offset = line_begin;
    float line_width;
    String line_content;

    // Generate the next line.
    last_line = text_element->GenerateLine(line_content, line.size, line_width, line_begin, maximum_line_width, 0,
                                           false, false, false);

    // Check if the editable length needs to be truncated to dodge a trailing endline.
    line.editable_length = (int)line_content.size();
    if (!line_content.empty() && line_content.back() == '\n')
      line.editable_length -= 1;

    // Include all spaces at the end of this line, if they were not included due to soft-wrapping in `GenerateLine`.
    // This helps prevent sudden shifts when whitespace wraps down to the next line.
    {
      const String& text = GetValue();
      size_t i_space_begin = size_t(line_begin + line.editable_length);
      size_t i_space_end = Math::Min(text.find_first_not_of(' ', i_space_begin), text.size());
      size_t count = i_space_end - i_space_begin;
      if (count > 0) {
        line_content.append(count, ' ');
        line_width += ElementUtilities::GetStringWidth(text_element, " ") * (int)count;
        line.editable_length += (int)count;
        line.size += (int)count;
        // Consume the hard wrap if we have one on this line, so that it doesn't make its own, empty line.
        if (text[i_space_end] == '\n')
          line.size += 1;
        // If the spaces extend all the way to the end, we have consumed all the lines.
        if (i_space_end == text.size())
          last_line = true;
      }
    }

    // Now that we have the string of characters appearing on the new line, we split it into
    // three parts; the unselected text appearing before any selected text on the line, the
    // selected text on the line, and any unselected text after the selection.
    StringView pre_selection, selection, post_selection;
    GetLineSelection(pre_selection, selection, post_selection, line_content, line_begin);

    // The pre-selected text is placed, if there is any (if the selection starts on or before
    // the beginning of this line, then this will be empty).
    if (!pre_selection.empty()) {
      const int width = ElementUtilities::GetStringWidth(text_element, pre_selection);
      text_element->AddLine(line_position + Vector2f{GetAlignmentSpecificTextOffset(line), 0}, String(pre_selection));
      line_position.x += width;
    }

    // Return the extra kerning that would result in joining two strings.
    auto GetKerningBetween = [this](StringView left, StringView right) -> float {
      if (left.empty() || right.empty())
        return 0.0f;
      // We could join the whole string, and compare the result of the joined width to the individual widths of each string. Instead, we take
      // the two neighboring characters from each string and compare the string width with and without kerning, which should be much faster.
      const Character left_back =
          StringUtilities::ToCharacter(StringUtilities::SeekBackwardUTF8(left.end() - 1, left.begin()), left.end());
      const StringView right_front_u8 =
          StringView(right.begin(), StringUtilities::SeekForwardUTF8(right.begin() + 1, right.end()));
      const int width_kerning = ElementUtilities::GetStringWidth(text_element, right_front_u8, left_back);
      const int width_no_kerning = ElementUtilities::GetStringWidth(text_element, right_front_u8, Character::Null);
      return float(width_kerning - width_no_kerning);
    };

    // If there is any selected text on this line, place it in the selected text element and
    // generate the geometry for its background.
    if (!selection.empty()) {
      line_position.x += GetKerningBetween(pre_selection, selection);

      const int selection_width = ElementUtilities::GetStringWidth(selected_text_element, selection);
      const bool selection_contains_endline =
          (selection_begin_index + selection_length > line_begin + line.editable_length);
      const Vector2f selection_size = {float(selection_width + (selection_contains_endline ? endline_font_width : 0)),
                                       line_height};
      const Vector2f aligned_position = line_position + Vector2f{GetAlignmentSpecificTextOffset(line), 0};

      AppendSelectionQuad(selection_composition_mesh, aligned_position - Vector2f(0, top_to_baseline), selection_size,
                          selection_colour);
      selected_text_element->AddLine(aligned_position, String(selection));

      max_selection_right_edge = Math::Max(max_selection_right_edge, aligned_position.x + selection_size.x);
      line_position.x += selection_width;
    }

    // If there is any unselected text after the selection on this line, place it in the
    // standard text element after the selected text.
    if (!post_selection.empty()) {
      line_position.x += GetKerningBetween(selection, post_selection);
      text_element->AddLine(line_position + Vector2f{GetAlignmentSpecificTextOffset(line), 0}, String(post_selection));
    }

    // We fetch the IME composition on the new line to highlight it.
    StringView ime_pre_composition, ime_composition;
    GetLineIMEComposition(ime_pre_composition, ime_composition, line_content, line_begin);

    // If there is any IME composition string on the line, create a segment for its underline.
    if (!ime_composition.empty()) {
      const bool composition_contains_endline = (ime_composition_end_index > line_begin + line.editable_length);
      const int composition_width = ElementUtilities::GetStringWidth(text_element, ime_composition);
      const Vector2f composition_position = {
          float(ElementUtilities::GetStringWidth(text_element, ime_pre_composition)) +
              GetAlignmentSpecificTextOffset(line),
          line_position.y - top_to_baseline + line_height - COMPOSITION_UNDERLINE_WIDTH,
      };
      Vector2f line_size = {float(composition_width + (composition_contains_endline ? endline_font_width : 0)),
                            COMPOSITION_UNDERLINE_WIDTH};

      MeshUtilities::GenerateLine(selection_composition_mesh, composition_position, line_size,
                                  parent->GetComputedValues().color().ToPremultiplied());
    }

    // Update variables for the next line.
    line_begin += line.size;
    line_position.x = 0;
    line_position.y += line_height;

    // Grow the content area width-wise if this line is the longest so far, and push the height out.
    content_area.x = Math::Max(content_area.x, line_width + cursor_size.x);
    content_area.y = line_position.y - top_to_baseline;

    // Finally, push the new line into our array of lines.
    lines.push_back(std::move(line));

  } while (!last_line && content_area.y <= height_constraint + OVERFLOW_TOLERANCE);

  // Clamp the cursor to a valid range.
  absolute_cursor_index = SnapToCharacterStart(GetValue(), absolute_cursor_index);

  selection_composition_geometry = parent->GetRenderManager()->MakeGeometry(std::move(selection_composition_mesh));

  // Overflow is automatically caught by any text overflowing the content area. However, sometimes it is possible that
  // the selection box extends beyond the text and outside the content area. This can even overflow the element
  // itself. In particular, when the selection includes newlines near the right edge. We don't want the selection box
  // to take part in the scrollable region of the element, which would be one way to ensure that it is always clipped.
  // Instead, we here detect such possible overflow manually and force the element to clip. This will clip any parts
  // of the selection box that is overflowing. Maybe in the future we'll have a better way to specify ink overflow and
  // have that automatically clipped.
  const bool new_ink_overflow = (max_selection_right_edge > available_width + parent->BoxModel().GetBox().GetEdge(
                                                                                  BoxArea::Padding, BoxEdge::Right));
  if (new_ink_overflow != ink_overflow) {
    ink_overflow = new_ink_overflow;
    parent->Style().SetProperty(PropertyId::Clip,
                                Property(ink_overflow ? Style::Clip::Type::Always : Style::Clip::Type::Auto));
  }

  UpdateSelectionHandleGeometry();

  return content_area;
}

void WidgetTextInput::GenerateCursor() {
  // `caret-width` (inherited, 1dp by default), in whole pixels and at least one.
  float caret_width = ElementUtilities::GetDensityIndependentPixelRatio(text_element);
  if (const Property* property = parent->GetProperty(PropertyId::CaretWidth))
    caret_width = parent->ResolveLength(property->GetNumericValue());
  cursor_size.x = Math::Max(1.f, Math::Round(caret_width));
  cursor_size.y = GetLineHeight();

  Colourb color = parent->GetComputedValues().color();

  if (const Property* property = parent->Style().GetProperty(PropertyId::CaretColor)) {
    if (property->unit == Unit::COLOUR)
      color = property->Get<Colourb>();
  }

  Mesh mesh = cursor_geometry.Release(Geometry::ReleaseMode::ClearMesh);
  MeshUtilities::GenerateQuad(mesh, Vector2f(0, 0), cursor_size, color.ToPremultiplied());
  cursor_geometry = parent->GetRenderManager()->MakeGeometry(std::move(mesh));
}

void WidgetTextInput::ForceFormattingOnNextLayout() {
  force_formatting_on_next_layout = true;
}

void WidgetTextInput::UpdateCursorPosition(bool update_ideal_cursor_position) {
  if (text_element->GetFontFaceHandle() == 0 || lines.empty())
    return;

  int cursor_line_index = 0, cursor_character_index = 0;
  GetRelativeCursorIndices(cursor_line_index, cursor_character_index);

  const auto& line = lines[cursor_line_index];
  const int string_width_pre_cursor =
      ElementUtilities::GetStringWidth(text_element, StringView(GetValue(), line.value_offset, cursor_character_index));
  const float alignment_offset = GetAlignmentSpecificTextOffset(line);

  cursor_position = {
      (float)string_width_pre_cursor + alignment_offset,
      (float)cursor_line_index * GetLineHeight(),
  };

  const bool word_wrap = parent->GetComputedValues().white_space() == Style::WhiteSpace::Prewrap;
  if (word_wrap)
    cursor_position.x = Math::Min(cursor_position.x, GetAvailableWidth() - cursor_size.x);

  if (update_ideal_cursor_position)
    ideal_cursor_position = cursor_position.x;
}

bool WidgetTextInput::UpdateSelection(bool selecting) {
  const String& value = GetValue();
  absolute_cursor_index = SnapToCharacterStart(value, absolute_cursor_index);
  selection_anchor_index = SnapToCharacterStart(value, selection_anchor_index);

  bool selection_changed = false;
  if (!selecting) {
    selection_anchor_index = selection_begin_index = absolute_cursor_index;
    selection_changed = ClearSelection();
  } else {
    int new_begin_index;
    int new_end_index;

    if (absolute_cursor_index > selection_anchor_index) {
      new_begin_index = selection_anchor_index;
      new_end_index = absolute_cursor_index;
    } else {
      new_begin_index = absolute_cursor_index;
      new_end_index = selection_anchor_index;
    }

    if (new_begin_index != selection_begin_index || new_end_index - new_begin_index != selection_length) {
      selection_begin_index = new_begin_index;
      selection_length = new_end_index - new_begin_index;

      selection_changed = true;
    }
  }

  return selection_changed;
}

bool WidgetTextInput::ClearSelection() {
  if (selection_length > 0) {
    selection_length = 0;
    return true;
  }
  return false;
}

void WidgetTextInput::DeleteSelection() {
  if (selection_length > 0) {
    SnapIndicesToCharacters();
    String new_value = GetAttributeValue();
    const int selection_begin_index_attribute =
        SnapToCharacterStart(new_value, DisplayIndexToAttributeIndex(selection_begin_index, new_value));
    const int selection_end_index_attribute = SnapToCharacterStart(
        new_value, DisplayIndexToAttributeIndex(selection_begin_index + selection_length, new_value));
    UI_ASSERT(selection_end_index_attribute >= selection_begin_index_attribute);
    UI_ASSERT(IsCharacterStart(new_value, selection_begin_index_attribute) &&
              IsCharacterStart(new_value, selection_end_index_attribute));

    const size_t selection_begin = std::min((size_t)selection_begin_index_attribute, (size_t)new_value.size());
    const size_t attribute_selection_length = size_t(selection_end_index_attribute - selection_begin_index_attribute);
    new_value.erase(selection_begin, (size_t)attribute_selection_length);

    // Move the cursor to the beginning of the old selection.
    absolute_cursor_index = selection_begin_index;

    {
      const HistorySuspend suspend(history_suspend);
      GetElement()->SetAttribute("value", new_value);
    }

    // Erase our record of the selection.
    if (UpdateSelection(false))
      FormatText();
  }
}

void WidgetTextInput::GetLineSelection(StringView& pre_selection, StringView& selection, StringView& post_selection,
                                       const String& line, int line_begin) const {
  const int selection_end = selection_begin_index + selection_length;
  if (selection_length <= 0 || selection_end < line_begin || selection_begin_index > line_begin + (int)line.size()) {
    pre_selection = line;
    return;
  }

  const int line_length = (int)line.size();
  using namespace Math;

  // Split the line up into its three parts, depending on the size and placement of the selection.
  pre_selection = StringView(line, 0, Max(0, selection_begin_index - line_begin));
  selection = StringView(line, Clamp(selection_begin_index - line_begin, 0, line_length),
                         Max(0, selection_length + Min(0, selection_begin_index - line_begin)));
  post_selection = StringView(line, Clamp(selection_end - line_begin, 0, line_length));
}

void WidgetTextInput::GetLineIMEComposition(StringView& pre_composition, StringView& ime_composition,
                                            const String& line, int line_begin) const {
  const int composition_length = ime_composition_end_index - ime_composition_begin_index;

  // Check if the line has any text in the IME composition range at all.
  if (composition_length <= 0 || ime_composition_end_index < line_begin ||
      ime_composition_begin_index > line_begin + (int)line.size()) {
    pre_composition = line;
    return;
  }

  const int line_length = (int)line.size();

  pre_composition = StringView(line, 0, Math::Max(0, ime_composition_begin_index - line_begin));
  ime_composition =
      StringView(line, Math::Clamp(ime_composition_begin_index - line_begin, 0, line_length),
                 Math::Max(0, composition_length + Math::Min(0, ime_composition_begin_index - line_begin)));
}

void WidgetTextInput::SetKeyboardActive(bool active) {
  if (SystemInterface* system = GetSystemInterface()) {
    if (active) {
      // Activate the keyboard and submit the cursor position and line height to enable clients to adjust the input method editor (IME).
      const Vector2f element_offset = parent->BoxModel().GetAbsoluteOffset() -
                                      Vector2f{parent->Scroll().GetScrollLeft(), parent->Scroll().GetScrollTop()};
      const Vector2f absolute_cursor_position = element_offset + cursor_position;
      system->ActivateKeyboard(absolute_cursor_position, cursor_size.y, GetKeyboardType());
    } else {
      system->DeactivateKeyboard();
    }
  }
}

float WidgetTextInput::GetLineHeight() const {
  return Math::Round(parent->GetLineHeight());
}

float WidgetTextInput::GetTopToBaseline() const {
  const FontFaceHandle font_handle = parent->GetFontFaceHandle();
  if (!font_handle)
    return 0.f;

  const FontMetrics& font_metrics = GetFontEngineInterface()->GetFontMetrics(font_handle);
  const float line_height = GetLineHeight();
  const float half_leading = 0.5f * (line_height - (font_metrics.ascent + font_metrics.descent));
  return font_metrics.ascent + half_leading;
}

float WidgetTextInput::GetAvailableWidth() const {
  return parent->GetClientWidth() - parent->BoxModel().GetBox().GetFrameSize(BoxArea::Padding).x;
}

float WidgetTextInput::GetAvailableHeight() const {
  return parent->GetClientHeight() - parent->BoxModel().GetBox().GetFrameSize(BoxArea::Padding).y;
}

Vector2f WidgetTextInput::GetAbsolutePositionForByteIndex(int byte_index, const bool at_next_line_start) const {
  if (lines.empty() || text_element->GetFontFaceHandle() == 0) {
    Vector2f text_translation = parent->BoxModel().GetAbsoluteOffset() -
                                Vector2f(parent->Scroll().GetScrollLeft(), parent->Scroll().GetScrollTop());
    return text_translation;
  }

  byte_index = Math::Clamp(byte_index, 0, (int)GetValue().size());

  for (size_t i = 0; i < lines.size(); ++i) {
    const Line& line = lines[i];
    if (byte_index < line.value_offset || byte_index > line.value_offset + line.size)
      continue;
    if (at_next_line_start && byte_index == line.value_offset + line.size && i + 1 < lines.size())
      continue;

    const int character_index = byte_index - line.value_offset;
    const float string_width = float(
        ElementUtilities::GetStringWidth(text_element, StringView(GetValue(), line.value_offset, character_index)));
    const float alignment_offset = GetAlignmentSpecificTextOffset(line);

    Vector2f text_translation = parent->BoxModel().GetAbsoluteOffset() -
                                Vector2f(parent->Scroll().GetScrollLeft(), parent->Scroll().GetScrollTop());
    return text_translation + Vector2f(string_width + alignment_offset, float(i) * GetLineHeight());
  }

  Vector2f text_translation = parent->BoxModel().GetAbsoluteOffset() -
                              Vector2f(parent->Scroll().GetScrollLeft(), parent->Scroll().GetScrollTop());
  return text_translation + Vector2f(0.f, float(lines.size() - 1) * GetLineHeight());
}

WidgetTextInput::SelectionHandleSide WidgetTextInput::HitTestSelectionHandle(Vector2f absolute_position) const {
  if (selection_length <= 0)
    return SelectionHandleSide::None;

  const float dp_ratio = parent->GetContext() ? parent->GetContext()->GetDensityIndependentPixelRatio() : 1.f;
  const float hit_radius = 28.f * dp_ratio;

  const float line_height = GetLineHeight();
  const Vector2f start_knob = SelectionHandleKnobCentre(GetAbsolutePositionForByteIndex(selection_begin_index, true),
                                                        line_height, true, dp_ratio);
  const Vector2f end_knob = SelectionHandleKnobCentre(
      GetAbsolutePositionForByteIndex(selection_begin_index + selection_length), line_height, false, dp_ratio);

  if ((absolute_position - start_knob).Magnitude() <= hit_radius)
    return SelectionHandleSide::Start;
  if ((absolute_position - end_knob).Magnitude() <= hit_radius)
    return SelectionHandleSide::End;
  return SelectionHandleSide::None;
}

void WidgetTextInput::ClearSelectionHandleGeometry() {
  handle_start_geometry = {};
  handle_end_geometry = {};
}

void WidgetTextInput::UpdateSelectionHandleGeometry() {
  RenderManager* render_manager = parent->GetRenderManager();
  if (!render_manager)
    return;

  if (selection_length <= 0) {
    ClearSelectionHandleGeometry();
    return;
  }

  const float dp_ratio = parent->GetContext() ? parent->GetContext()->GetDensityIndependentPixelRatio() : 1.f;
  const ColourbPremultiplied fill = SelectionHandleColour(selection_colour);

  const Vector2f start_abs = GetAbsolutePositionForByteIndex(selection_begin_index, true);
  const Vector2f end_abs = GetAbsolutePositionForByteIndex(selection_begin_index + selection_length);

  const float line_height = GetLineHeight();
  Mesh start_mesh = handle_start_geometry.Release(Geometry::ReleaseMode::ClearMesh);
  BuildSelectionHandleGeometry(start_abs, line_height, true, dp_ratio, fill, start_mesh);
  if (!start_mesh.indices.empty())
    handle_start_geometry = render_manager->MakeGeometry(std::move(start_mesh));

  Mesh end_mesh = handle_end_geometry.Release(Geometry::ReleaseMode::ClearMesh);
  BuildSelectionHandleGeometry(end_abs, line_height, false, dp_ratio, fill, end_mesh);
  if (!end_mesh.indices.empty())
    handle_end_geometry = render_manager->MakeGeometry(std::move(end_mesh));
}

void WidgetTextInput::UpdateTextLoupe(Vector2f absolute_position) {
  Context* context = parent->GetContext();
  if (!context || !context->HasActiveTouch())
    return;

  if (pointer_selecting || handle_drag != SelectionHandleSide::None) {
    // Magnify the caret's line, not whatever is under the finger: the finger is usually below the text.
    const Vector2f element_offset = parent->BoxModel().GetAbsoluteOffset() -
                                    Vector2f{parent->Scroll().GetScrollLeft(), parent->Scroll().GetScrollTop()};
    const Vector2f caret_centre = element_offset + cursor_position + Vector2f(0.f, cursor_size.y * 0.5f);
    context->SetTextLoupeFromWidget(true, caret_centre);
    (void)absolute_position;
  }
}

void WidgetTextInput::ClearTextLoupeIfTouch() {
  Context* context = parent->GetContext();
  if (context && context->HasActiveTouch())
    context->SetTextLoupeFromWidget(false, {});
}

void WidgetTextInput::EndHandleDrag() {
  handle_drag = SelectionHandleSide::None;
  pointer_selecting = false;
  ClearTextLoupeIfTouch();
  UpdateSelectionHandleGeometry();
}

} // namespace ui

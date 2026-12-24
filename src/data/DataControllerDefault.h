#pragma once

#include <ui/data/DataVariable.h>
#include <ui/dom/EventListener.h>
#include <ui/base/Header.h>
#include <ui/base/Types.h>
#include "DataController.h"

namespace ui {

class Element;
class DataModel;
class DataExpression;
using DataExpressionPtr = UniquePtr<DataExpression>;

class DataControllerValue : public DataController, private EventListener {
public:
  DataControllerValue(Element* element);
  ~DataControllerValue();

  bool Initialize(DataModel& model, Element* element, const String& expression, const String& modifier) override;

private:
  // Responds to 'Change' events.
  void ProcessEvent(Event& event) override;

  // Delete this.
  void Release() override;

  DataAddress address;
};

class DataControllerEvent final : public DataController, private EventListener {
public:
  DataControllerEvent(Element* element);
  ~DataControllerEvent();

  bool Initialize(DataModel& model, Element* element, const String& expression, const String& modifier) override;

protected:
  // Responds to the event type specified in the attribute modifier.
  void ProcessEvent(Event& event) override;

  // Delete this.
  void Release() override;

private:
  EventId id = EventId::Invalid;
  // Shared, so that ProcessEvent can keep it alive while it runs: a callback it calls may remove this element, and
  // with it this controller.
  SharedPtr<DataExpression> expression;
};

} // namespace ui

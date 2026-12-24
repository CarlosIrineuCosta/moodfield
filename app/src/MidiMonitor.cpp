#include "MidiMonitor.h"

using namespace juce;

MidiMonitor::MidiMonitor()
{
    rescan();
    connection = MidiDeviceListConnection::make ([this] { rescan(); });
}

MidiMonitor::~MidiMonitor()
{
    connection.reset();
    for (auto* port : ports)
        if (port->input != nullptr)
            port->input->stop();
}

void MidiMonitor::rescan()
{
    const auto devices = MidiInput::getAvailableDevices();
    std::vector<std::unique_ptr<Port>> closed;

    {
        const ScopedLock sl (lock);
        for (int i = ports.size(); --i >= 0;)
        {
            const auto& id = ports[i]->identifier;
            if (std::none_of (devices.begin(), devices.end(), [&] (const auto& d) { return d.identifier == id; }))
                closed.emplace_back (ports.removeAndReturn (i));
        }
        changed = true;
    }
    closed.clear(); // Closes the inputs without the lock, because closing waits for the MIDI thread.

    for (const auto& device : devices)
    {
        {
            const ScopedLock sl (lock);
            if (std::any_of (ports.begin(), ports.end(), [&] (auto* p) { return p->identifier == device.identifier && p->input != nullptr; }))
                continue;
        }

        auto input = MidiInput::openDevice (device.identifier, this);
        auto* opened = input.get();
        Logger::writeToLog ("MIDI input " + device.name + (opened != nullptr ? ": open" : ": did not open"));

        {
            const ScopedLock sl (lock);
            Port* port = nullptr;
            for (auto* p : ports)
                if (p->identifier == device.identifier)
                    port = p;
            if (port == nullptr)
                port = ports.add (new Port { device.name, device.identifier, nullptr, 0 });
            port->input = std::move (input);
        }

        if (opened != nullptr)
            opened->start();
    }
}

void MidiMonitor::handleIncomingMidiMessage (MidiInput* source, const MidiMessage& message)
{
    add (source->getIdentifier(), message);
}

void MidiMonitor::inject (const String& portName, const MidiMessage& message)
{
    {
        const ScopedLock sl (lock);
        if (std::none_of (ports.begin(), ports.end(), [&] (auto* p) { return p->identifier == portName; }))
            ports.add (new Port { portName, portName, nullptr, 0 });
    }
    add (portName, message);
}

void MidiMonitor::add (const String& identifier, const MidiMessage& message)
{
    // Clock and active sensing would hide everything else.
    if (message.isMidiClock() || message.isActiveSense())
        return;

    constexpr int maxBytes = 12;
    auto raw = String::toHexString (message.getRawData(), jmin (maxBytes, message.getRawDataSize())).toUpperCase();
    if (message.getRawDataSize() > maxBytes)
        raw << " ... (" << message.getRawDataSize() << " bytes)";

    const auto text = message.isController()
        ? "CC " + String (message.getControllerNumber()) + " = " + String (message.getControllerValue())
              + ", channel " + String (message.getChannel())
        : message.getDescription();

    const ScopedLock sl (lock);
    for (auto* port : ports)
    {
        if (port->identifier == identifier)
        {
            ++port->count;
            recent.push_front ({ port->name, text, raw });
            if (recent.size() > 8)
                recent.pop_back();
            changed = true;
            if (message.isController() && controllers.size() < 4096)
                controllers.push_back ({ port->name, message.getChannel(), message.getControllerNumber(), message.getControllerValue() });
            if (message.isNoteOnOrOff() && notes.size() < 4096)
                notes.push_back ({ port->name, message.getNoteNumber(), message.isNoteOn() });
        }
    }
}

std::vector<MidiMonitor::Controller> MidiMonitor::takeControllers()
{
    const ScopedLock sl (lock);
    return std::exchange (controllers, {});
}

std::vector<MidiMonitor::Note> MidiMonitor::takeNotes()
{
    const ScopedLock sl (lock);
    return std::exchange (notes, {});
}

var MidiMonitor::takeChanges (bool evenIfUnchanged)
{
    const ScopedLock sl (lock);
    if (! changed && ! evenIfUnchanged)
        return {};
    changed = false;

    Array<var> portList, messages;
    for (auto* port : ports)
    {
        auto* item = new DynamicObject();
        item->setProperty ("name", port->name);
        item->setProperty ("open", port->input != nullptr);
        item->setProperty ("count", port->count);
        portList.add (var (item));
    }
    for (const auto& entry : recent)
    {
        auto* item = new DynamicObject();
        item->setProperty ("port", entry.port);
        item->setProperty ("text", entry.text);
        item->setProperty ("raw", entry.raw);
        messages.add (var (item));
    }
    auto* root = new DynamicObject();
    root->setProperty ("ports", portList);
    root->setProperty ("recent", messages);
    return var (root);
}

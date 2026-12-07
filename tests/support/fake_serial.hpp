// Serial ports for tests: each open, and each line change, recorded in
// order ("open COM5 9600 2 dtr=1 rts=0", "COM5 rts=1"); names in `refuse`
// fail to open.
#pragma once

#include <memory>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "ardop/rig/serial_port.hpp"

namespace ardop::test {

struct FakeSerial {
    std::vector<std::string> events;
    std::set<std::string> refuse;
    int open = 0;  // ports open now

    struct Port final : rig::SerialPort {
        Port(FakeSerial& owner, std::string name) : owner_(owner), name_(std::move(name)) { ++owner_.open; }
        ~Port() override {
            --owner_.open;
            owner_.events.push_back("close " + name_);
        }
        Port(const Port&) = delete;
        Port& operator=(const Port&) = delete;
        bool setDtr(bool on) override {
            owner_.events.push_back(name_ + " dtr=" + (on ? "1" : "0"));
            return true;
        }
        bool setRts(bool on) override {
            owner_.events.push_back(name_ + " rts=" + (on ? "1" : "0"));
            return true;
        }

    private:
        FakeSerial& owner_;
        std::string name_;
    };

    rig::SerialOpener opener() {
        return [this](const std::string& name, const rig::SerialSettings& s,
                      std::string& error) -> std::unique_ptr<rig::SerialPort> {
            if (refuse.contains(name)) {
                error = "no such port";
                return nullptr;
            }
            events.push_back("open " + name + " " + std::to_string(s.baud) + " " + std::to_string(s.stopBits) +
                             " dtr=" + (s.dtr ? "1" : "0") + " rts=" + (s.rts ? "1" : "0"));
            return std::make_unique<Port>(*this, name);
        };
    }
    /// The events since the last take().
    std::vector<std::string> take() { return std::exchange(events, {}); }
};

}  // namespace ardop::test

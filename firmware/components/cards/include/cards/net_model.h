#pragma once
#include <cstdint>

#include "cards/model.h"

namespace cards {

// WiFi, as the screens see it.
enum class NetState : uint8_t {
  Off,
  On,       // the radio is on with no network joined: after looking for networks, say
  Joining,
  Joined,
};

struct NetStatus {
  NetState state = NetState::Off;
  char ssid[33] = "";   // the network being joined, or joined
  int rssi = 0;         // signal in dBm, when joined
  char saved[33] = "";  // the network remembered from last time, "" when none
};

struct Network {
  char ssid[33] = "";
  int8_t rssi = 0;
  bool open = false;  // no password needed
};

constexpr int kMaxNetworks = 12;
constexpr int kMaxPassword = 63;

enum class NetJobKind : uint8_t {
  None,
  Scan,      // looking for networks
  Join,      // joining one
  Update,    // fetching the catalogue
  Download,  // fetching one firmware
  Readme,    // fetching a card's README
};

enum class NetError : uint8_t {
  None,
  NoNetwork,      // not joined, and no network remembered to join
  NotFound,       // the network isn't in range
  WrongPassword,
  JoinFailed,     // any other reason it couldn't join
  NoMemory,       // too little free memory to start WiFi
  Connection,     // the server couldn't be reached, or the connection dropped
  Server,         // it answered with something other than the file; see httpStatus
  SdCard,         // the file couldn't be written to the SD card
  Damaged,        // what arrived isn't what the catalogue said it would be, or too big
};

// Short enough for a headline: "Wrong password".
const char* netErrorText(NetError error);

// The network job the worker is on, or the last one it finished. One runs at a time, and
// never while a card is being written.
struct NetJob {
  NetJobKind kind = NetJobKind::None;
  bool running = false;
  char name[40] = "";   // the network, or the card being fetched
  uint32_t done = 0;    // bytes so far, for Update and Download
  uint32_t total = 0;   // 0 when the server didn't say
  NetError error = NetError::None;  // once it isn't running
  int httpStatus = 0;               // for Server
  bool unchanged = false;           // Update: the catalogue was already the latest
  bool ok() const { return !running && error == NetError::None; }
};

// What the screens can ask of the board about WiFi. As with Model, nothing here blocks:
// a start...() queues the job and netJob() says how it's going. Each start...() is false
// when another job, of either kind, is running.
class NetModel {
 public:
  virtual ~NetModel() = default;

  virtual NetStatus net() const = 0;
  virtual NetJob netJob() const = 0;

  // Looks for networks. The list is whatever the last finished scan found.
  virtual bool startScan() = 0;
  virtual int networkCount() const = 0;
  virtual bool network(int index, Network& out) const = 0;

  // Joins a network, and remembers it when it works. `password` is "" for an open one, or
  // null to use the one remembered for this network.
  virtual bool startJoin(const char* ssid, const char* password) = 0;
  // Leaves the network and turns the radio off. Writing a card does this by itself.
  virtual void wifiOff() = 0;

  // Fetches the catalogue if the site has a newer one, joining the remembered network
  // first if needed, then reads it in.
  virtual bool startUpdate() = 0;
  // Fetches one of a catalogue card's firmwares to the SD card, joining first if needed.
  // False for a source that isn't a catalogue card.
  virtual bool startDownload(const WriteSource& source) = 0;
  // Fetches a catalogue card's README to the SD card, for a card whose panel says nothing
  // (CardDetail::readmeUrl), joining first if needed. False when it has none.
  virtual bool startReadme(int cardIndex) = 0;
  // Counts up each time a firmware or a README arrives on the SD card, so a screen showing
  // what's there knows to look again.
  virtual uint32_t firmwareChanges() const = 0;
};

}  // namespace cards

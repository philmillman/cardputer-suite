#include "cards/net_model.h"

namespace cards {

const char* netErrorText(NetError error) {
  switch (error) {
    case NetError::None: return "Done";
    case NetError::NoNetwork: return "No network joined";
    case NetError::NotFound: return "Network not found";
    case NetError::WrongPassword: return "Wrong password";
    case NetError::JoinFailed: return "Couldn't join";
    case NetError::NoMemory: return "Not enough memory";
    case NetError::Connection: return "Couldn't reach the server";
    case NetError::Server: return "The server said no";
    case NetError::SdCard: return "SD card problem";
    case NetError::Damaged: return "The download was damaged";
  }
  return "Something went wrong";
}

}  // namespace cards

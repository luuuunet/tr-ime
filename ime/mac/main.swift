import Cocoa
import InputMethodKit

let connection = Bundle.main.object(forInfoDictionaryKey: "InputMethodConnectionName") as? String ?? "TR_Connection"
let server = IMKServer(name: connection, bundleIdentifier: Bundle.main.bundleIdentifier)
_ = server
NSApplication.shared.run()

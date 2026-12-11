import Cocoa
import InputMethodKit

final class TRInputController: IMKInputController {
    private var composing = false

    override func handle(_ event: NSEvent!, client sender: Any!) -> Bool {
        guard let event = event, event.type == .keyDown else { return false }
        let flags = event.modifierFlags.intersection(.deviceIndependentFlagsMask)
        if flags.contains(.command) || flags.contains(.control) || flags.contains(.option) { return false }
        guard let client = sender as? IMKTextInput else { return false }

        let key: String
        if event.keyCode == 51 { key = "Backspace" }
        else if event.keyCode == 53 { key = "Escape" }
        else if event.keyCode == 49 { key = "Space" }
        else if event.keyCode == 36 { key = "Enter" }
        else if let chars = event.charactersIgnoringModifiers?.lowercased(), chars.count == 1 { key = chars }
        else { return false }

        if !composing && key.count == 1 && !(key >= "a" && key <= "z") { return false }
        guard let result = EngineClient.shared.send(key: key) else { return false }
        composing = !result.preedit.isEmpty || !result.candidates.isEmpty

        if result.replace > 0 && !result.commit.isEmpty {
            let length = client.selectedRange().location
            let start = max(0, length - result.replace)
            client.insertText(result.commit, replacementRange: NSRange(location: start, length: result.replace))
            client.setMarkedText("", selectionRange: NSRange(location: NSNotFound, length: 0), replacementRange: NSRange(location: NSNotFound, length: 0))
            return true
        }
        if !result.commit.isEmpty {
            client.insertText(result.commit, replacementRange: client.markedRange())
        }
        let marked = result.preedit.isEmpty ? "" : result.candidates.enumerated().map { "\($0.offset + 1).\($0.element)" }.joined(separator: " ")
        client.setMarkedText(marked, selectionRange: NSRange(location: marked.utf16.count, length: 0), replacementRange: client.markedRange())
        return true
    }
}

private struct EngineReply {
    var commit = ""
    var preedit = ""
    var candidates: [String] = []
    var replace = 0
}

private final class EngineClient {
    static let shared = EngineClient()
    func send(key: String) -> EngineReply? {
        let payload = ["pid": String(ProcessInfo.processInfo.processIdentifier), "key": key]
        guard let body = try? JSONSerialization.data(withJSONObject: payload),
              var request = String(data: body, encoding: .utf8) else { return nil }
        request.append("\n")
        var target = sockaddr_in()
        target.sin_family = sa_family_t(AF_INET)
        target.sin_port = UInt16(47321).bigEndian
        target.sin_addr.s_addr = inet_addr("127.0.0.1")
        let sock = socket(AF_INET, SOCK_STREAM, 0)
        if sock < 0 { return nil }
        defer { close(sock) }
        let connected = withUnsafePointer(to: &target) {
            $0.withMemoryRebound(to: sockaddr.self, capacity: 1) { connect(sock, $0, socklen_t(MemoryLayout<sockaddr_in>.size)) }
        }
        if connected != 0 { return nil }
        _ = request.withCString { send(sock, $0, strlen($0), 0) }
        var buffer = [UInt8](repeating: 0, count: 8192)
        let count = recv(sock, &buffer, buffer.count, 0)
        guard count > 0, let text = String(bytes: buffer.prefix(count), encoding: .utf8),
              let data = text.trimmingCharacters(in: .whitespacesAndNewlines).data(using: .utf8),
              let json = try? JSONSerialization.jsonObject(with: data) as? [String: Any] else { return nil }
        var reply = EngineReply()
        reply.commit = json["commit"] as? String ?? ""
        reply.preedit = json["preedit"] as? String ?? ""
        reply.candidates = json["candidates"] as? [String] ?? []
        reply.replace = json["replace"] as? Int ?? 0
        return reply
    }
}

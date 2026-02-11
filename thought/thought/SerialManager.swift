import Foundation
import Combine
import Darwin

@MainActor
final class SerialManager: ObservableObject {
    @Published var ports: [String] = []
    @Published var selectedPort: String? = nil
    @Published var isConnected: Bool = false
    @Published var status: String = "Disconnected"

    var onLine: ((String) -> Void)?

    private var fileHandle: FileHandle?
    private var buffer: String = ""

    init() {
        refreshPorts()
    }

    func refreshPorts() {
        let entries = (try? FileManager.default.contentsOfDirectory(atPath: "/dev")) ?? []
        let filtered = entries
            .filter { $0.hasPrefix("cu.") }
            .filter { entry in
                let name = entry.lowercased()
                return name.contains("usbmodem")
                    || name.contains("usbserial")
                    || name.contains("wchusbserial")
                    || name.contains("slab")
            }
            .sorted()
            .map { "/dev/\($0)" }
        ports = filtered
        if let selected = selectedPort, !ports.contains(selected) {
            selectedPort = nil
        }
        if selectedPort == nil {
            selectedPort = ports.first
        }
        if ports.isEmpty {
            status = "No Arduino serial port found"
        }
    }

    func connect() {
        guard let path = selectedPort else { return }
        let fd = open(path, O_RDWR | O_NOCTTY | O_NONBLOCK)
        guard fd >= 0 else {
            let openErrno = errno
            let message = String(cString: strerror(openErrno))
            status = "Failed to open port (\(openErrno): \(message))"
            return
        }

        var options = termios()
        tcgetattr(fd, &options)
        cfsetispeed(&options, speed_t(B115200))
        cfsetospeed(&options, speed_t(B115200))
        options.c_cflag = (options.c_cflag & ~UInt(CSIZE)) | UInt(CS8)
        options.c_cflag |= UInt(CLOCAL | CREAD)
        options.c_cflag &= ~UInt(PARENB | PARODD | CSTOPB | CRTSCTS)
        options.c_iflag = 0
        options.c_oflag = 0
        options.c_lflag = 0
        tcsetattr(fd, TCSANOW, &options)

        fileHandle = FileHandle(fileDescriptor: fd, closeOnDealloc: true)
        fileHandle?.readabilityHandler = { [weak self] (handle: FileHandle) in
            let data = handle.availableData
            if data.isEmpty {
                Task { @MainActor in
                    self?.disconnect()
                }
                return
            }
            if let text = String(data: data, encoding: .utf8) {
                Task { @MainActor in
                    self?.process(text)
                }
            }
        }

        isConnected = true
        status = "Connected"
    }

    func disconnect() {
        fileHandle?.readabilityHandler = nil
        fileHandle?.closeFile()
        fileHandle = nil
        isConnected = false
        status = "Disconnected"
    }

    func send(_ line: String) {
        guard let handle = fileHandle else { return }
        if let data = (line + "\n").data(using: .utf8) {
            handle.write(data)
        }
    }

    private func process(_ text: String) {
        buffer.append(text)
        let parts = buffer.split(whereSeparator: \.isNewline)
        if buffer.last?.isNewline == true {
            buffer = ""
        } else {
            buffer = String(parts.last ?? "")
        }
        for part in parts {
            let line = String(part)
            onLine?(line)
        }
    }
}

import Foundation
import SwiftUI
import Combine

struct ToastMessage: Identifiable {
    let id = UUID()
    let title: String
    let subtitle: String?
}

@MainActor
final class ToastCenter: ObservableObject {
    @Published var toasts: [ToastMessage] = []

    func push(_ message: ToastMessage) {
        toasts.append(message)
        DispatchQueue.main.asyncAfter(deadline: .now() + 2.5) { [weak self] in
            self?.toasts.removeAll { $0.id == message.id }
        }
    }
}


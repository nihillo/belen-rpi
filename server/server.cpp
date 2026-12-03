#include <boost/asio.hpp>
#include <boost/beast/core.hpp>
#include <boost/beast/websocket.hpp>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdlib>
#include <iostream>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <stop_token>
#include <sys/wait.h>
#include <unordered_set>

#include "belen_lights.hpp"

namespace beast = boost::beast;
namespace websocket = beast::websocket;
namespace net = boost::asio;
using tcp = net::ip::tcp;

// Forward declaration
class Session;

enum class State { OFF, ON };

inline std::string state_to_string(State s) {
    return (s == State::ON) ? "ON" : "OFF";
}

class StateController {
public:
    StateController() : current_state_(State::OFF), running_(true) {
        // Arranca el hilo de la rutina en segundo plano (C++20 jthread)
        worker_thread_ = std::jthread([this](std::stop_token stoken) {
            this->routine_loop(stoken);
        });
    }

    ~StateController() {
        running_ = false;
        cv_.notify_all();
    }

    State get_state() const {
        return current_state_.load();
    }

    std::string get_state_string() const {
        return state_to_string(current_state_.load());
    }

    void set_state(State new_state) {
        {
            std::lock_guard<std::mutex> lock(state_mtx_);
            if (new_state == State::ON && shutdown_requested_.load()) return;
            if (current_state_.load() == new_state) return;
            current_state_.store(new_state);
        }

        std::cout << "[ESTADO] Cambiado a: " << state_to_string(new_state) << std::endl;
        cv_.notify_all(); // Despierta o detiene la rutina inmediatamente
        broadcast_state();
    }

    void toggle_state() {
        if (shutdown_requested_.load()) return;
        State next = (current_state_.load() == State::OFF) ? State::ON : State::OFF;
        set_state(next);
    }

    bool prepare_shutdown() {
        bool expected = false;
        if (!shutdown_requested_.compare_exchange_strong(expected, true)) return false;

        set_state(State::OFF);
        std::unique_lock<std::mutex> lock(state_mtx_);
        cv_.wait(lock, [this] { return !routine_active_; });
        return true;
    }

    bool execute_poweroff() {
        const int result = std::system("sudo -n /usr/bin/systemctl poweroff");
        if (result != -1 && WIFEXITED(result) && WEXITSTATUS(result) == 0) return true;

        if (result == -1) {
            std::cerr << "[APAGADO] No se pudo iniciar sudo" << std::endl;
        } else if (WIFEXITED(result)) {
            std::cerr << "[APAGADO] sudo/systemctl terminó con código "
                      << WEXITSTATUS(result)
                      << "; comprueba la regla NOPASSWD para este usuario" << std::endl;
        } else {
            std::cerr << "[APAGADO] sudo/systemctl terminó de forma inesperada"
                      << std::endl;
        }
        shutdown_requested_.store(false);
        return false;
    }

    void join_session(std::shared_ptr<Session> session);
    void leave_session(std::shared_ptr<Session> session);
    void broadcast_state();

private:
    void routine_loop(std::stop_token stoken) {
        while (!stoken.stop_requested() && running_) {
            std::unique_lock<std::mutex> lock(state_mtx_);
            // Espera pasiva (0% CPU) mientras el estado sea OFF
            cv_.wait(lock, [this, &stoken] {
                return current_state_.load() == State::ON || stoken.stop_requested() || !running_;
            });

            if (stoken.stop_requested() || !running_) break;
            routine_active_ = true;
            lock.unlock();

            std::cout << "[RUTINA] ▶️ Iniciada (luces del Belén)" << std::endl;
            BelenLights lights;

            if (!lights.start()) {
                std::cerr << "[RUTINA] No se pudo inicializar el hardware GPIO; volviendo a OFF" << std::endl;
                set_state(State::OFF);
                {
                    std::lock_guard<std::mutex> finished_lock(state_mtx_);
                    routine_active_ = false;
                }
                cv_.notify_all();
                continue;
            }

            // Bucle activo mientras el estado permanezca en ON
            {
                std::unique_lock<std::mutex> wait_lock(state_mtx_);
                while (current_state_.load() == State::ON && !stoken.stop_requested() && running_) {
                    wait_lock.unlock();
                    lights.step();
                    wait_lock.lock();

                    cv_.wait_for(wait_lock, BelenLights::TWINKLE_PERIOD, [this, &stoken] {
                        return current_state_.load() != State::ON || stoken.stop_requested() || !running_;
                    });
                }
            }

            // Limpieza segura al salir de ON (apaga pines PWM y pin fijo)
            lights.stop();
            std::cout << "[RUTINA] ⏹️ Detenida limpiamente" << std::endl;
            {
                std::lock_guard<std::mutex> finished_lock(state_mtx_);
                routine_active_ = false;
            }
            cv_.notify_all();
        }
    }

    std::atomic<State> current_state_;
    std::atomic<bool> running_;
    std::atomic<bool> shutdown_requested_{false};
    std::mutex state_mtx_;
    std::condition_variable cv_;
    bool routine_active_ = false;
    std::jthread worker_thread_;

    std::mutex sessions_mtx_;
    std::unordered_set<std::shared_ptr<Session>> sessions_;
};

// Representa cada conexión móvil individual
class Session : public std::enable_shared_from_this<Session> {
public:
    Session(tcp::socket&& socket, StateController& controller)
        : ws_(std::move(socket)), controller_(controller) {}

    void run() {
        ws_.set_option(websocket::stream_base::timeout::suggested(beast::role_type::server));
        ws_.async_accept(
            beast::bind_front_handler(&Session::on_accept, shared_from_this()));
    }

    void send(const std::string& message) {
        // Postea la escritura en el executor propio del socket para thread-safety
        net::post(ws_.get_executor(), [self = shared_from_this(), message]() {
            bool write_in_progress = !self->write_queue_.empty();
            self->write_queue_.push_back(message);
            if (!write_in_progress) {
                self->do_write();
            }
        });
    }

private:
    static constexpr unsigned int SHUTDOWN_PRESS_TARGET = 5;
    static constexpr auto SHUTDOWN_PRESS_TIMEOUT = std::chrono::seconds(1);

    void on_accept(beast::error_code ec) {
        if (ec) return;

        controller_.join_session(shared_from_this());
        std::cout << "[RED] Cliente conectado" << std::endl;

        // Sincronización inmediata al conectar
        std::string init_msg = std::string(R"({"type":"STATE_UPDATE","state":")") +
                               controller_.get_state_string() + R"("})";
        send(init_msg);

        do_read();
    }

    void do_read() {
        ws_.async_read(
            buffer_,
            beast::bind_front_handler(&Session::on_read, shared_from_this()));
    }

    void on_read(beast::error_code ec, std::size_t bytes_transferred) {
        boost::ignore_unused(bytes_transferred);
        if (ec) {
            controller_.leave_session(shared_from_this());
            std::cout << "[RED] Cliente desconectado" << std::endl;
            return;
        }

        std::string payload = beast::buffers_to_string(buffer_.data());
        buffer_.consume(buffer_.size());

        if (payload.find("\"SHUTDOWN_PRESS\"") != std::string::npos) {
            handle_shutdown_press();
        } else {
            shutdown_press_count_ = 0;
            if (payload.find("\"TOGGLE\"") != std::string::npos) {
                controller_.toggle_state();
            } else if (payload.find("\"SET_STATE\"") != std::string::npos) {
                if (payload.find("\"ON\"") != std::string::npos) {
                    controller_.set_state(State::ON);
                } else if (payload.find("\"OFF\"") != std::string::npos) {
                    controller_.set_state(State::OFF);
                }
            }
        }

        do_read();
    }

    void handle_shutdown_press() {
        const auto now = std::chrono::steady_clock::now();
        if (shutdown_press_count_ == 0 ||
            now - last_shutdown_press_ >= SHUTDOWN_PRESS_TIMEOUT) {
            shutdown_press_count_ = 1;
        } else {
            ++shutdown_press_count_;
        }
        last_shutdown_press_ = now;

        if (shutdown_press_count_ < SHUTDOWN_PRESS_TARGET) {
            send(std::string(R"({"type":"SHUTDOWN_PROGRESS","count":)") +
                 std::to_string(shutdown_press_count_) + "}");
            return;
        }

        shutdown_press_count_ = 0;
        if (controller_.prepare_shutdown()) {
            shutdown_after_write_ = true;
            send(R"({"type":"SHUTDOWN_ACCEPTED"})");
        } else {
            send(R"({"type":"SHUTDOWN_ERROR"})");
        }
    }

    void do_write() {
        ws_.async_write(
            net::buffer(write_queue_.front()),
            beast::bind_front_handler(&Session::on_write, shared_from_this()));
    }

    void on_write(beast::error_code ec, std::size_t bytes_transferred) {
        boost::ignore_unused(bytes_transferred);
        if (ec) {
            controller_.leave_session(shared_from_this());
            if (shutdown_after_write_) {
                shutdown_after_write_ = false;
                controller_.execute_poweroff();
            }
            return;
        }
        write_queue_.erase(write_queue_.begin());
        if (!write_queue_.empty()) {
            do_write();
        } else if (shutdown_after_write_) {
            shutdown_after_write_ = false;
            if (!controller_.execute_poweroff()) {
                send(R"({"type":"SHUTDOWN_ERROR"})");
            }
        }
    }

    websocket::stream<beast::tcp_stream> ws_;
    beast::flat_buffer buffer_;
    StateController& controller_;
    std::vector<std::string> write_queue_;
    bool shutdown_after_write_ = false;
    unsigned int shutdown_press_count_ = 0;
    std::chrono::steady_clock::time_point last_shutdown_press_{};
};

void StateController::join_session(std::shared_ptr<Session> session) {
    std::lock_guard<std::mutex> lock(sessions_mtx_);
    sessions_.insert(session);
}

void StateController::leave_session(std::shared_ptr<Session> session) {
    std::lock_guard<std::mutex> lock(sessions_mtx_);
    sessions_.erase(session);
}

void StateController::broadcast_state() {
    std::string msg = std::string(R"({"type":"STATE_UPDATE","state":")") +
                      get_state_string() + R"("})";
    std::lock_guard<std::mutex> lock(sessions_mtx_);
    for (const auto& session : sessions_) {
        session->send(msg);
    }
}

// Aceptador de conexiones TCP entrantes
class Listener : public std::enable_shared_from_this<Listener> {
public:
    Listener(net::io_context& ioc, tcp::endpoint endpoint, StateController& controller)
        : ioc_(ioc), acceptor_(net::make_strand(ioc)), controller_(controller) {
        acceptor_.open(endpoint.protocol());
        acceptor_.set_option(net::socket_base::reuse_address(true));
        acceptor_.bind(endpoint);
        acceptor_.listen(net::socket_base::max_listen_connections);
    }

    void run() {
        do_accept();
    }

private:
    void do_accept() {
        acceptor_.async_accept(
            net::make_strand(ioc_),
            beast::bind_front_handler(&Listener::on_accept, shared_from_this()));
    }

    void on_accept(beast::error_code ec, tcp::socket socket) {
        if (!ec) {
            std::make_shared<Session>(std::move(socket), controller_)->run();
        }
        do_accept();
    }

    net::io_context& ioc_;
    tcp::acceptor acceptor_;
    StateController& controller_;
};

int main() {
    try {
        const auto address = net::ip::make_address("0.0.0.0");
        const unsigned short port = 8765;

        net::io_context ioc{1};
        StateController controller;

        std::make_shared<Listener>(ioc, tcp::endpoint{address, port}, controller)->run();

        std::cout << "Servidor WebSocket C++ escuchando en ws://0.0.0.0:" << port << std::endl;
        ioc.run();
    } catch (const std::exception& e) {
        std::cerr << "Error fatal: " << e.what() << std::endl;
        return 1;
    }
    return 0;
}
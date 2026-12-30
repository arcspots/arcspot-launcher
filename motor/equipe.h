// Os núcleos que ajudam o motor: ficam parados, esperando uma tarefa, e fazem na ordem em que chegam.
#pragma once
#include <condition_variable>
#include <deque>
#include <functional>
#include <mutex>
#include <thread>
#include <vector>

namespace arc {

class Equipe {
public:
    explicit Equipe(unsigned quantos) {
        for (unsigned i = 0; i < quantos; ++i) threads_.emplace_back([this] { trabalhar(); });
    }
    Equipe(const Equipe&) = delete;
    Equipe& operator=(const Equipe&) = delete;
    ~Equipe() {
        {
            const std::lock_guard<std::mutex> t(tranca_);
            acabou_ = true;
        }
        chegou_.notify_all();
        for (std::thread& t : threads_) t.join();
    }
    size_t tamanho() const { return threads_.size(); }

    // A tarefa não pode lançar exceção.
    void pedir(std::function<void()> tarefa) {
        {
            const std::lock_guard<std::mutex> t(tranca_);
            fila_.push_back(std::move(tarefa));
        }
        chegou_.notify_one();
    }
    // Faz uma tarefa da fila nesta thread mesmo. Falso se não havia nenhuma.
    bool ajudar() {
        std::unique_lock<std::mutex> t(tranca_);
        if (fila_.empty()) return false;
        fazer(t);
        return true;
    }
    // Dorme até `pronto()` valer. Quem muda o que ele olha faz isso dentro de uma tarefa.
    template <class F>
    void esperar(F pronto) {
        std::unique_lock<std::mutex> t(tranca_);
        terminou_.wait(t, pronto);
    }

private:
    void fazer(std::unique_lock<std::mutex>& t) {
        const std::function<void()> tarefa = std::move(fila_.front());
        fila_.pop_front();
        t.unlock();
        tarefa();
        t.lock();
        terminou_.notify_all();
    }
    void trabalhar() {
        std::unique_lock<std::mutex> t(tranca_);
        for (;;) {
            chegou_.wait(t, [this] { return acabou_ || !fila_.empty(); });
            if (fila_.empty()) return;
            fazer(t);
        }
    }

    std::mutex tranca_;
    std::condition_variable chegou_, terminou_;
    std::deque<std::function<void()>> fila_;
    bool acabou_ = false;
    std::vector<std::thread> threads_;
};

}  // namespace arc

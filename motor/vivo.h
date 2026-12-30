// O motor ao vivo: recebe os pedidos um a um, enquanto o jogo roda. Quem chama só anota; de tantos em tantos
// desenhos, o que foi anotado vira uma fatia, que outro núcleo grava e a thread de entrega manda para a placa, na ordem.
//
// Tudo aqui, menos o que está marcado, é chamado por uma thread de cada vez: a tranca é de quem usa.
#pragma once
#include <functional>
#include <unordered_set>

#include "equipe.h"
#include "gravador.h"
#include "ritmo.h"
#include "tela.h"

namespace arc {

struct Vivo : Comum {
    using Estado = Gravador::Estado;
    Estado estado = {};             // como o jogo deixou, com os números do motor
    std::vector<uint32_t> contando;  // as contagens de pontos abertas agora

    std::string abrir(bool validar) {
        const std::string erro = v.abrir(validar, true);
        if (!erro.empty()) return erro;
        ao_vivo = true;
        pedaco_novo = 256u << 10;
        criar_perguntas();
        for (uint32_t i = kPerguntas; i--;) horas_livres.push_back(i);
        VkSemaphoreTypeCreateInfo ti = {};
        ti.sType = VK_STRUCTURE_TYPE_SEMAPHORE_TYPE_CREATE_INFO;
        ti.semaphoreType = VK_SEMAPHORE_TYPE_TIMELINE;
        const VkSemaphoreCreateInfo si = {VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO, &ti, 0};
        Placa::exigir(v.CreateSemaphore(v.d, &si, nullptr, &progresso), "vkCreateSemaphore");
        {
            Gravador comeco(*this);
            comeco.preparar_vazios();
            comeco.enviar(true);
            comeco.esperar();
        }
        Gravador::de_fabrica(estado);
        equipe = std::make_unique<Equipe>(std::min(std::max(std::thread::hardware_concurrency() / 2, 2u), 4u) - 1);
        entrega = std::thread([this] { entregar(); });
        nova_fatia();
        return "";
    }

    ~Vivo() {
        if (entrega.joinable()) {
            {
                const std::lock_guard<std::mutex> t(tranca_da_fila);
                acabou = true;
            }
            chegou.notify_all();
            entrega.join();
        }
        equipe.reset();
        parar_de_preparar = true;
        if (preparo.joinable()) preparo.join();
        if (!v.d) return;
        v.DeviceWaitIdle(v.d);
        fila.clear();
        entregues.clear();
        voltando.clear();
        atual.reset();
        fatias_livres.clear();
        gravadores.clear();
        carga_aberta.reset();
        v.DestroySemaphore(v.d, progresso, nullptr);
        soltar_tudo();
    }

    // ------------------------------------------------------------ preparar antes

    // Prepara, sem atrasar ninguém, o que o jogo usou das outras vezes; o que aparecer de novo entra no livro.
    // Fica com o arquivo.
    void lembrar(FILE* arquivo, bool esperar_ele) {  // o segundo é para os testes
        const Palavras dono = {kVersaoDoLivro, v.dados.vendorID, v.dados.deviceID, static_cast<uint32_t>(formato24), static_cast<uint32_t>(sizeof(Firme))};
        std::vector<Palavras> receitas;
        std::unordered_map<uint64_t, Palavras> conteudos;
        {
            const std::lock_guard<std::mutex> t(tranca_dos_feitos);
            if (!livro.abrir(arquivo, dono)) recado("o livro de materiais era de outra placa ou versao, ou o jogo caiu enquanto ele era preparado: comeca um novo");
            receitas.swap(livro.receitas);
            conteudos.swap(livro.conteudos);
            if (!receitas.empty()) livro.preparando(true);
        }
        if (!receitas.empty()) preparo = std::thread([this, r = std::move(receitas), c = std::move(conteudos)] { preparar_o_livro(r, c); });
        if (esperar_ele && preparo.joinable()) preparo.join();
    }
    std::atomic<uint32_t> us_de_espera{0}, kb_novos{0};
    Ritmo::Contas contas() const {
        return {novos, us_dos_novos, us_de_espera, v.blocos_pedidos, v.us_dos_blocos, kb_novos};
    }

    // ------------------------------------------------------------ o andamento da placa

    // Cada fatia, e cada quadro entregue, tem um número. Quando a placa termina, `progresso` chega nele.
    VkSemaphore progresso = VK_NULL_HANDLE;
    uint64_t aberta = 1;  // o número da fatia que está sendo anotada
    uint64_t concluida = 0;
    std::atomic<bool> parou{false};
    std::string motivo;  // por que parou; vale depois de `parou`

    bool terminou(uint64_t n) {
        if (n > concluida) Placa::exigir(v.GetSemaphoreCounterValue(v.d, progresso, &concluida), "vkGetSemaphoreCounterValue");
        return n <= concluida;
    }
    // A fatia `n` já tem que estar fechada. Falso se o motor parou.
    bool esperar(uint64_t n) {
        if (terminou(n)) return true;
        const double antes = agora_ms();
        const bool ok = esperar_mesmo(n);
        us_de_espera.fetch_add(static_cast<uint32_t>((agora_ms() - antes) * 1000), std::memory_order_relaxed);
        return ok;
    }
    bool esperar_mesmo(uint64_t n) {
        while (!terminou(n)) {
            if (parou) return false;
            VkSemaphoreWaitInfo wi = {};
            wi.sType = VK_STRUCTURE_TYPE_SEMAPHORE_WAIT_INFO;
            wi.semaphoreCount = 1;
            wi.pSemaphores = &progresso;
            wi.pValues = &n;
            const VkResult r = v.WaitSemaphores(v.d, &wi, 100000000);
            if (r != VK_TIMEOUT) Placa::exigir(r, "vkWaitSemaphores");
        }
        return true;
    }
    // O mesmo, de qualquer thread e sem a tranca de quem usa.
    void dormir_ate(uint64_t n) const {
        VkSemaphoreWaitInfo wi = {};
        wi.sType = VK_STRUCTURE_TYPE_SEMAPHORE_WAIT_INFO;
        wi.semaphoreCount = 1;
        wi.pSemaphores = &progresso;
        wi.pValues = &n;
        while (!parou && v.WaitSemaphores(v.d, &wi, 100000000) == VK_TIMEOUT) {}
    }
    // Fecha o que está anotado e espera a placa fazer tudo.
    bool esperar_tudo() {
        fechar_fatia();
        const bool ok = esperar(aberta - 1);
        recolher();
        return ok;
    }
    void parar(const std::string& por_que) {  // de qualquer thread
        const std::lock_guard<std::mutex> t(tranca_da_fila);
        if (parou) return;
        motivo = por_que;
        parou = true;
    }

    // ------------------------------------------------------------ anotar

    struct Fatia {
        Estado inicio;
        std::vector<uint32_t> contando;
        std::vector<Pedido> lista;
        std::vector<uint8_t> numeros;
        size_t usados = 0;
        uint32_t desenhos = 0;
        uint64_t numero = 0;
        std::unique_ptr<Gravador> gravador, carga;  // `carga`: o conteúdo novo, que vai antes
        bool mostra = false;
        Tela::Pedido tela;
        bool pronta = false;  // só com a tranca da fila
    };
    std::unique_ptr<Fatia> atual;

    // Lugar para os `n` bytes de um pedido novo.
    uint8_t* anotar(uint32_t tipo, size_t n) {
        Fatia& f = *atual;
        const size_t em = f.usados;
        f.usados += (n + 3) & ~static_cast<size_t>(3);
        if (f.usados > f.numeros.size()) f.numeros.resize(f.usados * 2 + (64u << 10));
        f.lista.push_back({tipo, static_cast<uint32_t>(em), static_cast<uint32_t>(n)});
        return f.numeros.data() + em;
    }
    template <class... A>
    void pedir(uint32_t tipo, A... a) {
        const uint32_t n[] = {quatro_bytes(a)...};
        std::memcpy(anotar(tipo, sizeof n), n, sizeof n);
    }
    template <class T>
    void pedir_com(uint32_t tipo, const T& t) {
        std::memcpy(anotar(tipo, sizeof t), &t, sizeof t);
    }
    template <class T>
    static uint32_t quatro_bytes(T t) {
        static_assert(sizeof(T) == 4, "so valores de 4 bytes");
        uint32_t u;
        std::memcpy(&u, &t, 4);
        return u;
    }
    // Depois de cada desenho, e antes de cada troca de alvo: talvez seja hora de passar o trabalho adiante.
    void desenhou() {
        if (++atual->desenhos >= kDesenhosPorFatia * 5 / 4) fechar_fatia();
    }
    void vai_trocar_de_alvo() {
        if (atual->desenhos >= kDesenhosPorFatia * 3 / 4) fechar_fatia();
    }

    // Passa a fatia atual para um núcleo gravar, e começa outra. Devolve o número dela, ou da última, se nada foi anotado.
    uint64_t fechar_fatia() {
        if (atual->lista.empty() && !carga_aberta) return aberta - 1;
        try {
            Fatia& f = *atual;
            if (carga_aberta) fechar_carga(f);
            f.gravador = gravador_livre();
            entrar_na_fila(true);
            nova_fatia();
        } catch (const std::bad_alloc&) {
            parar("faltou memoria");
        } catch (const std::exception& e) {
            parar(e.what());
        }
        return aberta - 1;
    }
    // O `estado` mudou sem passar por um pedido: a próxima fatia já começa com ele.
    void estado_novo() {
        fechar_fatia();
        atual->inicio = estado;
    }
    // O quadro acabou: mostra a imagem `id`. Devolve até onde esperar, para a placa não ficar mais de
    // `kQuadrosNaFrente` atrás; zero se não precisa.
    static constexpr size_t kQuadrosNaFrente = 2;
    uint64_t apresentar(uint32_t id, void* janela, bool esperar_monitor) {
        fechar_fatia();
        atual->mostra = true;
        atual->tela.janela = janela;
        atual->tela.imagem = coisas[id - 1].imagem;
        atual->tela.tamanho = {coisas[id - 1].r.largura, coisas[id - 1].r.altura};
        atual->tela.esperar_monitor = esperar_monitor;
        quadros.push_back(aberta);
        entrar_na_fila(false);
        nova_fatia();
        recolher();
        if (quadros.size() <= kQuadrosNaFrente) return 0;
        const uint64_t ate = quadros.front();
        quadros.pop_front();
        return ate;
    }

    // ------------------------------------------------------------ conteúdo a caminho da placa

    struct Caixa {
        Buffer b;
        VkDeviceSize usado = 0;
        uint64_t numero = 0;   // a última fatia que lê daqui
        uint32_t abertos = 0;  // quantos pedaços ainda estão sendo escritos
    };
    struct Recado {  // memória que o processador escreve e a placa copia
        Caixa* caixa = nullptr;
        VkDeviceSize em = 0;
        uint8_t* p = nullptr;
    };
    Recado reservar(size_t n) {
        n = std::max<size_t>(n, 1);
        bytes_novos_ += n;
        kb_novos.store(static_cast<uint32_t>(bytes_novos_ >> 10), std::memory_order_relaxed);
        if (!caixa || caixa->usado + n > caixa->b.tamanho) {
            caixa = nullptr;
            // Numa tela de carregamento chega conteúdo sem parar: espera a placa em vez de encher a memória do jogo.
            VkDeviceSize todas = 0;
            for (const auto& c : caixas) todas += c->b.tamanho;
            if (todas + n > kCaixasNoMaximo) esperar_tudo();
            for (const auto& c : caixas) {
                if (!c->abertos && c->b.tamanho >= n && c->b.tamanho <= std::max<VkDeviceSize>(n, kCaixa) && terminou(c->numero)) {
                    caixa = c.get();
                    caixa->usado = 0;
                    break;
                }
            }
            if (!caixa) {
                caixas.push_back(std::make_unique<Caixa>());
                caixa = caixas.back().get();
                caixa->b = buffer_novo(std::max<VkDeviceSize>(n, kCaixa), VK_BUFFER_USAGE_TRANSFER_SRC_BIT, Placa::Onde::kEscrever);
            }
        }
        Recado r = {caixa, caixa->usado, caixa->b.memoria + caixa->usado};
        caixa->usado = (caixa->usado + n + 15) & ~static_cast<VkDeviceSize>(15);
        ++caixa->abertos;
        return r;
    }
    // O que foi escrito vai ser copiado na fatia atual.
    void fechar_recado(const Recado& r) {
        --r.caixa->abertos;
        r.caixa->numero = aberta;
    }

    void subir(uint32_t id, VkBufferImageCopy k, const Recado& de, bool no_meio) {
        k.bufferOffset += de.em;
        if (no_meio || coisas[id - 1].geral) {
            pedir_com(kSubirImagem, CopiaDeImagem{id, de.caixa->b.b, k});
        } else {
            Gravador& g = carga();
            abrir_na_carga(id);
            tocar_na_carga(static_cast<uint64_t>(id) << 32 | k.imageSubresource.mipLevel << 8 | k.imageSubresource.baseArrayLayer);
            v.CmdCopyBufferToImage(g.c, de.caixa->b.b, coisas[id - 1].imagem, kGeral, 1, &k);
        }
        fechar_recado(de);
    }
    void subir_para_buffer(uint32_t lugar, VkDeviceSize em, const Recado& de, VkDeviceSize n, bool no_meio) {
        const Lugar& l = versoes[lugar - kPrimeiraVersao - 1];
        const VkBufferCopy k = {de.em, l.em + em, n};
        if (no_meio) {
            pedir_com(kSubirBuffer, CopiaDeBuffer{de.caixa->b.b, l.b, k, 0});
        } else {
            Gravador& g = carga();
            tocar_na_carga(static_cast<uint64_t>(lugar) << 32);
            v.CmdCopyBuffer(g.c, de.caixa->b.b, l.b, 1, &k);
        }
        fechar_recado(de);
    }
    void fazer_os_niveis(uint32_t id, bool no_meio) {
        if (no_meio || coisas[id - 1].geral) return pedir(kFazerNiveis, id);
        Gravador& g = carga();
        abrir_na_carga(id);
        g.barreira();
        g.reduzir(coisas[id - 1]);
    }

    // Traz de volta para a memória. Espera a placa: é lento, e por isso quem chama guarda uma cópia.
    bool ler_buffer(uint32_t lugar, VkDeviceSize em, void* para, size_t n) {
        const Lugar& l = versoes[lugar - kPrimeiraVersao - 1];
        aumentar_volta(n);
        pedir_com(kSubirBuffer, CopiaDeBuffer{l.b, volta.b, {l.em + em, 0, n}, 1});
        if (!esperar_tudo()) return false;
        std::memcpy(para, volta.memoria, n);
        return true;
    }
    bool ler_a_imagem(uint32_t id, const VkBufferImageCopy& k, void* para, size_t n) {
        aumentar_volta(n);
        pedir_com(kLerImagem, CopiaDeImagem{id, volta.b, k});
        if (!esperar_tudo()) return false;
        std::memcpy(para, volta.memoria, n);
        return true;
    }

    // ------------------------------------------------------------ criar e aposentar

    // Uma imagem nova: os alvos começam em zero, as texturas esperam o conteúdo.
    uint32_t nova_imagem(const Recurso& r) {
        const uint32_t id = coisa_livre();
        Coisa& o = coisas[id - 1];
        o.r = r;
        o.r.id = id;
        bool deu = false;
        try {
            deu = criar_imagem(o);
        } catch (...) {
            largar_coisa(id);
            throw;
        }
        if (!deu) {
            largar_coisa(id);
            return 0;
        }
        Gravador& g = carga();
        g.mudar(o.imagem, aspecto_de(o), VK_IMAGE_LAYOUT_UNDEFINED, kGeral);
        if (o.alvo) g.limpar_imagem(o.imagem, aspecto_de(o), 0);
        if (!o.geral) o.na_carga = aberta, abertas_na_carga.push_back(id);
        return id;
    }
    // Shaders e formatos de vértice nunca morrem: os iguais dividem o mesmo número, e os pipelines continuam valendo.
    uint32_t novo_shader(const uint32_t* codigo, size_t palavras, bool dos_pontos) {
        return unico(std::vector<uint32_t>(codigo, codigo + palavras), dos_pontos ? kShaderP : kShaderV);
    }
    uint32_t novo_formato(const void* elementos, size_t bytes) {
        std::vector<uint32_t> n(bytes / 4);
        std::memcpy(n.data(), elementos, n.size() * 4);
        return unico(n, kFormatoDeVertice);
    }

    // Um pedaço de memória para vértices ou índices. Um buffer do jogo troca de pedaço quando ele escreve por cima do
    // que a placa ainda lê. `p` é nulo nos que só a placa enxerga.
    struct Pedaco {
        uint32_t lugar = 0;
        uint8_t* p = nullptr;
    };
    Pedaco novo_pedaco(size_t n, bool visivel, bool indices_de_32) {
        n = (std::max<size_t>(n, 16) + 15) & ~static_cast<size_t>(15);
        Tanque* t = nullptr;
        uint64_t em = ~0ull;
        for (const auto& q : tanques) {
            if (q->visivel != visivel) continue;
            em = q->vagas.pegar(n, 16);
            if (em != ~0ull) {
                t = q.get();
                break;
            }
        }
        if (!t) {
            const VkDeviceSize tamanho = std::max<VkDeviceSize>(n, visivel ? 4u << 20 : kDeposito);
            const VkBufferUsageFlags uso = VK_BUFFER_USAGE_TRANSFER_DST_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT | VK_BUFFER_USAGE_VERTEX_BUFFER_BIT | VK_BUFFER_USAGE_INDEX_BUFFER_BIT;
            const Buffer b = buffer_novo(tamanho, uso, visivel ? Placa::Onde::kEscreverSempre : Placa::Onde::kNaPlaca);
            tanques.push_back(std::unique_ptr<Tanque>(new Tanque{b, Vagas(tamanho), visivel}));
            t = tanques.back().get();
            em = t->vagas.pegar(n, 16);
        }
        uint32_t i = 0;
        if (lugares_livres.empty()) {
            i = static_cast<uint32_t>(versoes.size());
            versoes.mais_um();
            donos.push_back({});
        } else {
            i = lugares_livres.back();
            lugares_livres.pop_back();
        }
        versoes[i] = {t->b.b, em, indices_de_32 ? VK_INDEX_TYPE_UINT32 : VK_INDEX_TYPE_UINT16};
        donos[i] = {t, em, n};
        return {kPrimeiraVersao + 1 + i, t->b.memoria ? t->b.memoria + em : nullptr};
    }

    // Já não vai aparecer em pedido nenhum. Some de verdade quando a placa terminar o que está anotado.
    void aposentar_imagem(uint32_t id) {
        if (id) mortos.push_back({aberta, id, 0});
    }
    void aposentar_pedaco(uint32_t lugar) {
        if (lugar) mortos.push_back({aberta, 0, lugar});
    }

    void aposentar_contagem(uint32_t qual) { mortos.push_back({aberta, 0, 0, qual}); }
    void aposentar_hora(uint32_t i) {
        if (i != kSemPergunta) mortos.push_back({aberta, 0, 0, 0, i + 1});
    }

    // ------------------------------------------------------------ perguntas

    std::vector<uint32_t> horas_livres;
    uint32_t ultima_contagem = 0;
    uint32_t comecar_contagem() {
        contando.push_back(++ultima_contagem);
        pedir(kContar, ultima_contagem, 1u);
        return ultima_contagem;
    }
    void terminar_contagem(uint32_t qual) {
        contando.erase(std::remove(contando.begin(), contando.end(), qual), contando.end());
        pedir(kContar, qual, 0u);
    }
    uint32_t marcar_hora() {
        if (!horas || horas_livres.empty()) return kSemPergunta;
        const uint32_t i = horas_livres.back();
        horas_livres.pop_back();
        pedir(kMarcarHora, i);
        return i;
    }
    uint64_t que_horas(uint32_t i) {  // a placa já passou por ali
        uint64_t t = 0;
        if (i == kSemPergunta) return 0;
        v.GetQueryPoolResults(v.d, horas, i, 1, 8, &t, 8, VK_QUERY_RESULT_64_BIT);
        v.ResetQueryPool(v.d, horas, i, 1);
        horas_livres.push_back(i);
        return t;
    }

private:
    static constexpr VkDeviceSize kCaixa = 4u << 20, kCaixasNoMaximo = 64u << 20;

    static constexpr uint32_t kVersaoDoLivro = 1;  // muda quando um pipeline passa a depender de outra coisa
    uint64_t bytes_novos_ = 0;
    std::thread preparo;
    std::atomic<bool> parar_de_preparar{false};

    void recado(const std::string& t) {
        const std::lock_guard<std::recursive_mutex> um_por_vez(tranca);
        recados.push_back(t);
    }
    void preparar_o_livro(const std::vector<Palavras>& receitas, const std::unordered_map<uint64_t, Palavras>& conteudos) {
        const double antes = agora_ms();
        std::unordered_map<uint64_t, Shader> shaders;
        const auto shader = [&](uint64_t marca) -> const Shader* {
            const auto c = conteudos.find(marca);
            if (c == conteudos.end()) return nullptr;
            const auto novo = shaders.emplace(marca, Shader());
            if (novo.second && !examinar(c->second.data(), c->second.size(), novo.first->second).empty()) novo.first->second.codigo.clear();
            return novo.first->second.codigo.empty() ? nullptr : &novo.first->second;
        };
        uint32_t prontos = 0;
        for (const Palavras& r : receitas) {
            if (parar_de_preparar || parou) break;
            Firme q;
            uint64_t m[3];
            if (r.size() * 4 != sizeof q) continue;
            std::memcpy(&q, r.data(), sizeof q);
            std::memcpy(m, q.marcas, sizeof m);
            const Shader* const sv = shader(m[0]);
            const Shader* const sp = m[1] ? shader(m[1]) : nullptr;
            const auto e = conteudos.find(m[2]);
            if (!sv || (m[1] && !sp) || e == conteudos.end()) continue;
            std::vector<Elemento> elementos(e->second.size() / 2);
            if (!elementos.empty()) std::memcpy(elementos.data(), e->second.data(), elementos.size() * sizeof(Elemento));
            try {
                preparar(q, *sv, sp, elementos, false);
                ++prontos;
            } catch (const std::exception& x) {
                recado(std::string("um material do livro nao deu certo: ") + x.what());
                break;  // sem memória, por exemplo: o resto é preparado na hora, como antes
            }
        }
        {
            const std::lock_guard<std::mutex> t(tranca_dos_modulos);
            modulos.clear();  // já estão dentro dos pipelines
        }
        {
            const std::lock_guard<std::mutex> t(tranca_dos_feitos);
            livro.preparando(false);
        }
        char t[120];
        std::snprintf(t, sizeof t, "livro de materiais: %u de %u preparados antes, em %.1f s", prontos, static_cast<uint32_t>(receitas.size()), (agora_ms() - antes) / 1000);
        recado(t);
    }

    void nova_fatia() {
        if (fatias_livres.empty()) {
            atual = std::make_unique<Fatia>();
            atual->lista.reserve(8192);
        } else {
            atual = std::move(fatias_livres.back());
            fatias_livres.pop_back();
        }
        Fatia& f = *atual;
        f.inicio = estado;
        f.contando = contando;
        f.lista.clear();
        f.usados = 0;
        f.desenhos = 0;
        f.mostra = f.pronta = false;
    }
    void entrar_na_fila(bool para_gravar) {
        Fatia* const f = atual.get();
        f->numero = aberta++;
        f->pronta = !para_gravar;
        {
            const std::lock_guard<std::mutex> t(tranca_da_fila);
            fila.push_back(std::move(atual));
        }
        if (!para_gravar) return chegou.notify_one();
        equipe->pedir([this, f] {
            try {
                Gravador& g = *f->gravador;
                g.estado = f->inicio;
                g.contando = f->contando;
                g.numeros_dos_pedidos = f->numeros.data();
                if (!parou) g.gravar(f->lista, 0, f->lista.size());
            } catch (const std::bad_alloc&) {
                parar("faltou memoria");
            } catch (const std::exception& e) {
                parar(e.what());
            }
            {
                const std::lock_guard<std::mutex> t(tranca_da_fila);
                f->pronta = true;
            }
            chegou.notify_one();
        });
    }

    // A thread que entrega: só ela fala com a fila da placa.
    void entregar() {
        Tela tela(v);
        std::unique_lock<std::mutex> t(tranca_da_fila);
        for (;;) {
            chegou.wait(t, [&] { return fila.empty() ? acabou : fila.front()->pronta; });
            if (fila.empty()) return;
            std::unique_ptr<Fatia> f = std::move(fila.front());
            fila.pop_front();
            t.unlock();
            try {
                if (!parou && f->mostra) tela.mostrar(f->tela, progresso, f->numero);
                else if (!parou) enviar(*f);
            } catch (const std::bad_alloc&) {
                parar("faltou memoria");
            } catch (const std::exception& e) {
                parar(e.what());
            }
            t.lock();
            entregues.push_back(std::move(f));
        }
    }
    void enviar(const Fatia& f) {
        VkCommandBuffer c[2];
        uint32_t n = 0;
        if (f.carga) c[n++] = f.carga->c;
        c[n++] = f.gravador->c;
        VkTimelineSemaphoreSubmitInfo ti = {};
        ti.sType = VK_STRUCTURE_TYPE_TIMELINE_SEMAPHORE_SUBMIT_INFO;
        ti.signalSemaphoreValueCount = 1;
        ti.pSignalSemaphoreValues = &f.numero;
        const VkSubmitInfo si = {VK_STRUCTURE_TYPE_SUBMIT_INFO, &ti, 0, nullptr, nullptr, n, c, 1, &progresso};
        Placa::exigir(v.QueueSubmit(v.fila, 1, &si, VK_NULL_HANDLE), "vkQueueSubmit");
    }

    // O que a placa já terminou volta a ficar livre.
    void recolher() {
        {
            const std::lock_guard<std::mutex> t(tranca_da_fila);
            for (auto& f : entregues) voltando.push_back(std::move(f));
            entregues.clear();
        }
        while (!voltando.empty() && terminou(voltando.front()->numero)) {
            Fatia& f = *voltando.front();
            if (f.gravador) gravadores.push_back(std::move(f.gravador));
            if (f.carga) gravadores.push_back(std::move(f.carga));
            fatias_livres.push_back(std::move(voltando.front()));
            voltando.pop_front();
        }
        while (!mortos.empty() && terminou(mortos.front().numero)) {
            const Morto m = mortos.front();
            mortos.pop_front();
            if (m.imagem) largar_coisa(m.imagem);
            if (m.contagem) fechar_contagem(m.contagem);
            if (m.hora) que_horas(m.hora - 1);
            if (!m.lugar) continue;
            const uint32_t i = m.lugar - kPrimeiraVersao - 1;
            donos[i].tanque->vagas.devolver(donos[i].em, donos[i].tamanho);
            lugares_livres.push_back(i);
        }
        // As caixas grandes, feitas para uma textura só, e as que sobram de um momento de muita carga.
        size_t comuns = 0;
        for (size_t i = caixas.size(); i--;) {
            Caixa& c = *caixas[i];
            comuns += c.b.tamanho == kCaixa;
            if ((c.b.tamanho == kCaixa && comuns <= 6) || c.abertos || !terminou(c.numero) || &c == caixa) continue;
            const std::lock_guard<std::recursive_mutex> um_por_vez(tranca);
            v.soltar(c.b);
            caixas.erase(caixas.begin() + static_cast<std::ptrdiff_t>(i));
        }
    }

    std::unique_ptr<Gravador> gravador_livre() {
        if (gravadores.empty()) recolher();
        if (gravadores.empty()) {
            auto g = std::make_unique<Gravador>(*this);
            g->envia_sozinho = false;
            return g;
        }
        auto g = std::move(gravadores.back());
        gravadores.pop_back();
        return g;
    }

    // ------------------------------------------------------------ a carga: o conteúdo de coisas que esta fatia ainda não usou

    std::unique_ptr<Gravador> carga_aberta;
    std::vector<uint32_t> abertas_na_carga;  // texturas prontas para receber cópias
    std::unordered_set<uint64_t> tocadas_na_carga;
    Gravador& carga() {
        if (carga_aberta) return *carga_aberta;
        carga_aberta = gravador_livre();
        Gravador& g = *carga_aberta;
        Placa::exigir(v.ResetCommandPool(v.d, g.panela, 0), "vkResetCommandPool");
        g.proximo = 0;
        g.comecar_comandos();
        g.barreira_total();
        return g;
    }
    void abrir_na_carga(uint32_t id) {
        if (coisas[id - 1].na_carga == aberta) return;
        coisas[id - 1].na_carga = aberta;
        carga_aberta->mudar(coisas[id - 1].imagem, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, kGeral);
        abertas_na_carga.push_back(id);
    }
    // Duas cópias para o mesmo lugar precisam de uma espera entre elas.
    void tocar_na_carga(uint64_t onde) {
        if (tocadas_na_carga.insert(onde).second) return;
        carga_aberta->barreira();
        tocadas_na_carga = {onde};
    }
    void fechar_carga(Fatia& f) {
        for (const uint32_t id : abertas_na_carga) {
            carga_aberta->mudar(coisas[id - 1].imagem, VK_IMAGE_ASPECT_COLOR_BIT, kGeral, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
        }
        carga_aberta->barreira();
        carga_aberta->terminar_comandos();
        abertas_na_carga.clear();
        tocadas_na_carga.clear();
        f.carga = std::move(carga_aberta);
    }

    // ------------------------------------------------------------ os números das coisas

    uint32_t coisa_livre() {
        if (coisas_livres.empty()) {
            coisas.mais_um();
            return static_cast<uint32_t>(coisas.size());
        }
        const uint32_t id = coisas_livres.back();
        coisas_livres.pop_back();
        return id;
    }
    void largar_coisa(uint32_t id) {
        Coisa& o = coisas[id - 1];
        esquecer_textura(id);
        soltar_vistas(o);
        {
            const std::lock_guard<std::recursive_mutex> um_por_vez(tranca);
            v.soltar(o.imagem);
        }
        o = Coisa();
        coisas_livres.push_back(id);
    }
    uint32_t unico(std::vector<uint32_t> conteudo, uint32_t classe) {
        conteudo.push_back(classe);
        uint32_t& id = unicos[conteudo];
        if (id) return id;
        const uint32_t novo = coisa_livre();
        Coisa& o = coisas[novo - 1];
        o.r.classe = classe;
        o.r.id = novo;
        const size_t n = (conteudo.size() - 1) * 4;
        if (classe == kFormatoDeVertice) ler_elementos(o, conteudo.data(), n);
        else criar_shader(o, conteudo.data(), n);
        return id = novo;
    }
    void aumentar_volta(size_t n) {
        if (volta.tamanho >= n) return;
        const std::lock_guard<std::recursive_mutex> um_por_vez(tranca);
        v.soltar(volta);  // quem leu por ela já esperou a placa
        volta = Buffer();
        volta = v.buffer(std::max<size_t>(n, 1u << 20), VK_BUFFER_USAGE_TRANSFER_DST_BIT, Placa::Onde::kLer);
    }

    struct Morto {
        uint64_t numero;
        uint32_t imagem, lugar, contagem = 0, hora = 0;
    };
    struct Tanque {
        Buffer b;
        Vagas vagas;
        bool visivel;
    };
    struct Dono {
        Tanque* tanque = nullptr;
        uint64_t em = 0, tamanho = 0;
    };
    std::deque<Morto> mortos;
    std::vector<std::unique_ptr<Tanque>> tanques;
    std::vector<Dono> donos;  // de cada versão
    std::vector<uint32_t> lugares_livres, coisas_livres;
    std::map<std::vector<uint32_t>, uint32_t> unicos;
    std::vector<std::unique_ptr<Caixa>> caixas;
    Caixa* caixa = nullptr;
    Buffer volta;
    std::deque<uint64_t> quadros;
    std::vector<std::unique_ptr<Fatia>> fatias_livres;
    std::vector<std::unique_ptr<Gravador>> gravadores;
    std::deque<std::unique_ptr<Fatia>> voltando;

    std::unique_ptr<Equipe> equipe;
    std::thread entrega;
    std::mutex tranca_da_fila;
    std::condition_variable chegou;
    std::deque<std::unique_ptr<Fatia>> fila;  // na ordem da placa
    std::vector<std::unique_ptr<Fatia>> entregues;
    bool acabou = false;
};

}  // namespace arc

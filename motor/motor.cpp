// A parte de fora do motor: carregar o quadro, repor o ponto de partida, repetir e entregar a imagem.
#include "motor.h"

#include <exception>
#include <new>

#include "equipe.h"
#include "gravador.h"

namespace arc {

struct Motor::Interno : Comum {
    std::unique_ptr<Gravador> principal;
    VkQueryPool relogio = VK_NULL_HANDLE;
    Numeros numeros;

    // Como estavam os alvos quando o quadro começou: a cópia vai para a imagem antes de cada repetição.
    struct Antes {
        VkBuffer de;
        VkImage para;
        VkBufferImageCopy pedaco;
    };
    std::vector<Antes> antes;

    // ------------------------------------------------------------ carregar

    Buffer caixa;                  // por onde o conteúdo passa até a placa
    VkDeviceSize na_caixa = 0;
    VkFormat formato24 = VK_FORMAT_D24_UNORM_S8_UINT;

    void preparar() {
        principal = std::make_unique<Gravador>(*this);
        if (v.tem_relogio) {
            const VkQueryPoolCreateInfo qi = {VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO, nullptr, 0, VK_QUERY_TYPE_TIMESTAMP, 2, 0};
            Placa::exigir(v.CreateQueryPool(v.d, &qi, nullptr, &relogio), "vkCreateQueryPool");
        }
        if (!v.aceita(formato24, VK_FORMAT_FEATURE_DEPTH_STENCIL_ATTACHMENT_BIT | VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT)) formato24 = VK_FORMAT_D32_SFLOAT_S8_UINT;
        criar_moldes();
        amostrador(kLeituraDeFabrica);  // o número 0, para os lugares sem textura
        caixa = v.buffer(16u << 20, VK_BUFFER_USAGE_TRANSFER_SRC_BIT, Placa::Onde::kEscrever);
        zeros = v.buffer(256, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT, Placa::Onde::kEscrever);
        std::memset(zeros.memoria, 0, 256);
        principal->comecar_comandos();
        for (uint32_t i = 0; i < 3; ++i) {
            const Recurso r = {0, kTextura + i, 1, 1, 1, 1, 0, 21, 0, 0, 0};
            nadas[i] = v.imagem(molde_da_imagem(r, VK_FORMAT_B8G8R8A8_UNORM, VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT));
            principal->mudar(nadas[i], VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_UNDEFINED, kGeral);
            limpar_imagem(nadas[i], VK_IMAGE_ASPECT_COLOR_BIT, 1);
            nada[i] = vista(nadas[i], r, VK_FORMAT_B8G8R8A8_UNORM, VK_IMAGE_ASPECT_COLOR_BIT, {});
            principal->mudar(nadas[i], VK_IMAGE_ASPECT_COLOR_BIT, kGeral, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
        }
    }

    static VkImageCreateInfo molde_da_imagem(const Recurso& r, VkFormat f, VkImageUsageFlags uso) {
        VkImageCreateInfo i = {};
        i.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
        i.flags = r.classe == kCubo ? VK_IMAGE_CREATE_CUBE_COMPATIBLE_BIT : 0;
        i.imageType = r.classe == kVolume ? VK_IMAGE_TYPE_3D : VK_IMAGE_TYPE_2D;
        i.format = f;
        i.extent = {r.largura, r.classe == kCubo ? r.largura : r.altura, r.classe == kVolume ? std::max(1u, r.fatias) : 1u};
        i.mipLevels = std::max(1u, r.niveis);
        i.arrayLayers = r.classe == kCubo ? 6 : 1;
        i.samples = VK_SAMPLE_COUNT_1_BIT;
        i.tiling = VK_IMAGE_TILING_OPTIMAL;
        i.usage = uso;
        i.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
        i.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        return i;
    }
    std::vector<VkImageView> vistas;
    // A imagem inteira para ler, ou uma parte dela (`parte` >= 0) para desenhar.
    VkImageView vista(VkImage i, const Recurso& r, VkFormat f, VkImageAspectFlags aspecto, VkComponentMapping troca, int parte = -1) {
        const uint32_t niveis = std::max(1u, r.niveis), p = static_cast<uint32_t>(std::max(parte, 0));
        VkImageViewCreateInfo vi = {};
        vi.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
        vi.image = i;
        vi.viewType = parte >= 0 ? VK_IMAGE_VIEW_TYPE_2D : r.classe == kCubo ? VK_IMAGE_VIEW_TYPE_CUBE : r.classe == kVolume ? VK_IMAGE_VIEW_TYPE_3D : VK_IMAGE_VIEW_TYPE_2D;
        vi.format = f;
        vi.components = troca;
        vi.subresourceRange = parte >= 0 ? VkImageSubresourceRange{aspecto, p % niveis, 1, p / niveis, 1}
                                         : VkImageSubresourceRange{aspecto, 0, niveis, 0, r.classe == kCubo ? 6u : 1u};
        VkImageView w = VK_NULL_HANDLE;
        Placa::exigir(v.CreateImageView(v.d, &vi, nullptr, &w), "vkCreateImageView");
        vistas.push_back(w);
        return w;
    }
    void limpar_imagem(VkImage i, VkImageAspectFlags aspecto, float alfa) {
        const VkImageSubresourceRange tudo = {aspecto, 0, VK_REMAINING_MIP_LEVELS, 0, VK_REMAINING_ARRAY_LAYERS};
        if (aspecto & VK_IMAGE_ASPECT_DEPTH_BIT) {
            const VkClearDepthStencilValue zero = {0, 0};
            v.CmdClearDepthStencilImage(principal->c, i, kGeral, &zero, 1, &tudo);
        } else {
            const VkClearColorValue cor = {{0, 0, 0, alfa}};
            v.CmdClearColorImage(principal->c, i, kGeral, &cor, 1, &tudo);
        }
    }

    void criar(const Recurso& r, const uint8_t* extra, size_t n) {
        coisas.emplace_back();
        Coisa& o = coisas.back();
        switch (r.classe) {
            case kVertices: case kIndices:
                if (!r.largura) return;
                o.buffer = deposito(r.largura);
                if (r.formato == 102) o.indice = VK_INDEX_TYPE_UINT32;
                return;
            case kFormatoDeVertice:
                o.elementos.resize(n / sizeof(Elemento));
                if (n >= sizeof(Elemento)) std::memcpy(o.elementos.data(), extra, o.elementos.size() * sizeof(Elemento));
                while (!o.elementos.empty() && o.elementos.back().fluxo >= kFluxos) o.elementos.pop_back();  // o marcador do fim
                o.serve = true;
                return;
            case kShaderV: case kShaderP: {
                std::vector<uint32_t> codigo(n / 4);
                if (!codigo.empty()) std::memcpy(codigo.data(), extra, codigo.size() * 4);
                const std::string erro = examinar(codigo.data(), codigo.size(), o.shader);
                o.serve = erro.empty() && o.shader.dos_pontos == (r.classe == kShaderP);
                if (!o.serve) problema("um shader usa algo que o motor nao conhece: " + erro);
                return;
            }
            default: break;
        }
        o.formato = formato_de(r.formato);
        if (o.formato.f == VK_FORMAT_D24_UNORM_S8_UINT) o.formato.f = formato24;
        if (o.formato.f == VK_FORMAT_UNDEFINED) return problema("um formato que o motor nao conhece: " + nome_do_formato(r.formato));
        if (r.amostras > 1) problema("um alvo com antisserrilhado (MSAA), que o motor desenha sem");
        o.alvo = e_alvo(r) || o.formato.profundidade;
        VkImageUsageFlags uso = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
        if (o.alvo && o.formato.profundidade) uso |= VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT;
        if (o.alvo && !o.formato.profundidade) uso |= VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
        if (r.classe == kFolha) uso |= VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
        o.imagem = v.imagem(molde_da_imagem(r, o.formato.f, uso));
        const VkImageAspectFlags aspecto = aspecto_de(o);
        o.leitura = vista(o.imagem, r, o.formato.f, aspecto & ~static_cast<VkImageAspectFlags>(VK_IMAGE_ASPECT_STENCIL_BIT), o.formato.leitura);
        if (o.alvo) {
            const uint32_t partes = std::max(1u, r.niveis) * (r.classe == kCubo ? 6 : 1);
            for (uint32_t i = 0; i < partes; ++i) o.partes.push_back(vista(o.imagem, r, o.formato.f, aspecto, {}, static_cast<int>(i)));
        }
        principal->mudar(o.imagem, aspecto, VK_IMAGE_LAYOUT_UNDEFINED, kGeral);
    }
    // Os vértices e os índices do jogo moram juntos em buffers grandes: trocar de um para outro vira só uma
    // conta, sem pedido ao driver.
    Buffer deposito_;
    VkDeviceSize no_deposito = 0;
    Lugar deposito(VkDeviceSize n) {
        if (!deposito_.b || no_deposito + n > deposito_.tamanho) {
            const VkBufferUsageFlags uso = VK_BUFFER_USAGE_TRANSFER_DST_BIT | VK_BUFFER_USAGE_VERTEX_BUFFER_BIT | VK_BUFFER_USAGE_INDEX_BUFFER_BIT;
            deposito_ = v.buffer(std::max(kDeposito, n), uso, Placa::Onde::kNaPlaca);
            no_deposito = 0;
        }
        const Lugar l = {deposito_.b, no_deposito};
        no_deposito = (no_deposito + n + 15) / 16 * 16;
        return l;
    }

    uint8_t* reservar(size_t n, VkDeviceSize& em) {
        na_caixa = (na_caixa + 15) & ~static_cast<VkDeviceSize>(15);
        if (na_caixa + n > caixa.tamanho) {
            principal->enviar(true);
            principal->esperar();
            principal->comecar_comandos();
            na_caixa = 0;
        }
        em = na_caixa;
        na_caixa += n;
        return caixa.memoria + em;
    }
    void encher_buffer(const Lugar& l, const uint8_t* p, size_t n) {
        for (size_t feito = 0; feito < n;) {
            const size_t agora = std::min<size_t>(n - feito, 8u << 20);
            VkDeviceSize em = 0;
            std::memcpy(reservar(agora, em), p + feito, agora);
            const VkBufferCopy copia = {em, l.em + feito, agora};
            v.CmdCopyBuffer(principal->c, caixa.b, l.b, 1, &copia);
            feito += agora;
        }
    }
    // `p` nulo enche de zeros.
    void encher_imagem(const Recurso& r, const Coisa& o, uint32_t face, uint32_t nivel, const uint8_t* p) {
        const uint32_t largura = no_nivel(r.largura, nivel), altura = no_nivel(r.classe == kCubo ? r.largura : r.altura, nivel);
        const uint32_t lado = medida(r.formato).lado, todas = linhas(r.formato, altura), por_linha = bytes_por_linha(r.formato, largura);
        if (!por_linha || por_linha > caixa.tamanho / 2) return problema("uma textura larga demais");
        const uint32_t de_cada_vez = std::max(1u, (8u << 20) / por_linha);
        VkBuffer guardado = VK_NULL_HANDLE;
        if (o.alvo) {
            const Buffer b = v.buffer(static_cast<VkDeviceSize>(todas) * por_linha, VK_BUFFER_USAGE_TRANSFER_DST_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT, Placa::Onde::kNaPlaca);
            encher_buffer({b.b, 0}, p, static_cast<size_t>(todas) * por_linha);
            guardado = b.b;
        }
        for (uint32_t l = 0; l < todas; l += de_cada_vez) {
            const uint32_t n = guardado ? todas : std::min(de_cada_vez, todas - l);
            const size_t bytes = static_cast<size_t>(n) * por_linha;
            VkBufferImageCopy k = {};
            k.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, nivel, r.classe == kCubo ? face : 0, 1};
            k.imageOffset = {0, static_cast<int32_t>(l * lado), r.classe == kVolume ? static_cast<int32_t>(face) : 0};
            k.imageExtent = {largura, std::min(n * lado, altura - l * lado), 1};
            if (guardado) {
                antes.push_back({guardado, o.imagem, k});
                return;
            }
            uint8_t* para = reservar(bytes, k.bufferOffset);
            if (p) std::memcpy(para, p + static_cast<size_t>(l) * por_linha, bytes);
            else std::memset(para, 0, bytes);
            v.CmdCopyBufferToImage(principal->c, caixa.b, o.imagem, kGeral, 1, &k);
        }
    }
    void encher(const Conteudo& k, const uint8_t* p) {
        const Recurso& r = *g.recurso(k.id);
        Coisa& o = coisas[k.id - 1];
        if (o.buffer.b) return encher_buffer(o.buffer, p, r.largura);
        if (!o.imagem || o.formato.profundidade) return;
        ++o.cheias;
        encher_imagem(r, o, k.face, k.nivel, p);
    }

    void terminar_carga() {
        for (size_t i = 0; i < coisas.size(); ++i) {
            const Recurso& r = g.recursos[i];
            Coisa& o = coisas[i];
            if (!o.imagem || o.alvo) continue;
            if (!o.cheias) {  // nada veio no arquivo: zeros, em vez do que sobrou na memória da placa
                const uint32_t faces = r.classe == kCubo ? 6 : 1;
                for (uint32_t n = 0; n < std::max(1u, r.niveis); ++n) {
                    for (uint32_t f = 0; f < (r.classe == kVolume ? no_nivel(r.fatias, n) : faces); ++f) encher_imagem(r, o, f, n, nullptr);
                }
            }
            if (r.classe != kFolha) principal->mudar(o.imagem, VK_IMAGE_ASPECT_COLOR_BIT, kGeral, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
        }
        for (Versao& e : g.versoes) {
            Lugar b = e.id == e.original ? coisas[e.id - 1].buffer : Lugar();
            if (!b.b && !e.bytes.empty()) b = versoes[e.id] = deposito(e.bytes.size());
            if (b.b) {
                principal->barreira();
                encher_buffer(b, e.bytes.data(), e.bytes.size());
            }
            std::vector<uint8_t>().swap(e.bytes);
        }
        principal->enviar(true);
        principal->esperar();
    }

    // Os alvos como estavam quando o quadro começou; os que não vieram no arquivo, em zero.
    void repor() {
        for (const Coisa& o : coisas) {
            if (o.imagem && o.alvo && !o.cheias) limpar_imagem(o.imagem, aspecto_de(o), 0);
        }
        for (const Antes& a : antes) v.CmdCopyBufferToImage(principal->c, a.de, a.para, kGeral, 1, &a.pedaco);
        principal->barreira();
    }

    // Do começo do quadro, com os alvos e os ajustes de quando ele foi gravado. Fica fora da conta.
    void preparar_quadro() {
        numeros = {};
        principal->estado_de_fabrica();
        principal->recomecar();
        principal->comecar_comandos();
        repor();
        principal->executar(g.ajustes, 0);
        principal->enviar(true);
        principal->esperar();
    }
    // Num quadro pequeno, repartir custa mais do que rende.
    bool vale_repartir(unsigned nucleos) {
        if (nucleos < 2) return false;
        if (!desenhos_do_quadro) desenhos_do_quadro = static_cast<size_t>(std::count_if(g.quadro.begin(), g.quadro.end(), [](const Pedido& q) { return e_um_desenho(q.tipo); }));
        return desenhos_do_quadro >= 3 * kDesenhosPorFatia;
    }
    size_t desenhos_do_quadro = 0;

    void repetir(Tempo& t, uint32_t ate, unsigned nucleos) {
        const bool repartir = !ate && vale_repartir(nucleos);
        preparar_quadro();
        const double comecou = agora_ms();
        principal->comecar_comandos();
        principal->comando_novo();
        if (relogio) {
            v.CmdResetQueryPool(principal->c, relogio, 0, 2);
            v.CmdWriteTimestamp2(principal->c, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, relogio, 0);
        }
        if (repartir) {
            principal->enviar(false);
            em_fatias(nucleos);
            principal->comecar_comandos();
        } else {
            principal->executar(g.quadro, ate);
            principal->fechar_etapa();
            numeros = principal->numeros;
        }
        if (relogio) v.CmdWriteTimestamp2(principal->c, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, relogio, 1);
        principal->enviar(true);
        t.cpu_ms = agora_ms() - comecou;
        principal->esperar();
        t.total_ms = agora_ms() - comecou;
        t.placa_ms = -1;
        uint64_t r[2] = {};
        if (relogio && v.GetQueryPoolResults(v.d, relogio, 0, 2, sizeof r, r, 8, VK_QUERY_RESULT_64_BIT) == VK_SUCCESS && r[1] >= r[0]) {
            t.placa_ms = static_cast<double>(r[1] - r[0]) * static_cast<double>(v.dados.limits.timestampPeriod) / 1e6;
        }
        numeros.pipelines = static_cast<uint32_t>(pipelines.size());
    }

    // O quadro cortado em fatias, cada uma gravada por um núcleo. Esta thread anda pelos pedidos só para saber o
    // estado em que cada fatia começa, como faria a thread do jogo, e manda para a placa as que ficam prontas, em ordem.
    struct Fatia {
        std::unique_ptr<Gravador> gravador;
        bool pronta = false;  // só com a tranca da equipe, ou depois dela
        std::exception_ptr erro;
    };
    std::vector<std::unique_ptr<Fatia>> fatias;
    std::unique_ptr<Equipe> equipe;
    void em_fatias(unsigned nucleos) {
        if (!equipe || equipe->tamanho() != nucleos - 1) equipe = std::make_unique<Equipe>(nucleos - 1);
        size_t usadas = 0, enviadas = 0;
        struct Espera {  // aconteça o que for, ninguém pode ficar trabalhando depois daqui
            Interno& i;
            const size_t& usadas;
            ~Espera() {
                while (i.equipe->ajudar()) {}
                i.equipe->esperar([this] { return std::all_of(i.fatias.begin(), i.fatias.begin() + static_cast<std::ptrdiff_t>(usadas), [](const auto& f) { return f->pronta; }); });
            }
        } espera{*this, usadas};
        const auto mandar_prontas = [&] {
            std::vector<VkCommandBuffer> vao;
            equipe->esperar([&] {  // nunca dorme: só olha com a tranca fechada
                for (; enviadas + vao.size() < usadas && fatias[enviadas + vao.size()]->pronta; ) vao.push_back(fatias[enviadas + vao.size()]->gravador->c);
                return true;
            });
            for (size_t i = enviadas; i < enviadas + vao.size(); ++i) {
                if (fatias[i]->erro) std::rethrow_exception(fatias[i]->erro);
            }
            enviadas += vao.size();
            if (!vao.empty()) principal->enviar_estes(vao, VkFence());
        };
        for (size_t de = 0; de < g.quadro.size();) {
            if (usadas == fatias.size()) {
                fatias.push_back(std::make_unique<Fatia>());
                fatias.back()->gravador = std::make_unique<Gravador>(*this);
                fatias.back()->gravador->envia_sozinho = false;
            }
            Fatia& f = *fatias[usadas];
            f.erro = nullptr;
            f.pronta = false;
            f.gravador->estado = principal->estado;
            const size_t ate = principal->seguir(g.quadro, de);
            ++usadas;
            equipe->pedir([this, &f, de, ate] {
                try {
                    f.gravador->gravar(g.quadro, de, ate);
                } catch (...) {
                    f.erro = std::current_exception();
                }
                equipe->esperar([&f] { return f.pronta = true; });
            });
            de = ate;
            mandar_prontas();
        }
        while (enviadas < usadas) {
            if (!equipe->ajudar()) equipe->esperar([&] { return fatias[enviadas]->pronta; });
            mandar_prontas();
        }
        for (size_t i = 0; i < usadas; ++i) {
            const Numeros& n = fatias[i]->gravador->numeros;
            numeros.desenhos += n.desenhos;
            numeros.etapas += n.etapas;
            numeros.trocas_de_pipeline += n.trocas_de_pipeline;
            numeros.trocas_de_textura += n.trocas_de_textura;
            numeros.enviados += n.enviados;
        }
        numeros.fatias = static_cast<uint32_t>(usadas);
    }

    // Depois de um repetir(): os pipelines e os conjuntos de texturas já existem, como num jogo rodando.
    void ensaiar(double& ms, unsigned nucleos) {
        const Numeros antes_dele = numeros;
        const bool repartir = vale_repartir(nucleos);
        struct Volta {
            Placa& v;
            ~Volta() { v.fingir(false); }
        } volta_ao_normal{v};
        v.fingir(true);
        principal->estado_de_fabrica();
        principal->recomecar();
        principal->comecar_comandos();
        principal->executar(g.ajustes, 0);
        principal->proximo = 0;
        const double comecou = agora_ms();
        principal->comecar_comandos();
        principal->comando_novo();
        if (repartir) {
            em_fatias(nucleos);
        } else {
            principal->executar(g.quadro, 0);
            principal->fechar_etapa();
        }
        principal->enviar(true);
        ms = agora_ms() - comecou;
        principal->proximo = 0;
        numeros = antes_dele;
    }

    ImagemGravada imagem(bool do_alvo_atual) {
        ImagemGravada i;
        const Superficie s = do_alvo_atual ? principal->estado.alvo[0] : Superficie{1, 0, 0};
        if (!s.id || coisas.empty() || !coisas[s.id - 1].imagem || coisas[s.id - 1].formato.profundidade) return i;
        const Recurso& r = g.recursos[s.id - 1];
        const VkExtent2D t = tamanho_de(s);
        i.largura = t.width;
        i.altura = t.height;
        i.formato = r.formato;
        i.por_linha = bytes_por_linha(r.formato, t.width);
        i.bytes.resize(static_cast<size_t>(i.por_linha) * i.altura);
        if (volta.tamanho < i.bytes.size()) volta = v.buffer(i.bytes.size(), VK_BUFFER_USAGE_TRANSFER_DST_BIT, Placa::Onde::kLer);
        principal->comecar_comandos();
        VkBufferImageCopy k = {};
        k.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, s.nivel, s.face, 1};
        k.imageExtent = {t.width, t.height, 1};
        v.CmdCopyImageToBuffer(principal->c, coisas[s.id - 1].imagem, kGeral, volta.b, 1, &k);
        VkMemoryBarrier2 m = {};
        m.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER_2;
        m.srcStageMask = VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT;
        m.srcAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT;
        m.dstStageMask = VK_PIPELINE_STAGE_2_HOST_BIT;
        m.dstAccessMask = VK_ACCESS_2_HOST_READ_BIT;
        VkDependencyInfo di = {};
        di.sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO;
        di.memoryBarrierCount = 1;
        di.pMemoryBarriers = &m;
        v.CmdPipelineBarrier2(principal->c, &di);
        principal->enviar(true);
        principal->esperar();
        std::memcpy(i.bytes.data(), volta.memoria, i.bytes.size());
        return i;
    }
    Buffer volta;

    ~Interno() {
        if (!v.d) return;
        v.DeviceWaitIdle(v.d);
        fatias.clear();
        principal.reset();
        for (const auto& p : pipelines) v.DestroyPipeline(v.d, p.second.p, nullptr);
        for (const auto& m : modulos) v.DestroyShaderModule(v.d, m.second, nullptr);
        for (VkDescriptorPool p : panelas) v.DestroyDescriptorPool(v.d, p, nullptr);
        for (VkSampler s : amostradores) v.DestroySampler(v.d, s, nullptr);
        for (VkImageView w : vistas) v.DestroyImageView(v.d, w, nullptr);
        v.DestroyPipelineLayout(v.d, molde, nullptr);
        v.DestroyDescriptorSetLayout(v.d, molde_das_texturas, nullptr);
        v.DestroyDescriptorSetLayout(v.d, molde_dos_ajustes, nullptr);
        v.DestroyQueryPool(v.d, relogio, nullptr);
    }
};

// ---------------------------------------------------------------- a parte de fora

namespace {
template <class F>
std::string cuidar(F f) {
    try {
        return f();
    } catch (const std::bad_alloc&) {
        return "faltou memoria";
    } catch (const std::exception& e) {
        return e.what();
    }
}
}  // namespace

Motor::Motor() : i_(new Interno) {}
Motor::~Motor() = default;

std::string Motor::abrir(bool validar) {
    return cuidar([&] {
        std::string erro = i_->v.abrir(validar);
        if (erro.empty()) i_->preparar();
        return erro;
    });
}

std::string Motor::carregar(std::FILE* f) {
    return cuidar([&] {
        Receptor quem;
        quem.recurso = [&](const Recurso& r, const uint8_t* extra, size_t n) { i_->criar(r, extra, n); };
        quem.conteudo = [&](const Conteudo& c, const uint8_t* p) { i_->encher(c, p); };
        std::string erro = ler_gravacao(f, i_->g, quem);
        if (erro.empty() && (i_->g.recursos.empty() || i_->g.recursos[0].classe != kTela)) erro = "o quadro nao comeca pela tela";
        if (!erro.empty()) return erro;
        for (const Versao& e : i_->g.versoes) i_->original[e.id] = e.original;
        i_->terminar_carga();
        return erro;
    });
}

std::string Motor::repetir(Tempo& t, uint32_t ate, unsigned nucleos) {
    return cuidar([&] {
        i_->repetir(t, ate, nucleos);
        return std::string();
    });
}
unsigned Motor::nucleos_bons() {
    // Metade do que o Windows mostra, porque em geral são dois por núcleo de verdade; e o jogo também precisa deles.
    return std::min(std::max(std::thread::hardware_concurrency() / 2, 2u), 4u);
}
std::string Motor::ensaiar(double& ms, unsigned nucleos) {
    return cuidar([&] {
        i_->ensaiar(ms, nucleos);
        return std::string();
    });
}
ImagemGravada Motor::imagem(bool do_alvo_atual) {
    ImagemGravada i;
    const std::string erro = cuidar([&] {
        i = i_->imagem(do_alvo_atual);
        return std::string();
    });
    if (!erro.empty()) i_->problema(erro);
    return i;
}

std::string Motor::placa() const { return i_->v.dados.deviceName; }
size_t Motor::memoria() const { return i_->v.usada; }
const Numeros& Motor::numeros() const { return i_->numeros; }
const Gravacao& Motor::gravacao() const { return i_->g; }
std::vector<std::string> Motor::problemas() const { return i_->problemas; }
const std::vector<std::string>& Motor::conferencia() const { return i_->v.conferencia; }

}  // namespace arc


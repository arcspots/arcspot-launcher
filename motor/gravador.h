// Um gravador: guarda o estado como o Direct3D 9 e transforma pedidos em comandos do Vulkan. Cada núcleo usa o seu,
// com a própria memória e os próprios comandos. Só o motor.cpp inclui este arquivo.
#pragma once
#include <bitset>

#include "comum.h"

namespace arc {

struct Gravador {
    Comum& comum;
    Placa& v = comum.v;
    const uint8_t* numeros_dos_pedidos = nullptr;  // onde estão os argumentos da lista atual
    Numeros numeros;
    bool envia_sozinho = true;  // manda para a placa no meio do quadro; falso quando outro cuida da ordem

    explicit Gravador(Comum& de_todos) : comum(de_todos) {
        const VkCommandPoolCreateInfo pi = {VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO, nullptr, VK_COMMAND_POOL_CREATE_TRANSIENT_BIT, v.familia};
        Placa::exigir(v.CreateCommandPool(v.d, &pi, nullptr, &panela), "vkCreateCommandPool");
        const VkFenceCreateInfo fi = {VK_STRUCTURE_TYPE_FENCE_CREATE_INFO, nullptr, 0};
        Placa::exigir(v.CreateFence(v.d, &fi, nullptr, &cerca), "vkCreateFence");
    }
    Gravador(const Gravador&) = delete;
    Gravador& operator=(const Gravador&) = delete;
    ~Gravador() {
        v.DestroyFence(v.d, cerca, nullptr);
        v.DestroyCommandPool(v.d, panela, nullptr);
    }

    // ------------------------------------------------------------ comandos

    VkCommandPool panela = VK_NULL_HANDLE;
    std::vector<VkCommandBuffer> comandos;
    size_t proximo = 0;
    VkCommandBuffer c = VK_NULL_HANDLE;
    VkFence cerca = VK_NULL_HANDLE;

    void comecar_comandos() {
        if (proximo == comandos.size()) {
            VkCommandBuffer novo = VK_NULL_HANDLE;
            const VkCommandBufferAllocateInfo ai = {VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, nullptr, panela, VK_COMMAND_BUFFER_LEVEL_PRIMARY, 1};
            Placa::exigir(v.AllocateCommandBuffers(v.d, &ai, &novo), "vkAllocateCommandBuffers");
            comandos.push_back(novo);
        }
        c = comandos[proximo++];
        const VkCommandBufferBeginInfo bi = {VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO, nullptr, VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT, nullptr};
        Placa::exigir(v.BeginCommandBuffer(c, &bi), "vkBeginCommandBuffer");
    }
    void terminar_comandos() { Placa::exigir(v.EndCommandBuffer(c), "vkEndCommandBuffer"); }
    void enviar_estes(const std::vector<VkCommandBuffer>& quais, VkFence avisa) {
        VkSubmitInfo si = {};
        si.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
        si.commandBufferCount = static_cast<uint32_t>(quais.size());
        si.pCommandBuffers = quais.data();
        Placa::exigir(v.QueueSubmit(v.fila, 1, &si, avisa), "vkQueueSubmit");
    }
    void enviar(bool ultimo) {
        terminar_comandos();
        enviar_estes({c}, ultimo ? cerca : VkFence());
    }
    void esperar() {
        Placa::exigir(v.WaitForFences(v.d, 1, &cerca, VK_TRUE, 60000000000ull), "vkWaitForFences");
        Placa::exigir(v.ResetFences(v.d, 1, &cerca), "vkResetFences");
        Placa::exigir(v.ResetCommandPool(v.d, panela, 0), "vkResetCommandPool");
        proximo = 0;
    }
    // Espera tudo que escreveu antes, para tudo que vem depois.
    void barreira() {
        VkMemoryBarrier2 m = {};
        m.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER_2;
        m.srcStageMask = VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT | VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT |
                         VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT;
        m.srcAccessMask = VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT | VK_ACCESS_2_TRANSFER_WRITE_BIT;
        m.dstStageMask = m.srcStageMask | VK_PIPELINE_STAGE_2_VERTEX_SHADER_BIT | VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT |
                         VK_PIPELINE_STAGE_2_VERTEX_INPUT_BIT;
        m.dstAccessMask = VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT;
        VkDependencyInfo di = {};
        di.sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO;
        di.memoryBarrierCount = 1;
        di.pMemoryBarriers = &m;
        v.CmdPipelineBarrier2(c, &di);
    }
    void mudar(VkImage i, VkImageAspectFlags aspecto, VkImageLayout de, VkImageLayout para) {
        VkImageMemoryBarrier2 m = {};
        m.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2;
        m.srcStageMask = m.dstStageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
        m.srcAccessMask = VK_ACCESS_2_MEMORY_WRITE_BIT;
        m.dstAccessMask = VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT;
        m.oldLayout = de;
        m.newLayout = para;
        m.srcQueueFamilyIndex = m.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        m.image = i;
        m.subresourceRange = {aspecto, 0, VK_REMAINING_MIP_LEVELS, 0, VK_REMAINING_ARRAY_LAYERS};
        VkDependencyInfo di = {};
        di.sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO;
        di.imageMemoryBarrierCount = 1;
        di.pImageMemoryBarriers = &m;
        v.CmdPipelineBarrier2(c, &di);
    }

    void limpar_imagem(VkImage i, VkImageAspectFlags aspecto, float alfa) {
        const VkImageSubresourceRange tudo = {aspecto, 0, VK_REMAINING_MIP_LEVELS, 0, VK_REMAINING_ARRAY_LAYERS};
        if (aspecto & VK_IMAGE_ASPECT_DEPTH_BIT) {
            const VkClearDepthStencilValue zero = {0, 0};
            v.CmdClearDepthStencilImage(c, i, kGeral, &zero, 1, &tudo);
        } else {
            const VkClearColorValue cor = {{0, 0, 0, alfa}};
            v.CmdClearColorImage(c, i, kGeral, &cor, 1, &tudo);
        }
    }
    // O que não depende de nenhum quadro. Os comandos ficam por enviar.
    void preparar_vazios() {
        if (!v.aceita(comum.formato24, VK_FORMAT_FEATURE_DEPTH_STENCIL_ATTACHMENT_BIT | VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT)) comum.formato24 = VK_FORMAT_D32_SFLOAT_S8_UINT;
        comum.criar_moldes();
        comum.amostrador(kLeituraDeFabrica);  // o número 0, para os lugares sem textura
        comum.zeros = v.buffer(256, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT, Placa::Onde::kEscrever);
        std::memset(comum.zeros.memoria, 0, 256);
        comecar_comandos();
        for (uint32_t i = 0; i < 3; ++i) {
            const Recurso r = {0, kTextura + i, 1, 1, 1, 1, 0, 21, 0, 0, 0};
            comum.nadas[i] = v.imagem(Comum::molde_da_imagem(r, VK_FORMAT_B8G8R8A8_UNORM, VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT));
            mudar(comum.nadas[i], VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_UNDEFINED, kGeral);
            limpar_imagem(comum.nadas[i], VK_IMAGE_ASPECT_COLOR_BIT, 1);
            comum.nada[i] = comum.vista(comum.nadas[i], r, VK_FORMAT_B8G8R8A8_UNORM, VK_IMAGE_ASPECT_COLOR_BIT, {});
            mudar(comum.nadas[i], VK_IMAGE_ASPECT_COLOR_BIT, kGeral, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
        }
    }

    // ------------------------------------------------------------ o que muda a cada desenho

    // Pedaços de memória que o processador escreve e a placa lê, usados de novo a cada repetição.
    struct Pedaco {
        Buffer b;
        VkDescriptorSet ajustes;
    };
    std::vector<Pedaco> pedacos;
    size_t pedaco = 0, pedaco_dos_ajustes = 0;
    VkDeviceSize no_pedaco = 0;
    VkDeviceSize maior_bloco() const { return (std::max(kNossosDosVertices + kAjustesDosVertices, kNossosDosPontos + kAjustesDosPontos)) * 16; }

    // Garante que cabem `n` bytes no pedaço atual; senão, passa para o próximo.
    void abrir_espaco(VkDeviceSize n) {
        const VkDeviceSize passo = std::max<VkDeviceSize>(v.dados.limits.minUniformBufferOffsetAlignment, 16);
        no_pedaco = (no_pedaco + passo - 1) / passo * passo;
        while (pedaco < pedacos.size() && no_pedaco + n > pedacos[pedaco].b.tamanho) {
            ++pedaco;
            no_pedaco = 0;
        }
        if (pedaco < pedacos.size()) return;
        const VkBufferUsageFlags uso = VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT | VK_BUFFER_USAGE_VERTEX_BUFFER_BIT | VK_BUFFER_USAGE_INDEX_BUFFER_BIT;
        const Pedaco p = {comum.buffer_novo(std::max(comum.pedaco_novo, n), uso, Placa::Onde::kEscreverSempre), comum.conjunto(comum.molde_dos_ajustes)};
        const VkDescriptorBufferInfo bi[] = {{p.b.b, 0, (kNossosDosVertices + kAjustesDosVertices) * 16}, {p.b.b, 0, (kNossosDosPontos + kAjustesDosPontos) * 16}};
        VkWriteDescriptorSet w[2] = {};
        for (uint32_t i = 0; i < 2; ++i) {
            w[i].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
            w[i].dstSet = p.ajustes;
            w[i].dstBinding = i;
            w[i].descriptorCount = 1;
            w[i].descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC;
            w[i].pBufferInfo = &bi[i];
        }
        v.UpdateDescriptorSets(v.d, 2, w, 0, nullptr);
        pedacos.push_back(p);
    }
    // `cabe`: quanto precisa existir depois do começo, mesmo que não seja escrito.
    uint8_t* mandar(size_t n, size_t cabe, uint32_t& em) {
        abrir_espaco(std::max(n, cabe));
        em = static_cast<uint32_t>(no_pedaco);
        no_pedaco += n;
        numeros.enviados += n;
        return pedacos[pedaco].b.memoria + em;
    }

    // Cópias do que já foi pedido ao Comum, para não disputar a tranca a cada desenho.
    std::unordered_map<Texturas, VkDescriptorSet, Embaralhar> texturas_minhas;
    VkDescriptorSet texturas(const Texturas& t) {
        VkDescriptorSet& s = texturas_minhas[t];
        return s ? s : s = comum.texturas(t);
    }
    uint32_t geracao = 0;  // do Comum, quando a cópia começou
    std::unordered_map<Chave, Comum::Pronto, Embaralhar> pipelines_meus;
    const Comum::Pronto& pipeline(const Chave& k) {
        Comum::Pronto& p = pipelines_meus[k];
        return p.p ? p : p = comum.pipeline(k);
    }

    // ------------------------------------------------------------ o estado, como o Direct3D 9 guarda

    enum Sujo : uint32_t {
        kPipeline = 1, kSujoTexturas = 2, kAjustesV = 4, kAjustesP = 8, kSujoFluxos = 16, kSujoIndices = 32, kFundo = 64, kJanela = 128, kCorFixa = 256,
        kLado = 512, kSujoShaders = 1024, kTudo = 2047
    };
    struct Estado {
        uint32_t rs[256];
        uint32_t ts[8][33];
        JeitoDeLer ler[kLugares];
        uint32_t textura[kLugares];
        Superficie alvo[4], fundo;
        uint32_t vertices, pontos, formato, fvf, indices;
        Fluxo fluxo[kFluxos];
        VkBuffer solto;  // DrawPrimitiveUP: os vértices vieram junto com o pedido
        VkDeviceSize solto_em;
        float cv[kNossosDosVertices + kAjustesDosVertices][4];
        float cp[kNossosDosPontos + kAjustesDosPontos][4];
        Matriz mundo, vista, projecao;
        float material[17];
        uint32_t janela[6];   // D3DVIEWPORT9
        int32_t recorte[4];
    } estado = {};
    uint32_t sujo = kTudo;

    static void de_fabrica(Estado& estado) {
        estado = Estado();
        const std::pair<uint32_t, uint32_t> comeco[] = {
            {rsZ, 1}, {rsPreencher, 3}, {rsZEscreve, 1}, {rsOrigem, 2}, {rsDestino, 1}, {rsCorte, 3}, {rsZCompara, 4}, {rsAlfaCompara, 8}, {rsEstencilFalha, 1},
            {rsEstencilZ, 1}, {rsEstencilPassa, 1}, {rsEstencilCompara, 8}, {rsEstencilLe, ~0u}, {rsEstencilEscreve, ~0u}, {rsLuz, 1}, {rsMascara0, 15},
            {rsMisturaOp, 1}, {rsVerso, 1}, {rsVerso + 1, 1}, {rsVerso + 2, 1}, {rsVerso + 3, 8}, {rsMascara1, 15}, {rsMascara1 + 1, 15}, {rsMascara1 + 2, 15},
            {rsFatorFixo, ~0u}, {rsOrigemAlfa, 2}, {rsDestinoAlfa, 1}, {rsMisturaAlfaOp, 1}};
        for (const auto& p : comeco) estado.rs[p.first] = p.second;
        for (uint32_t i = 0; i < 8; ++i) {
            const uint32_t t[] = {0, i ? 1u : 4u, 2, 1, i ? 1u : 2u, 2, 1};
            std::memcpy(estado.ts[i], t, sizeof t);
        }
        for (JeitoDeLer& j : estado.ler) j = kLeituraDeFabrica;
        for (Fluxo& f : estado.fluxo) f.frequencia = 1;
        estado.mundo = estado.vista = estado.projecao = kIdentidade;
    }
    void estado_de_fabrica() {
        de_fabrica(estado);
        sujo = kTudo;
    }

    static uint32_t o_que_suja(uint32_t rs) {
        switch (rs) {
            case rsZ: case rsZEscreve: case rsZCompara: case rsEstencil: case rsEstencilFalha: case rsEstencilZ: case rsEstencilPassa: case rsEstencilCompara:
            case rsEstencilValor: case rsEstencilLe: case rsEstencilEscreve: case rsDoisLados: case rsVerso: case rsVerso + 1: case rsVerso + 2: case rsVerso + 3:
            case rsInclinado: case rsAfastado:
                return kFundo;
            case rsCorte: return kLado;
            case rsRecorte: return kJanela;
            case rsFatorFixo: return kCorFixa;
            case rsAlfaLimite: return kAjustesP;
            case rsPlanos: return kPipeline | kAjustesV;
            case rsLuz: case rsAmbiente: return kPipeline | kAjustesV;
            case rsTesteDeAlfa: case rsAlfaCompara: case rsMistura: case rsOrigem: case rsDestino: case rsMisturaOp: case rsAlfaSeparado: case rsOrigemAlfa:
            case rsDestinoAlfa: case rsMisturaAlfaOp: case rsMascara0: case rsMascara1: case rsMascara1 + 1: case rsMascara1 + 2:
                return kPipeline;
            default: return 0;
        }
    }

    // ------------------------------------------------------------ etapas: os alvos em uso

    bool aberta = false;          // entre CmdBeginRendering e CmdEndRendering
    uint32_t etapa = 0;           // cresce a cada barreira
    // O jogo às vezes lê, num shader, a mesma profundidade que está testando. Aí a etapa abre avisando que não grava
    // nela. Sem o aviso, o fim da etapa conta como uma gravação, que o Vulkan não deixa misturar com a leitura.
    bool fundo_so_lido = false;
    void preparar_fundo(bool le, bool grava) {
        if (grava ? !fundo_so_lido : fundo_so_lido || !le) return;
        fechar_etapa();
        fundo_so_lido = !grava;
    }
    std::vector<uint32_t> escrito;  // de cada recurso, em que etapa este gravador desenhou nele por último
    uint32_t desenhos_no_envio = 0;
    VkExtent2D area = {};
    // O que o comando atual já tem ligado. Um comando novo começa sem nada.
    struct Ligado {
        VkPipeline pipeline = VK_NULL_HANDLE;
        VkDescriptorSet texturas = VK_NULL_HANDLE, ajustes = VK_NULL_HANDLE;
        VkBuffer fluxo[kFluxos + 1] = {}, indices = VK_NULL_HANDLE;
        VkDeviceSize em[kFluxos + 1] = {}, passo[kFluxos + 1] = {};
        VkIndexType tipo_dos_indices = VK_INDEX_TYPE_UINT16;
        uint32_t figura = ~0u, fundo[10] = {~0u, ~0u, ~0u, ~0u, ~0u, ~0u, ~0u, ~0u, ~0u, ~0u};
    } ligado;
    uint32_t fluxos_lidos = 0;  // pelo pipeline ligado
    uint32_t inicio_v = 0, inicio_p = 0, dono_dos_v = 0, dono_dos_p = 0;
    // Quais c o jogo mudou desde a última vez que foram para a placa.
    std::bitset<kAjustesDosVertices> mudou_v;
    std::bitset<kAjustesDosPontos> mudou_p;
    void comando_novo() {
        ligado = {};
        sujo |= kPipeline | kFundo | kJanela | kCorFixa | kLado | kSujoFluxos | kSujoIndices;
    }

    // As contagens de pontos em andamento. No Vulkan só cabe uma pergunta de cada vez, dentro de uma etapa só:
    // cada trecho vira uma pergunta, somada em todas as contagens abertas nele.
    std::vector<uint32_t> contando;
    uint32_t pergunta = Comum::kSemPergunta;
    void abrir_pergunta() {
        if (contando.empty() || pergunta != Comum::kSemPergunta) return;
        pergunta = comum.pergunta_nova(contando);
        if (pergunta != Comum::kSemPergunta) v.CmdBeginQuery(c, comum.pontos, pergunta, VK_QUERY_CONTROL_PRECISE_BIT);
    }
    void fechar_pergunta() {
        if (pergunta != Comum::kSemPergunta) v.CmdEndQuery(c, comum.pontos, pergunta);
        pergunta = Comum::kSemPergunta;
    }
    void contar(uint32_t qual, bool comeca) {
        if (aberta) fechar_pergunta();
        if (comeca) contando.push_back(qual);
        else contando.erase(std::remove(contando.begin(), contando.end(), qual), contando.end());
        if (aberta) abrir_pergunta();
    }

    void fechar_etapa() {
        if (!aberta) return;
        fechar_pergunta();
        v.CmdEndRendering(c);
        aberta = false;
        barreira();
        ++etapa;
        if (!envia_sozinho || desenhos_no_envio < kDesenhosPorEnvio) return;
        enviar(false);
        comecar_comandos();
        desenhos_no_envio = 0;
        comando_novo();
    }
    bool abrir_etapa() {
        if (aberta) return true;
        VkRenderingAttachmentInfo cores[4] = {}, fundo = {}, estencil = {};
        area = {UINT32_MAX, UINT32_MAX};
        const auto por = [&](const Superficie& s, VkRenderingAttachmentInfo& a) {
            a.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
            a.imageView = comum.parte_de(s);
            a.imageLayout = kGeral;
            a.loadOp = VK_ATTACHMENT_LOAD_OP_LOAD;
            a.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
            if (!a.imageView) return;
            const VkExtent2D t = comum.tamanho_de(s);
            area = {std::min(area.width, t.width), std::min(area.height, t.height)};
        };
        for (int i = 0; i < 4; ++i) por(estado.alvo[i], cores[i]);
        por(estado.fundo, fundo);
        estencil = fundo;  // os shaders só leem a profundidade: o estêncil pode ser gravado ao mesmo tempo
        if (fundo_so_lido) fundo.storeOp = VK_ATTACHMENT_STORE_OP_NONE;
        if (area.width == UINT32_MAX) return false;
        VkRenderingInfo ri = {};
        ri.sType = VK_STRUCTURE_TYPE_RENDERING_INFO;
        ri.renderArea = {{0, 0}, area};
        ri.layerCount = 1;
        ri.colorAttachmentCount = 4;
        ri.pColorAttachments = cores;
        if (fundo.imageView) {
            ri.pDepthAttachment = &fundo;
            if (comum.coisas[estado.fundo.id - 1].formato.f != VK_FORMAT_D16_UNORM) ri.pStencilAttachment = &estencil;
        }
        v.CmdBeginRendering(c, &ri);
        aberta = true;
        abrir_pergunta();
        ++numeros.etapas;
        sujo |= kJanela | kPipeline;
        return true;
    }

    // Onde dá para pintar: a janela, dentro do alvo, e dentro do recorte quando ele está ligado.
    VkRect2D onde_pinta() const {
        int64_t x0 = estado.janela[0], y0 = estado.janela[1], x1 = x0 + estado.janela[2], y1 = y0 + estado.janela[3];
        if (estado.rs[rsRecorte]) {
            x0 = std::max<int64_t>(x0, estado.recorte[0]);
            y0 = std::max<int64_t>(y0, estado.recorte[1]);
            x1 = std::min<int64_t>(x1, estado.recorte[2]);
            y1 = std::min<int64_t>(y1, estado.recorte[3]);
        }
        x1 = std::min<int64_t>(x1, area.width);
        y1 = std::min<int64_t>(y1, area.height);
        x0 = std::min(x0, x1 = std::max<int64_t>(x1, 0));
        y0 = std::min(y0, y1 = std::max<int64_t>(y1, 0));
        return {{static_cast<int32_t>(x0), static_cast<int32_t>(y0)}, {static_cast<uint32_t>(x1 - x0), static_cast<uint32_t>(y1 - y0)}};
    }

    void limpar(const uint32_t* u, const uint8_t* p) {  // quantos, o quê, cor, profundidade, estêncil, retângulos
        if (u[1] & 2) preparar_fundo(false, true);
        if (!abrir_etapa()) return;
        VkClearAttachment a[5] = {};
        uint32_t n = 0;
        if (u[1] & 1) {
            const std::array<float, 4> cor = cor_de(u[2]);
            for (uint32_t i = 0; i < 4; ++i) {
                if (!comum.parte_de(estado.alvo[i])) continue;
                a[n].aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
                a[n].colorAttachment = i;
                std::memcpy(a[n++].clearValue.color.float32, cor.data(), 16);
                escrito[estado.alvo[i].id - 1] = etapa;
            }
        }
        if ((u[1] & 6) && comum.parte_de(estado.fundo)) {
            const Comum::Coisa& o = comum.coisas[estado.fundo.id - 1];
            a[n].aspectMask = (u[1] & 6) & comum.aspecto_de(o);  // D3DCLEAR e VkImageAspect usam os mesmos dois bits
            a[n].clearValue.depthStencil = {std::min(std::max(como_real(u[3]), 0.f), 1.f), u[4] & 255};
            if (a[n].aspectMask) ++n;
            if (u[1] & 2) escrito[estado.fundo.id - 1] = etapa;
        }
        const VkRect2D limite = onde_pinta();
        std::vector<VkClearRect> onde;
        for (uint32_t i = 0; i < std::max(1u, u[0]); ++i) {
            VkRect2D q = limite;
            if (u[0]) {
                const auto r = ler_em<std::array<int32_t, 4>>(p, 20 + i * 16);
                const int32_t x0 = std::max(r[0], q.offset.x), y0 = std::max(r[1], q.offset.y);
                const int32_t x1 = std::min(r[2], q.offset.x + static_cast<int32_t>(q.extent.width)), y1 = std::min(r[3], q.offset.y + static_cast<int32_t>(q.extent.height));
                q = {{x0, y0}, {static_cast<uint32_t>(std::max(0, x1 - x0)), static_cast<uint32_t>(std::max(0, y1 - y0))}};
            }
            if (q.extent.width && q.extent.height) onde.push_back({q, 0, 1});
        }
        if (n && !onde.empty()) v.CmdClearAttachments(c, n, a, static_cast<uint32_t>(onde.size()), onde.data());
    }

    void copiar(const uint8_t* p) {  // StretchRect
        const auto de = ler_em<Superficie>(p), para = ler_em<Superficie>(p, 32);
        if (!de.id || !para.id) return;
        const Comum::Coisa &a = comum.coisas[de.id - 1], &b = comum.coisas[para.id - 1];
        if (!a.imagem || !b.imagem) return;
        if (!b.geral) return comum.problema("uma copia para uma textura comum");
        if (a.formato.profundidade || b.formato.profundidade) return comum.problema("uma copia de profundidade");
        fechar_etapa();
        const auto canto = [&](const Superficie& s, size_t em) {
            const VkExtent2D t = comum.tamanho_de(s);
            if (ler_em<uint32_t>(p, em)) return ler_em<std::array<int32_t, 4>>(p, em + 4);
            return std::array<int32_t, 4>{0, 0, static_cast<int32_t>(t.width), static_cast<int32_t>(t.height)};
        };
        const std::array<int32_t, 4> ra = canto(de, 12), rb = canto(para, 44);
        if (!a.geral) mudar(a.imagem, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, kGeral);
        const VkImageSubresourceLayers sa = {VK_IMAGE_ASPECT_COLOR_BIT, de.nivel, de.face, 1}, sb = {VK_IMAGE_ASPECT_COLOR_BIT, para.nivel, para.face, 1};
        if (a.formato.f == b.formato.f && ra[2] - ra[0] == rb[2] - rb[0] && ra[3] - ra[1] == rb[3] - rb[1]) {
            const VkImageCopy k = {sa, {ra[0], ra[1], 0}, sb, {rb[0], rb[1], 0}, {static_cast<uint32_t>(ra[2] - ra[0]), static_cast<uint32_t>(ra[3] - ra[1]), 1}};
            v.CmdCopyImage(c, a.imagem, kGeral, b.imagem, kGeral, 1, &k);
        } else {
            const VkImageBlit k = {sa, {{ra[0], ra[1], 0}, {ra[2], ra[3], 1}}, sb, {{rb[0], rb[1], 0}, {rb[2], rb[3], 1}}};
            v.CmdBlitImage(c, a.imagem, kGeral, b.imagem, kGeral, 1, &k, ler_em<uint32_t>(p, 64) >= 2 ? VK_FILTER_LINEAR : VK_FILTER_NEAREST);
        }
        if (!a.geral) mudar(a.imagem, VK_IMAGE_ASPECT_COLOR_BIT, kGeral, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
        barreira();
        ++etapa;
    }

    void pintar(const uint8_t* p) {  // ColorFill
        const auto s = ler_em<Superficie>(p);
        const Superficie antigos[] = {estado.alvo[0], estado.alvo[1], estado.alvo[2], estado.alvo[3], estado.fundo};
        if (!comum.parte_de(s) || comum.coisas[s.id - 1].formato.profundidade) return comum.problema("uma pintura fora de um alvo");
        fechar_etapa();
        for (Superficie& a : estado.alvo) a = {};
        estado.fundo = {};
        estado.alvo[0] = s;
        const VkExtent2D t = comum.tamanho_de(s);
        uint32_t janela[6], recorta = estado.rs[rsRecorte];
        std::memcpy(janela, estado.janela, sizeof janela);
        estado.janela[0] = estado.janela[1] = estado.rs[rsRecorte] = 0;
        estado.janela[2] = t.width;
        estado.janela[3] = t.height;
        uint32_t pedido[9] = {ler_em<uint32_t>(p, 12) ? 1u : 0u, 1, ler_em<uint32_t>(p, 32), 0, 0};
        std::memcpy(pedido + 5, p + 16, 16);
        limpar(pedido, reinterpret_cast<const uint8_t*>(pedido));
        fechar_etapa();
        std::copy(antigos, antigos + 4, estado.alvo);
        estado.fundo = antigos[4];
        std::memcpy(estado.janela, janela, sizeof janela);
        estado.rs[rsRecorte] = recorta;
    }

    // ------------------------------------------------------------ desenhar

    // O shader e o formato deste desenho: os do jogo, ou os que fazemos para os desenhos sem shader.
    uint32_t vs = 0, ps = 0, formato = 0;
    bool com_fixa = false;

    bool servem = false, so_do_jogo = false;  // `so_do_jogo`: os dois shaders vieram dele, e só eles decidem
    bool escolher_shaders() {
        if (!(sujo & kSujoShaders) && so_do_jogo) return servem;
        so_do_jogo = false;
        vs = estado.vertices;
        ps = estado.pontos;
        formato = estado.formato ? estado.formato : estado.fvf ? comum.formato_da_fvf(estado.fvf) : 0;
        com_fixa = false;
        const Comum::Coisa* f = comum.coisa(formato);
        if (!f || !f->serve) return comum.problema("um desenho sem formato de vertice"), false;
        const bool na_tela = std::any_of(f->elementos.begin(), f->elementos.end(), [](const Elemento& q) { return q.uso == 9; });
        if (na_tela) vs = 0;  // com a posição pronta, o Direct3D 9 não roda o shader de vértices
        if (!vs || !ps) {
            Fixa x;
            x.ja_na_tela = na_tela;
            for (const Elemento& q : f->elementos) {
                if (q.uso == 10 && q.numero == 0) x.com_cor = true;
                if (q.uso == 10 && q.numero == 1) x.com_brilho = true;
                if (q.uso == 5 && q.numero < 8) x.texturas |= 1u << q.numero;
                if (q.uso == 3 && !vs && estado.rs[rsLuz]) comum.problema("um desenho sem shader com luzes");
            }
            x.com_luz = estado.rs[rsLuz] && !x.ja_na_tela;
            const uint32_t* t = estado.ts[0];
            if (!ps) x.cor = t[1], x.cor1 = t[2], x.cor2 = t[3], x.alfa = t[4], x.alfa1 = t[5], x.alfa2 = t[6];
            // Sem textura no lugar 0, o estágio não faz nada: sai a cor do vértice.
            const bool le = (x.cor != 3 && x.cor1 == 2) || (x.cor != 2 && x.cor2 == 2) || (x.alfa != 3 && x.alfa1 == 2) || (x.alfa != 2 && x.alfa2 == 2);
            if (!ps && le && !estado.textura[0]) x.cor = x.alfa = 2, x.cor1 = x.alfa1 = 0;
            if (!ps && estado.ts[1][1] != 1) comum.problema("um desenho sem shader com varias texturas");
            if (estado.rs[rsNevoa] && !ps) comum.problema("um desenho sem shader com nevoa");
            const uint32_t id = comum.shaders_fixos(x);
            if (!vs) com_fixa = true, vs = id;
            if (!ps) ps = id + 1;
        }
        so_do_jogo = !com_fixa && ps == estado.pontos;
        return servem = comum.coisa(vs)->serve && comum.coisa(ps)->serve;
    }

    void ajustes_da_fixa(float (&k)[kAjustesDaFixa][4]) const {
        const Comum::Coisa* f = comum.coisa(formato);
        const bool na_tela = std::any_of(f->elementos.begin(), f->elementos.end(), [](const Elemento& q) { return q.uso == 9; });
        if (na_tela) {
            const float x = static_cast<float>(estado.janela[0]), y = static_cast<float>(estado.janela[1]);
            const float l = static_cast<float>(std::max(1u, estado.janela[2])), a = static_cast<float>(std::max(1u, estado.janela[3]));
            const float t[] = {2 / l, -2 / a, -1 - 2 * x / l, 1 + 2 * y / a};
            std::memcpy(k[0], t, sizeof t);
        } else {
            const Matriz m = vezes(vezes(estado.mundo, estado.vista), estado.projecao);
            for (size_t i = 0; i < 16; ++i) k[i % 4][i / 4] = m[i];
        }
        const std::array<float, 4> ambiente = cor_de(estado.rs[rsAmbiente]);
        // D3DMATERIAL9: difusa, ambiente, brilho e luz própria, quatro números cada. Sem lâmpadas, sobram duas.
        for (size_t i = 0; i < 3; ++i) k[4][i] = std::min(1.f, estado.material[13 + i] + estado.material[4 + i] * ambiente[i]);
    }

    // Os ajustes que cada shader lê, juntos e na ordem em que o código dele espera.
    static void juntar(float* para, const float (*de)[4], const std::vector<uint32_t>& quais) {
        for (const uint32_t c_ : quais) {
            std::memcpy(para, de[c_], 16);
            para += 4;
        }
    }
    template <size_t N>
    static bool mudou_um(const std::bitset<N>& mudou, const Shader& s) {
        if (mudou.none()) return false;
        if (s.por_endereco) return true;
        return std::any_of(s.lidos.begin(), s.lidos.end(), [&](uint32_t r) { return mudou[r]; });
    }
    void mandar_ajustes() {
        const Shader &sv = comum.coisa(vs)->shader, &sp = comum.coisa(ps)->shader;
        if (dono_dos_v != vs || com_fixa || mudou_um(mudou_v, sv)) sujo |= kAjustesV;
        if (dono_dos_p != ps || mudou_um(mudou_p, sp)) sujo |= kAjustesP;
        if (sujo & (kAjustesV | kAjustesP)) {
            // Os dois precisam estar no mesmo pedaço de memória; se ele mudou, os dois vão de novo.
            abrir_espaco(2 * maior_bloco() + 1024);
            if (pedaco != pedaco_dos_ajustes) sujo |= kAjustesV | kAjustesP;
            pedaco_dos_ajustes = pedaco;
        }
        if (sujo & kAjustesV) {
            float* m = reinterpret_cast<float*>(mandar((kNossosDosVertices + sv.lidos.size()) * 16, static_cast<size_t>(maior_bloco()), inicio_v));
            std::memcpy(m, estado.cv, kNossosDosVertices * 16);
            m += kNossosDosVertices * 4;
            if (com_fixa) {
                float k[kAjustesDaFixa][4] = {};
                ajustes_da_fixa(k);
                juntar(m, k, sv.lidos);
            } else if (sv.por_endereco) {  // todos, com os números escritos no próprio shader no meio
                std::memcpy(m, estado.cv[kNossosDosVertices], sv.lidos.size() * 16);
                for (const Shader::Fixo& f : sv.fixos) std::memcpy(m + f.qual * 4, f.v.data(), 16);
            } else {
                juntar(m, estado.cv + kNossosDosVertices, sv.lidos);
            }
            dono_dos_v = vs;
            mudou_v.reset();
        }
        if (sujo & kAjustesP) {
            float* m = reinterpret_cast<float*>(mandar((kNossosDosPontos + sp.lidos.size()) * 16, static_cast<size_t>(maior_bloco()), inicio_p));
            const float nosso[4] = {static_cast<float>(estado.rs[rsAlfaLimite] & 255) / 255, 0, 0, 0};
            std::memcpy(m, nosso, 16);
            juntar(m + kNossosDosPontos * 4, estado.cp + kNossosDosPontos, sp.lidos);
            dono_dos_p = ps;
            mudou_p.reset();
        }
        if ((sujo & (kAjustesV | kAjustesP)) || !ligado.ajustes) {
            const uint32_t inicios[] = {inicio_v, inicio_p};
            ligado.ajustes = pedacos[pedaco_dos_ajustes].ajustes;
            v.CmdBindDescriptorSets(c, VK_PIPELINE_BIND_POINT_GRAPHICS, comum.molde, 0, 1, &ligado.ajustes, 2, inicios);
        }
    }

    // As texturas que os dois shaders leem, e quais delas são também alvos.
    uint32_t amostrador_de[kLugares] = {};  // número mais um; 0 é por descobrir
    std::vector<uint32_t> alvos_lidos;
    VkDescriptorSet texturas_do_desenho = VK_NULL_HANDLE;
    void juntar_texturas() {
        const Shader &sv = comum.coisa(vs)->shader, &sp = comum.coisa(ps)->shader;
        Texturas t = {};
        alvos_lidos.clear();
        for (uint32_t i = 0; i < kLugares; ++i) {
            const Shader& s = i < 16 ? sp : sv;
            const uint32_t n = i < 16 ? i : i - 16;
            if (!(s.texturas >> n & 1)) {
                t[i] = 1u << 8;
                continue;
            }
            const uint32_t id = estado.textura[i], forma = s.formas[n];
            const uint32_t classe = kTextura + forma - 2;  // plana, cubo e volume, na mesma ordem
            const bool existe = id && comum.coisas[id - 1].leitura && comum.coisas[id - 1].r.classe == classe;
            if (!amostrador_de[i]) amostrador_de[i] = comum.amostrador(estado.ler[i]) + 1;
            t[i] = (existe ? id + 3 : forma - 1) << 8 | (amostrador_de[i] - 1);
            if (existe && comum.coisas[id - 1].alvo) alvos_lidos.push_back(id - 1);
        }
        texturas_do_desenho = texturas(t);
    }

    Chave chave(uint32_t d3d_figura, bool com_indices) const {
        Chave k = {};
        k.vertices = vs;
        k.pontos = ps;
        k.formato = formato;
        if (com_indices) {
            for (uint32_t i = 0; i < kFluxos; ++i) k.por_instancia |= (estado.fluxo[i].frequencia >> 31) << i;
        }
        const uint32_t* rs = estado.rs;
        if (rs[rsMistura]) {
            const bool separado = rs[rsAlfaSeparado] != 0;
            k.mistura = 1 | (rs[rsOrigem] & 15) << 1 | (rs[rsDestino] & 15) << 5 | (rs[rsMisturaOp] & 7) << 9 |
                        (rs[separado ? rsOrigemAlfa : rsOrigem] & 15) << 12 | (rs[separado ? rsDestinoAlfa : rsDestino] & 15) << 16 |
                        (rs[separado ? rsMisturaAlfaOp : rsMisturaOp] & 7) << 20;
        }
        k.mascaras = (rs[rsMascara0] & 15) | (rs[rsMascara1] & 15) << 4 | (rs[rsMascara1 + 1] & 15) << 8 | (rs[rsMascara1 + 2] & 15) << 12;
        k.familia = familia_da_figura(d3d_figura);
        k.planos = com_fixa ? 0 : rs[rsPlanos] & 63;
        k.teste_de_alfa = rs[rsTesteDeAlfa] ? rs[rsAlfaCompara] : 8;
        for (uint32_t i = 0; i < 4; ++i) {
            if (!comum.parte_de(estado.alvo[i])) continue;
            const Formato& f = comum.coisas[estado.alvo[i].id - 1].formato;
            const uint32_t d3d = comum.coisas[estado.alvo[i].id - 1].r.formato;
            k.cores[i] = static_cast<uint32_t>(f.f) | (d3d == 22 || d3d == 33 ? 1u << 31 : 0);
            if (i == 0 && k.teste_de_alfa != 8) k.bits_do_alfa = f.bits_do_alfa;
        }
        if (comum.parte_de(estado.fundo)) k.profundidade = comum.coisas[estado.fundo.id - 1].formato.f;
        return k;
    }

    // Só pede o que mudou: a cada pedido o driver trabalha, mesmo quando o valor é o mesmo.
    void ajustar_fundo() {
        const uint32_t* rs = estado.rs;
        const bool tem = comum.parte_de(estado.fundo) != VK_NULL_HANDLE, z = tem && rs[rsZ], estencil = tem && rs[rsEstencil];
        uint32_t (&antes_)[10] = ligado.fundo;
        const auto mudou = [&](size_t qual, uint32_t valor) { return antes_[qual] != valor ? antes_[qual] = valor, true : false; };
        if (mudou(0, z)) v.CmdSetDepthTestEnable(c, z);
        if (mudou(1, z && rs[rsZEscreve])) v.CmdSetDepthWriteEnable(c, z && rs[rsZEscreve]);
        if (mudou(2, rs[rsZCompara])) v.CmdSetDepthCompareOp(c, comparacao(rs[rsZCompara]));
        if (mudou(3, estencil)) v.CmdSetStencilTestEnable(c, estencil);
        const auto junto = [&](uint32_t de) { return (rs[de] & 15) | (rs[de + 1] & 15) << 4 | (rs[de + 2] & 15) << 8 | (rs[de + 3] & 15) << 12; };
        const uint32_t frente = junto(rsEstencilFalha), verso = rs[rsDoisLados] ? junto(rsVerso) : frente;
        if (mudou(4, frente | verso << 16)) {
            const auto lado = [&](VkStencilFaceFlags f, uint32_t de) {
                v.CmdSetStencilOp(c, f, operacao_do_estencil(rs[de]), operacao_do_estencil(rs[de + 2]), operacao_do_estencil(rs[de + 1]), comparacao(rs[de + 3]));
            };
            lado(VK_STENCIL_FACE_FRONT_AND_BACK, rsEstencilFalha);
            if (rs[rsDoisLados]) lado(VK_STENCIL_FACE_BACK_BIT, rsVerso);
        }
        if (mudou(5, rs[rsEstencilLe] & 255)) v.CmdSetStencilCompareMask(c, VK_STENCIL_FACE_FRONT_AND_BACK, rs[rsEstencilLe] & 255);
        if (mudou(6, rs[rsEstencilEscreve] & 255)) v.CmdSetStencilWriteMask(c, VK_STENCIL_FACE_FRONT_AND_BACK, rs[rsEstencilEscreve] & 255);
        // D3DRS_DEPTHBIAS vem na escala da profundidade; o Vulkan conta em passos do formato, que tem 24 bits.
        if (mudou(8, rs[rsAfastado]) | mudou(9, rs[rsInclinado])) {
            const bool afasta = rs[rsAfastado] || rs[rsInclinado];
            v.CmdSetDepthBiasEnable(c, afasta);
            if (afasta) v.CmdSetDepthBias(c, como_real(rs[rsAfastado]) * 16777216.f, 0, como_real(rs[rsInclinado]));
        }
        if (mudou(7, rs[rsEstencilValor] & 255)) v.CmdSetStencilReference(c, VK_STENCIL_FACE_FRONT_AND_BACK, rs[rsEstencilValor] & 255);
    }
    void ajustar_janela() {
        // O centro do ponto no Direct3D 9 fica no canto do ponto de hoje: por isso o meio ponto, exato. Um pouco
        // menos já borra a imagem, porque o erro se soma a cada passagem de tela cheia. O y é ao contrário.
        constexpr float meio = 0.5f;
        const float altura = static_cast<float>(estado.janela[3]), perto = como_real(estado.janela[4]), longe = como_real(estado.janela[5]);
        // O Direct3D 9 não deixa a faixa de profundidade fechar: perto de zero, ela tem pelo menos um milésimo.
        VkViewport j = {static_cast<float>(estado.janela[0]) + meio, static_cast<float>(estado.janela[1]) + altura + meio, static_cast<float>(estado.janela[2]), -altura,
                        std::min(std::max(perto, 0.f), 1.f), std::min(std::max(std::max(longe, perto + (perto >= 0.5f ? 0.f : 0.001f)), 0.f), 1.f)};
        if (j.width <= 0) j.width = 1;
        const VkRect2D r = onde_pinta();
        v.CmdSetViewport(c, 0, 1, &j);
        v.CmdSetScissor(c, 0, 1, &r);
    }
    // Só os fluxos que o pipeline lê, e só os que mudaram.
    void ligar_fluxos() {
        for (uint32_t i = 0; i <= kFluxos; ++i) {
            if (!(fluxos_lidos >> i & 1)) continue;
            VkBuffer b = comum.zeros.b;
            VkDeviceSize em = 0, passo = 0;
            if (i < kFluxos) {
                const Fluxo& f = estado.fluxo[i];
                const bool e_solto = i == 0 && estado.solto;
                const Comum::Lugar achado = e_solto ? Comum::Lugar{estado.solto, estado.solto_em} : comum.buffer(f.id);
                if (achado.b) b = achado.b, em = achado.em + (e_solto ? 0 : f.inicio), passo = f.passo;
            }
            if (ligado.fluxo[i] == b && ligado.em[i] == em && ligado.passo[i] == passo) continue;
            ligado.fluxo[i] = b, ligado.em[i] = em, ligado.passo[i] = passo;
            v.CmdBindVertexBuffers2(c, i, 1, &b, &em, nullptr, &passo);
        }
    }
    void ligar_indices() {
        const Comum::Lugar l = comum.buffer(estado.indices);
        if (!l.b) return;
        const VkIndexType tipo = l.indice;
        primeiro_indice = static_cast<uint32_t>(l.em / (tipo == VK_INDEX_TYPE_UINT32 ? 4 : 2));
        if (l.b == ligado.indices && tipo == ligado.tipo_dos_indices) return;
        v.CmdBindIndexBuffer(c, l.b, 0, tipo);
        ligado.indices = l.b;
        ligado.tipo_dos_indices = tipo;
    }
    uint32_t primeiro_indice = 0;

    // Deixa tudo ligado para um desenho. Falso se ele não pode ser feito.
    bool aprontar(uint32_t d3d_figura, bool com_indices) {
        if (!escolher_shaders()) return false;
        if (estado.rs[rsPreencher] != 3 && d3d_figura >= 4) comum.problema("um desenho em linhas (wireframe)");
        if (estado.rs[rsSrgb]) comum.problema("um alvo em sRGB");
        if (vs != ultimo_vs || ps != ultimo_ps || formato != ultimo_formato || com_indices != ultimo_com_indices || d3d_figura != ultima_figura) {
            if (vs != ultimo_vs || ps != ultimo_ps) sujo |= kSujoTexturas;
            ultimo_vs = vs, ultimo_ps = ps, ultimo_formato = formato, ultimo_com_indices = com_indices, ultima_figura = d3d_figura;
            sujo |= kPipeline;
        }
        if (sujo & kSujoTexturas) juntar_texturas();
        // Também depois de um desenho no alvo: pode ser a primeira leitura do que ele acabou de escrever.
        if (std::any_of(alvos_lidos.begin(), alvos_lidos.end(), [&](uint32_t i) { return escrito[i] == etapa; })) fechar_etapa();
        const uint32_t fundo = estado.fundo.id;
        const bool grava_fundo = fundo && estado.rs[rsZ] && estado.rs[rsZEscreve];
        preparar_fundo(fundo && std::find(alvos_lidos.begin(), alvos_lidos.end(), fundo - 1) != alvos_lidos.end(), grava_fundo);
        if (!abrir_etapa()) return false;
        if (sujo & kPipeline) {
            const Comum::Pronto& p = pipeline(chave(d3d_figura, com_indices));
            if (p.p != ligado.pipeline) {
                v.CmdBindPipeline(c, VK_PIPELINE_BIND_POINT_GRAPHICS, p.p);
                ++numeros.trocas_de_pipeline;
                ligado.pipeline = p.p;
                fluxos_lidos = p.fluxos;
                sujo |= kSujoFluxos;
            }
            if (ligado.figura != d3d_figura) v.CmdSetPrimitiveTopology(c, figura(d3d_figura));
            ligado.figura = d3d_figura;
        }
        if (texturas_do_desenho != ligado.texturas) {
            v.CmdBindDescriptorSets(c, VK_PIPELINE_BIND_POINT_GRAPHICS, comum.molde, 1, 1, &texturas_do_desenho, 0, nullptr);
            ++numeros.trocas_de_textura;
            ligado.texturas = texturas_do_desenho;
        }
        mandar_ajustes();
        if (sujo & kSujoFluxos) ligar_fluxos();
        if ((sujo & kSujoIndices) && com_indices) ligar_indices();
        if (sujo & kFundo) ajustar_fundo();
        if (sujo & kJanela) ajustar_janela();
        if (sujo & kCorFixa) v.CmdSetBlendConstants(c, cor_de(estado.rs[rsFatorFixo]).data());
        if (sujo & kLado) v.CmdSetCullMode(c, (std::max(estado.rs[rsCorte], 1u) - 1) & 3);  // 1 nada, 2 frente, 3 verso: no Vulkan, 0, 1 e 2
        sujo = com_indices ? 0 : sujo & kSujoIndices;  // sem índices neste desenho, eles continuam por ligar

        for (uint32_t i = 0; i < 4; ++i) {
            if (estado.alvo[i].id) escrito[estado.alvo[i].id - 1] = etapa;
        }
        if (grava_fundo) escrito[fundo - 1] = etapa;
        ++numeros.desenhos;
        ++desenhos_no_envio;
        return true;
    }
    uint32_t ultimo_vs = 0, ultimo_ps = 0, ultimo_formato = 0, ultima_figura = 0;
    bool ultimo_com_indices = false;

    uint32_t instancias() {
        const uint32_t f = estado.fluxo[0].frequencia;
        for (const Fluxo& x : estado.fluxo) {
            if ((x.frequencia >> 31) && (x.frequencia & 0x3FFFFFFFu) != 1) comum.problema("instancias que repetem o mesmo dado");
        }
        return f & Ligacoes::kRepetido ? std::max(1u, f & 0x3FFFFFFFu) : 1;
    }
    // Os vértices que vêm junto com o pedido. O Direct3D 9 esquece o fluxo 0 depois.
    template <class F>
    void desenho_solto(const uint8_t* p, size_t n, uint32_t passo, F desenhar) {
        uint32_t em = 0;
        std::memcpy(mandar(n, 0, em), p, n);
        estado.solto = pedacos[pedaco].b.b;
        estado.solto_em = em;
        estado.fluxo[0] = {0, 0, passo, 1};
        sujo |= kSujoFluxos;
        desenhar();
        estado.solto = VK_NULL_HANDLE;
        estado.fluxo[0] = {};
        sujo |= kSujoFluxos;
    }

    void ajustar_alvo(uint32_t qual, const Superficie& s) {
        if (qual > 3) return;
        const Superficie antigo = estado.alvo[qual];
        if (std::memcmp(&antigo, &s, sizeof s) != 0) fechar_etapa();
        estado.alvo[qual] = s;
        sujo |= kPipeline;
        if (qual || !s.id) return;
        const VkExtent2D t = comum.tamanho_de(s);  // o alvo principal leva a janela e o recorte com ele
        const uint32_t janela[] = {0, 0, t.width, t.height, 0, 0x3F800000u};
        std::memcpy(estado.janela, janela, sizeof janela);
        estado.recorte[0] = estado.recorte[1] = 0;
        estado.recorte[2] = static_cast<int32_t>(t.width);
        estado.recorte[3] = static_cast<int32_t>(t.height);
        sujo |= kJanela;
    }

    // Set*ShaderConstantF: o primeiro, quantos, e os números. Falso se não cabem.
    static bool copiar_ajustes(float (*para)[4], uint32_t todos, const uint8_t* p) {
        const auto* const u = reinterpret_cast<const uint32_t*>(p);
        if (u[0] >= todos || u[1] > todos - u[0]) return false;
        std::memcpy(para[u[0]], p + 8, u[1] * 16);
        return true;
    }
    template <size_t N>
    static void marcar(std::bitset<N>& mudou, uint32_t de, uint32_t quantos) {
        for (uint32_t i = 0; i < quantos; ++i) mudou.set(de + i);
    }

    void pedir(const Pedido& q) {
        const uint8_t* const p = numeros_dos_pedidos + q.inicio;  // alinhado em 4 bytes
        const auto* const u = reinterpret_cast<const uint32_t*>(p);
        switch (q.tipo) {
            case POSICAO(SetRenderTarget): ajustar_alvo(u[0], ler_em<Superficie>(p, 4)); break;
            case POSICAO(SetDepthStencilSurface): {
                const auto s = ler_em<Superficie>(p);
                if (std::memcmp(&s, &estado.fundo, sizeof s) != 0) fechar_etapa();
                estado.fundo = s;
                sujo |= kPipeline | kFundo;
                break;
            }
            case POSICAO(Clear): limpar(u, p); break;
            case POSICAO(SetTransform): {
                Matriz* m = u[0] == 2 ? &estado.vista : u[0] == 3 ? &estado.projecao : u[0] == 256 ? &estado.mundo : nullptr;
                if (m) std::memcpy(m->data(), p + 4, 64);
                break;
            }
            case POSICAO(SetViewport): std::memcpy(estado.janela, p, 24); sujo |= kJanela; break;
            case POSICAO(SetMaterial): std::memcpy(estado.material, p, sizeof estado.material); break;
            case POSICAO(SetClipPlane):
                if (u[0] < kPlanos) std::memcpy(estado.cv[u[0]], p + 4, 16);
                sujo |= kAjustesV;
                break;
            case POSICAO(SetScissorRect): std::memcpy(estado.recorte, p, 16); sujo |= kJanela; break;
            case POSICAO(SetRenderState):
                if (u[0] > 255 || estado.rs[u[0]] == u[1]) break;
                estado.rs[u[0]] = u[1];
                sujo |= o_que_suja(u[0]);
                break;
            case POSICAO(SetTextureStageState): if (u[0] < 8 && u[1] < 33) estado.ts[u[0]][u[1]] = u[2]; break;
            case POSICAO(SetSamplerState): {
                const uint32_t l = lugar_da_textura(u[0]);
                if (l >= kLugares || u[1] >= 14 || estado.ler[l][u[1]] == u[2]) break;
                estado.ler[l][u[1]] = u[2];
                amostrador_de[l] = 0;
                sujo |= kSujoTexturas;
                break;
            }
            case POSICAO(SetTexture): {
                const uint32_t l = lugar_da_textura(u[0]);
                if (l >= kLugares || estado.textura[l] == u[1]) break;
                estado.textura[l] = u[1];
                sujo |= kSujoTexturas;
                break;
            }
            case POSICAO(SetVertexDeclaration): estado.formato = u[0]; estado.fvf = 0; sujo |= kSujoShaders; break;
            case POSICAO(SetFVF): estado.fvf = u[0]; estado.formato = 0; sujo |= kSujoShaders; break;
            case POSICAO(SetVertexShader): estado.vertices = u[0]; sujo |= kSujoShaders; break;
            case POSICAO(SetPixelShader): estado.pontos = u[0]; sujo |= kSujoShaders; break;
            case POSICAO(SetVertexShaderConstantF):
                if (copiar_ajustes(estado.cv + kNossosDosVertices, kAjustesDosVertices, p)) marcar(mudou_v, u[0], u[1]);
                break;
            case POSICAO(SetPixelShaderConstantF):
                if (copiar_ajustes(estado.cp + kNossosDosPontos, kAjustesDosPontos, p)) marcar(mudou_p, u[0], u[1]);
                break;
            case POSICAO(SetVertexShaderConstantB):
                for (uint32_t i = 0; i < u[1] && u[0] + i < 16; ++i) estado.cv[kPlanos + (u[0] + i) / 4][(u[0] + i) % 4] = u[2 + i] ? 1.f : 0.f;
                sujo |= kAjustesV;
                break;
            case POSICAO(SetStreamSource):
                if (u[0] >= kFluxos) break;
                estado.fluxo[u[0]].id = u[1];
                estado.fluxo[u[0]].inicio = u[2];
                estado.fluxo[u[0]].passo = u[3];
                sujo |= kSujoFluxos;
                break;
            case POSICAO(SetStreamSourceFreq): 
                if (u[0] >= kFluxos || estado.fluxo[u[0]].frequencia == u[1]) break;
                estado.fluxo[u[0]].frequencia = u[1];
                sujo |= kPipeline;
                break;
            case POSICAO(SetIndices): estado.indices = u[0]; sujo |= kSujoIndices; break;
            case POSICAO(DrawPrimitive):
                if (aprontar(u[0], false)) v.CmdDraw(c, quantos_indices(u[0], u[2]), 1, u[1], 0);
                break;
            case POSICAO(DrawIndexedPrimitive):
                if (comum.buffer(estado.indices).b && aprontar(u[0], true)) v.CmdDrawIndexed(c, quantos_indices(u[0], u[5]), instancias(), primeiro_indice + u[4], static_cast<int32_t>(u[1]), 0);
                break;
            case POSICAO(DrawPrimitiveUP):
                desenho_solto(p + 12, static_cast<size_t>(quantos_indices(u[0], u[1])) * u[2], u[2], [&] {
                    if (aprontar(u[0], false)) v.CmdDraw(c, quantos_indices(u[0], u[1]), 1, 0, 0);
                });
                break;
            case POSICAO(DrawIndexedPrimitiveUP):  // figura, menor, vértices, figuras, formato, passo, bytes dos índices
                desenho_solto(p + 28 + ((u[6] + 3) & ~3u), static_cast<size_t>(u[1] + u[2]) * u[5], u[5], [&] {
                    uint32_t em = 0;
                    std::memcpy(mandar(u[6], 0, em), p + 28, u[6]);
                    const VkBuffer b = pedacos[pedaco].b.b;
                    if (!aprontar(u[0], true)) return;
                    v.CmdBindIndexBuffer(c, b, em, u[4] == 102 ? VK_INDEX_TYPE_UINT32 : VK_INDEX_TYPE_UINT16);
                    v.CmdDrawIndexed(c, quantos_indices(u[0], u[3]), 1, 0, 0, 0);
                    estado.indices = 0;
                    ligado.indices = VK_NULL_HANDLE;
                    sujo |= kSujoIndices;
                });
                break;
            case POSICAO(StretchRect): copiar(p); break;
            case POSICAO(ColorFill): pintar(p); break;
            case kSubirBuffer: subir_buffer(ler_em<CopiaDeBuffer>(p)); break;
            case kSubirImagem: subir_imagem(ler_em<CopiaDeImagem>(p)); break;
            case kLerImagem: ler_imagem(ler_em<CopiaDeImagem>(p)); break;
            case kFazerNiveis: fazer_niveis(u[0]); break;
            case kContar: contar(u[0], u[1] != 0); break;
            case kMarcarHora: v.CmdWriteTimestamp2(c, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, comum.horas, u[0]); break;
            default: break;
        }
    }

    // ------------------------------------------------------------ só ao vivo: conteúdo que chega no meio do quadro

    // Espera tudo mesmo, inclusive quem só estava lendo.
    void barreira_total() {
        VkMemoryBarrier2 m = {};
        m.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER_2;
        m.srcStageMask = m.dstStageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
        m.srcAccessMask = VK_ACCESS_2_MEMORY_WRITE_BIT;
        m.dstAccessMask = VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT;
        VkDependencyInfo di = {};
        di.sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO;
        di.memoryBarrierCount = 1;
        di.pMemoryBarriers = &m;
        v.CmdPipelineBarrier2(c, &di);
    }
    void barreira_para_ler() {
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
        v.CmdPipelineBarrier2(c, &di);
    }
    void subir_buffer(const CopiaDeBuffer& k) {
        fechar_etapa();
        barreira_total();
        v.CmdCopyBuffer(c, k.de, k.para, 1, &k.k);
        if (k.para_ler) barreira_para_ler();
        else barreira();
    }
    // Com a imagem pronta para copiar, faz `f`, e deixa ela como estava.
    template <class F>
    void com_a_imagem(uint32_t id, F f) {
        const Comum::Coisa& o = comum.coisas[id - 1];
        if (!o.imagem) return;
        fechar_etapa();
        if (o.geral) barreira_total();
        else mudar(o.imagem, comum.aspecto_de(o), VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, kGeral);
        f(o);
        if (o.geral) barreira_total();
        else mudar(o.imagem, comum.aspecto_de(o), kGeral, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
        ++etapa;
    }
    void subir_imagem(const CopiaDeImagem& k) {
        com_a_imagem(k.id, [&](const Comum::Coisa& o) { v.CmdCopyBufferToImage(c, k.b, o.imagem, kGeral, 1, &k.k); });
    }
    void ler_imagem(const CopiaDeImagem& k) {
        com_a_imagem(k.id, [&](const Comum::Coisa& o) { v.CmdCopyImageToBuffer(c, o.imagem, kGeral, k.b, 1, &k.k); });
        barreira_para_ler();
    }
    // Cada nível menor a partir do anterior.
    void fazer_niveis(uint32_t id) {
        com_a_imagem(id, [&](const Comum::Coisa& o) { reduzir(o); });
    }
    void reduzir(const Comum::Coisa& o) {
        const uint32_t altura = o.r.classe == kCubo ? o.r.largura : o.r.altura;
        for (uint32_t n = 1; n < o.r.niveis; ++n) {
            VkImageBlit k = {};
            k.srcSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, n - 1, 0, o.r.classe == kCubo ? 6u : 1u};
            k.dstSubresource = k.srcSubresource;
            k.dstSubresource.mipLevel = n;
            k.srcOffsets[1] = {static_cast<int32_t>(no_nivel(o.r.largura, n - 1)), static_cast<int32_t>(no_nivel(altura, n - 1)), 1};
            k.dstOffsets[1] = {static_cast<int32_t>(no_nivel(o.r.largura, n)), static_cast<int32_t>(no_nivel(altura, n)), 1};
            v.CmdBlitImage(c, o.imagem, kGeral, o.imagem, kGeral, 1, &k, VK_FILTER_LINEAR);
            barreira();
        }
    }

    void executar(const std::vector<Pedido>& lista, uint32_t ate) {
        for (const Pedido& q : lista) {
            pedir(q);
            if (ate && e_um_desenho(q.tipo) && numeros.desenhos >= ate) return;
        }
    }

    // Uma fatia do quadro, do estado que já está aqui. A placa tem que ter terminado a fatia anterior deste gravador.
    void gravar(const std::vector<Pedido>& lista, size_t de, size_t ate) {
        Placa::exigir(v.ResetCommandPool(v.d, panela, 0), "vkResetCommandPool");
        proximo = 0;
        recomecar();
        comecar_comandos();
        for (size_t i = de; i < ate; ++i) pedir(lista[i]);
        fechar_etapa();
        terminar_comandos();
    }
    // Anda pelos pedidos sem desenhar, só para o estado ficar certo. Para onde a próxima fatia deve começar: de
    // preferência numa troca de alvo, que já separa as etapas.
    size_t seguir(const std::vector<Pedido>& lista, size_t de) {
        uint32_t desenhos = 0;
        size_t i = de;
        for (; i < lista.size() && desenhos < kDesenhosPorFatia * 5 / 4; ++i) {
            const Pedido& q = lista[i];
            switch (q.tipo) {
                case POSICAO(DrawIndexedPrimitiveUP): estado.indices = 0; estado.fluxo[0] = {}; ++desenhos; break;
                case POSICAO(DrawPrimitiveUP): estado.fluxo[0] = {}; ++desenhos; break;
                case POSICAO(DrawPrimitive): case POSICAO(DrawIndexedPrimitive): ++desenhos; break;
                case POSICAO(Clear): case POSICAO(StretchRect): case POSICAO(ColorFill): break;
                // Os dois mais comuns, sem anotar o que mudou: a fatia manda tudo de novo no começo.
                case POSICAO(SetVertexShaderConstantF): copiar_ajustes(estado.cv + kNossosDosVertices, kAjustesDosVertices, numeros_dos_pedidos + q.inicio); break;
                case POSICAO(SetPixelShaderConstantF): copiar_ajustes(estado.cp + kNossosDosPontos, kAjustesDosPontos, numeros_dos_pedidos + q.inicio); break;
                case POSICAO(SetRenderTarget): case POSICAO(SetDepthStencilSurface):
                    if (desenhos >= kDesenhosPorFatia * 3 / 4) return i;
                    pedir(q);
                    break;
                default: pedir(q);
            }
        }
        return i;
    }

    void recomecar() {
        numeros = {};
        escrito.assign(comum.coisas.size(), 0);
        pedaco = 0;
        no_pedaco = 0;
        etapa = 1;
        aberta = false;
        pergunta = Comum::kSemPergunta;
        const uint32_t agora = comum.geracao.load(std::memory_order_acquire);
        if (agora != geracao) texturas_minhas.clear();
        geracao = agora;
        ultimo_vs = ultimo_ps = ultimo_formato = ultima_figura = 0;
        dono_dos_v = dono_dos_p = 0;
        std::fill(std::begin(amostrador_de), std::end(amostrador_de), 0u);
        desenhos_no_envio = 0;
        comando_novo();
        sujo = kTudo;
    }
};

}  // namespace arc

#include "dispositivo.h"

namespace arc {

Dentro::Dentro(Dispositivo* d) : t(d->trinco) { t.entrar(); }

HRESULT entregar_device(Dispositivo* d, IDirect3DDevice9** saida) {
    if (!saida) return D3DERR_INVALIDCALL;
    *saida = d;
    d->AddRef();
    return D3D_OK;
}

// ---------------------------------------------------------------- contagem

Filho::Filho(Dispositivo* d, bool do_jogo) : d_(d), n_(do_jogo ? 1 : 0) {
    if (do_jogo) d->AddRef();
}
ULONG Filho::mais() {
    const ULONG n = ++n_;
    if (n == 1) d_->AddRef();
    return n;
}
ULONG Filho::menos() {
    if (n_ == 0) return 0;  // o jogo soltou vezes demais
    Dispositivo* const d = d_;
    ULONG n = 0;
    {
        const Dentro t(d);
        n = --n_;
        if (n == 0 && presos_ == 0) delete this;
    }
    if (n == 0) d->Release();
    return n;
}

HRESULT Particular::por(REFGUID qual, const void* p, DWORD n, DWORD jeito) {
    if (!p || ((jeito & D3DSPD_IUNKNOWN) && n != sizeof(IUnknown*))) return D3DERR_INVALIDCALL;
    tirar(qual);
    Dado d = {qual, {}, nullptr};
    if (jeito & D3DSPD_IUNKNOWN) d.objeto = static_cast<IUnknown*>(const_cast<void*>(p)), d.objeto->AddRef();
    else d.bytes.assign(static_cast<const uint8_t*>(p), static_cast<const uint8_t*>(p) + n);
    dados_.push_back(std::move(d));
    return D3D_OK;
}
HRESULT Particular::pegar(REFGUID qual, void* p, DWORD* n) const {
    if (!n) return D3DERR_INVALIDCALL;
    for (const Dado& d : dados_) {
        if (d.qual != qual) continue;
        const DWORD tem = d.objeto ? static_cast<DWORD>(sizeof(IUnknown*)) : static_cast<DWORD>(d.bytes.size());
        const DWORD cabe = std::exchange(*n, tem);
        if (!p) return D3D_OK;
        if (cabe < tem) return D3DERR_MOREDATA;
        if (d.objeto) d.objeto->AddRef();
        std::memcpy(p, d.objeto ? static_cast<const void*>(&d.objeto) : d.bytes.data(), tem);
        return D3D_OK;
    }
    return D3DERR_NOTFOUND;
}
HRESULT Particular::tirar(REFGUID qual) {
    for (size_t i = 0; i < dados_.size(); ++i) {
        if (dados_[i].qual != qual) continue;
        if (dados_[i].objeto) dados_[i].objeto->Release();
        dados_.erase(dados_.begin() + static_cast<std::ptrdiff_t>(i));
        return D3D_OK;
    }
    return D3DERR_NOTFOUND;
}
Particular::~Particular() {
    for (const Dado& d : dados_) {
        if (d.objeto) d.objeto->Release();
    }
}

// ---------------------------------------------------------------- corpo

Corpo::Corpo(Vivo& v, const Recurso& qual, bool so_na_memoria) : vivo(v), r(qual) {
    partes.resize(static_cast<size_t>(r.niveis) * (r.classe == kCubo ? 6 : 1));
    if (so_na_memoria) {
        for (uint32_t i = 0; i < partes.size(); ++i) partes[i].copia.resize(static_cast<size_t>(por_fatia(i % r.niveis)) * fatias(i % r.niveis));
    } else {
        id = vivo.nova_imagem(r);
        if (!id) throw std::runtime_error("um formato que o motor nao conhece");
    }
}
Corpo::~Corpo() {
    for (const Parte& p : partes) {
        if (p.recado.caixa) vivo.fechar_recado(p.recado);
    }
    vivo.aposentar_imagem(id);
}

bool Corpo::cabe(uint32_t nivel, Caixinha& c) const {
    const Caixinha t = inteira(nivel);
    if (c.x0 >= c.x1 || c.y0 >= c.y1 || c.z0 >= c.z1 || c.x1 > t.x1 || c.y1 > t.y1 || c.z1 > t.z1) return false;
    const uint32_t lado = medida(r.formato).lado;
    c.x0 = c.x0 / lado * lado;
    c.y0 = c.y0 / lado * lado;
    c.x1 = std::min((c.x1 + lado - 1) / lado * lado, t.x1);
    c.y1 = std::min((c.y1 + lado - 1) / lado * lado, t.y1);
    return true;
}
size_t Corpo::posicao(uint32_t nivel, const Caixinha& c) const {
    const Medida m = medida(r.formato);
    return static_cast<size_t>(c.z0) * por_fatia(nivel) + static_cast<size_t>(c.y0 / m.lado) * por_linha(nivel) + static_cast<size_t>(c.x0 / m.lado) * m.bytes;
}
VkBufferImageCopy Corpo::regiao(uint32_t parte, const Caixinha& c) const {
    VkBufferImageCopy k = {};
    k.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, parte % r.niveis, parte / r.niveis, 1};
    k.imageOffset = {static_cast<int32_t>(c.x0), static_cast<int32_t>(c.y0), static_cast<int32_t>(c.z0)};
    k.imageExtent = {c.x1 - c.x0, c.y1 - c.y0, c.z1 - c.z0};
    return k;
}

HRESULT Corpo::travar(uint32_t parte, const Caixinha* pedido, DWORD jeito, void** p, INT* linha, INT* fatia) {
    Parte& q = partes[parte];
    const uint32_t nivel = parte % r.niveis;
    Caixinha c = pedido ? *pedido : inteira(nivel);
    if (!p || q.travada || !pode_travar || !cabe(nivel, c)) return D3DERR_INVALIDCALL;
    q.so_ler = jeito & D3DLOCK_READONLY;
    q.onde = c;
    if (q.copia.empty() && !q.so_ler && (!q.cheia || (jeito & D3DLOCK_DISCARD))) {
        // O jogo vai escrever tudo de novo: direto na memória de envio, sem guardar cópia nenhuma.
        const uint32_t l = bytes_por_linha(r.formato, c.x1 - c.x0), f = l * linhas(r.formato, c.y1 - c.y0);
        q.recado = vivo.reservar(static_cast<size_t>(f) * (c.z1 - c.z0));
        *p = q.recado.p;
        *linha = static_cast<INT>(l);
        if (fatia) *fatia = static_cast<INT>(f);
    } else {
        if (q.copia.empty() && !baixar(parte, q.copia)) return D3DERR_INVALIDCALL;
        *p = q.copia.data() + posicao(nivel, c);
        *linha = static_cast<INT>(por_linha(nivel));
        if (fatia) *fatia = static_cast<INT>(por_fatia(nivel));
    }
    q.travada = true;
    return D3D_OK;
}
HRESULT Corpo::destravar(uint32_t parte) {
    Parte& q = partes[parte];
    if (!q.travada) return D3DERR_INVALIDCALL;
    q.travada = false;
    if (q.so_ler) return D3D_OK;
    q.cheia = q.mudou = true;
    if (na_memoria()) return D3D_OK;
    if (q.recado.caixa) {
        vivo.subir(id, regiao(parte, q.onde), q.recado, no_meio());
        q.recado = {};
        mudou_na_placa(parte);
    } else {
        const uint32_t nivel = parte % r.niveis;
        mandar(parte, q.onde, q.copia.data() + posicao(nivel, q.onde), por_linha(nivel), por_fatia(nivel));
    }
    return D3D_OK;
}
void Corpo::mudou_na_placa(uint32_t parte) {
    if ((r.uso & D3DUSAGE_AUTOGENMIPMAP) && parte % r.niveis == 0 && r.niveis > 1) vivo.fazer_os_niveis(id, no_meio());
}
void Corpo::mandar(uint32_t parte, const Caixinha& c, const uint8_t* de, uint32_t linha, uint32_t fatia) {
    const uint32_t l = bytes_por_linha(r.formato, c.x1 - c.x0), n = linhas(r.formato, c.y1 - c.y0);
    const Vivo::Recado m = vivo.reservar(static_cast<size_t>(l) * n * (c.z1 - c.z0));
    uint8_t* para = m.p;
    for (uint32_t z = 0; z < c.z1 - c.z0; ++z) {
        for (uint32_t y = 0; y < n; ++y, para += l) std::memcpy(para, de + static_cast<size_t>(z) * fatia + static_cast<size_t>(y) * linha, l);
    }
    vivo.subir(id, regiao(parte, c), m, no_meio());
    partes[parte].cheia = true;
    mudou_na_placa(parte);
}
void Corpo::receber(uint32_t parte, const Corpo& de, uint32_t parte_dela, const Caixinha& onde, uint32_t x, uint32_t y) {
    const uint32_t nivel = parte_dela % de.r.niveis;
    const uint8_t* p = de.partes[parte_dela].copia.data() + de.posicao(nivel, onde);
    const Caixinha c = {x, y, onde.z0, x + onde.x1 - onde.x0, y + onde.y1 - onde.y0, onde.z1};
    mandar(parte, c, p, de.por_linha(nivel), de.por_fatia(nivel));
    partes[parte].copia = {};  // ficou velha
}
bool Corpo::baixar(uint32_t parte, std::vector<uint8_t>& para) {
    const uint32_t nivel = parte % r.niveis;
    const size_t n = static_cast<size_t>(por_fatia(nivel)) * fatias(nivel);
    if (!n || e_alvo(r) != vivo.coisas[id - 1].alvo) return false;  // profundidade
    para.resize(n);
    return vivo.ler_a_imagem(id, regiao(parte, inteira(nivel)), para.data(), n);
}

// ---------------------------------------------------------------- superfícies e texturas

namespace {
Caixinha caixa_do(const RECT& q) {
    const auto n = [](LONG v) { return static_cast<uint32_t>(std::max<LONG>(v, 0)); };
    return {n(q.left), n(q.top), 0, n(q.right), n(q.bottom), 1};
}
void descrever_nivel(const Corpo& c, uint32_t nivel, D3DRESOURCETYPE tipo, D3DSURFACE_DESC* d) {
    d->Format = static_cast<D3DFORMAT>(c.r.formato);
    d->Type = tipo;
    d->Usage = c.r.uso;
    d->Pool = static_cast<D3DPOOL>(c.r.lugar);
    d->MultiSampleType = static_cast<D3DMULTISAMPLE_TYPE>(c.r.amostras);
    d->MultiSampleQuality = c.r.qualidade;
    d->Width = c.largura(nivel);
    d->Height = c.altura(nivel);
}
}  // namespace

Superf::Superf(Dispositivo* d, const Recurso& r, bool so_na_memoria)
    : Filho(d), corpo(*new Corpo(d->vivo(), r, so_na_memoria)), parte(0), dona(nullptr), meu_(&corpo), textura_(nullptr) {}
Superf::Superf(Dispositivo* d, Corpo& da_textura, uint32_t qual, IDirect3DBaseTexture9* textura, Filho* quem)
    : Filho(d, false), corpo(da_textura), parte(qual), dona(quem), textura_(textura) {}
Superf::~Superf() = default;

HRESULT Superf::GetContainer(REFIID qual, void** saida) {
    if (textura_) return textura_->QueryInterface(qual, saida);
    return static_cast<IDirect3DDevice9*>(device())->QueryInterface(qual, saida);
}
HRESULT Superf::GetDesc(D3DSURFACE_DESC* d) {
    if (!d) return D3DERR_INVALIDCALL;
    descrever_nivel(corpo, nivel(), D3DRTYPE_SURFACE, d);
    return D3D_OK;
}
HRESULT Superf::LockRect(D3DLOCKED_RECT* t, const RECT* onde, DWORD jeito) {
    if (!t) return D3DERR_INVALIDCALL;
    const Dentro d(device());
    return device()->tentar("LockRect", [&] {
        const Caixinha c = onde ? caixa_do(*onde) : Caixinha{};
        // Um alvo muda sem passar por aqui: a cópia não vale de uma vez para a outra.
        if (!corpo.na_memoria() && e_alvo(corpo.r) && !corpo.partes[parte].travada) corpo.partes[parte].copia = {}, corpo.partes[parte].cheia = true;
        return corpo.travar(parte, onde ? &c : nullptr, jeito, &t->pBits, &t->Pitch, nullptr);
    });
}
HRESULT Superf::UnlockRect() {
    const Dentro d(device());
    return device()->tentar("UnlockRect", [&] { return corpo.destravar(parte); });
}

template <class I>
Tex<I>::Tex(Dispositivo* d, const Recurso& r, bool so_na_memoria) : Filho(d), corpo(d->vivo(), r, so_na_memoria) {
    superficies_.resize(corpo.partes.size());
}
template <class I>
void STDMETHODCALLTYPE Tex<I>::GenerateMipSubLevels() {
    const Dentro d(device());
    if (corpo.id && corpo.r.niveis > 1) corpo.vivo.fazer_os_niveis(corpo.id, true);
}
template <class I>
HRESULT Tex<I>::descrever(UINT nivel, D3DSURFACE_DESC* d) {
    if (!d || nivel >= corpo.r.niveis) return D3DERR_INVALIDCALL;
    descrever_nivel(corpo, nivel, D3DRTYPE_SURFACE, d);
    return D3D_OK;
}
template <class I>
HRESULT Tex<I>::pegar_superficie(uint32_t parte, IDirect3DSurface9** saida) {
    if (!saida) return D3DERR_INVALIDCALL;
    const Dentro d(device());
    auto& s = superficies_[parte];
    if (!s) s = std::make_unique<Superf>(device(), corpo, parte, this, this);
    *saida = s.get();
    AddRef();
    return D3D_OK;
}
template <class I>
HRESULT Tex<I>::travar(uint32_t parte, D3DLOCKED_RECT* t, const RECT* onde, DWORD jeito) {
    if (!t) return D3DERR_INVALIDCALL;
    const Dentro d(device());
    return device()->tentar("LockRect", [&] {
        const Caixinha c = onde ? caixa_do(*onde) : Caixinha{};
        return corpo.travar(parte, onde ? &c : nullptr, jeito, &t->pBits, &t->Pitch, nullptr);
    });
}
template <class I>
HRESULT Tex<I>::destravar(uint32_t parte) {
    const Dentro d(device());
    return device()->tentar("UnlockRect", [&] { return corpo.destravar(parte); });
}
template class Tex<IDirect3DTexture9>;
template class Tex<IDirect3DCubeTexture9>;
template class Tex<IDirect3DVolumeTexture9>;

HRESULT Volume::GetLevelDesc(UINT n, D3DVOLUME_DESC* d) {
    if (!d || n >= corpo.r.niveis) return D3DERR_INVALIDCALL;
    *d = {static_cast<D3DFORMAT>(corpo.r.formato), D3DRTYPE_VOLUME, corpo.r.uso, static_cast<D3DPOOL>(corpo.r.lugar), corpo.largura(n), corpo.altura(n), corpo.fatias(n)};
    return D3D_OK;
}
HRESULT Volume::LockBox(UINT n, D3DLOCKED_BOX* t, const D3DBOX* o, DWORD jeito) {
    if (!t || n >= corpo.r.niveis) return D3DERR_INVALIDCALL;
    const Dentro d(device());
    return device()->tentar("LockBox", [&] {
        const Caixinha c = o ? Caixinha{o->Left, o->Top, o->Front, o->Right, o->Bottom, o->Back} : Caixinha{};
        return corpo.travar(n, o ? &c : nullptr, jeito, &t->pBits, &t->RowPitch, &t->SlicePitch);
    });
}

Corpo* corpo_de(IDirect3DBaseTexture9* t) {
    if (!t) return nullptr;
    switch (t->GetType()) {
        case D3DRTYPE_TEXTURE: return &static_cast<Plana*>(static_cast<IDirect3DTexture9*>(t))->corpo;
        case D3DRTYPE_CUBETEXTURE: return &static_cast<Cubo*>(static_cast<IDirect3DCubeTexture9*>(t))->corpo;
        default: return &static_cast<Volume*>(static_cast<IDirect3DVolumeTexture9*>(t))->corpo;
    }
}
void ligar_textura(IDirect3DBaseTexture9* t, bool sim) {
    if (!t) return;
    const auto fazer = [&](auto* x) { sim ? x->ligar() : x->desligar(); };
    switch (t->GetType()) {
        case D3DRTYPE_TEXTURE: return fazer(static_cast<Plana*>(static_cast<IDirect3DTexture9*>(t)));
        case D3DRTYPE_CUBETEXTURE: return fazer(static_cast<Cubo*>(static_cast<IDirect3DCubeTexture9*>(t)));
        default: return fazer(static_cast<Volume*>(static_cast<IDirect3DVolumeTexture9*>(t)));
    }
}

// ---------------------------------------------------------------- buffers

Bytes::Bytes(Dispositivo* d, UINT n, DWORD uso, bool indices, bool de_32, D3DPOOL lugar)
    : tamanho(n), d_(d), vivo_(d->vivo()), indices_(indices), de_32_(de_32), direto_((uso & D3DUSAGE_DYNAMIC) || lugar == D3DPOOL_SYSTEMMEM), na_placa_(lugar == D3DPOOL_DEFAULT) {
    pedaco_ = vivo_.novo_pedaco(n, direto_, de_32);
}
Bytes::~Bytes() {
    if (!travas_.empty()) --d_->escrevendo;
    for (const Trava& t : travas_) {
        if (t.recado.caixa) vivo_.fechar_recado(t.recado);
    }
    vivo_.aposentar_pedaco(pedaco_.lugar);
}

HRESULT Bytes::travar(UINT de, UINT n, void** p, DWORD jeito) {
    if (!p || de >= tamanho) return D3DERR_INVALIDCALL;
    if (n == 0 || n > tamanho - de) n = tamanho - de;
    return d_->tentar("Lock", [&]() -> HRESULT {
        const bool escreve = !(jeito & D3DLOCK_READONLY);
        Trava t = {de, n, {}};
        if (direto_) {
            // Só o DISCARD sozinho vale, e só num buffer que mora na placa.
            const bool joga_fora = na_placa_ && (jeito & (D3DLOCK_DISCARD | D3DLOCK_NOOVERWRITE | D3DLOCK_READONLY)) == D3DLOCK_DISCARD;
            const bool prometeu = na_placa_ && (jeito & D3DLOCK_NOOVERWRITE);  // não vai mexer no que já foi desenhado
            if (tocado_ && escreve && !prometeu) trocar_de_pedaco(!joga_fora);
            // Daqui em diante o jogo escreve na memória que a placa lê, e pode desenhar antes de fechar. Por isso ela
            // nunca vira cópia: o que ele escreve com o buffer aberto tem que aparecer no desenho seguinte.
            *p = pedaco_.p + de;
            ++abertas_;
            return D3D_OK;
        }
        if (abertas_) notar("o jogo abre dois pedacos do mesmo buffer ao mesmo tempo");
        // Dentro de um pedaço que já está aberto, a memória é a mesma.
        for (const Trava& o : travas_) {
            if (!o.recado.caixa || de < o.de || de + n > o.de + o.n) continue;
            *p = o.recado.p + (de - o.de);
            ++abertas_;
            return D3D_OK;
        }
        if (std::any_of(travas_.begin(), travas_.end(), [&](const Trava& o) { return o.recado.caixa && de < o.de + o.n && de + n > o.de; })) falta("Lock em cima de outro pedaco aberto");
        const bool novo = std::none_of(escritos_.begin(), escritos_.end(), [&](const auto& e) { return de < e.second && de + n > e.first; });
        if (copia_.empty() && escreve && (novo || (jeito & D3DLOCK_DISCARD))) {
            t.recado = vivo_.reservar(n);
            *p = t.recado.p;
        } else {
            if (copia_.empty()) {
                if (!trazer_copia()) return D3DERR_INVALIDCALL;
                so_para_ler_ = true;
            }
            if (escreve) so_para_ler_ = false;
            *p = copia_.data() + de;
        }
        if (escreve) {
            if (travas_.empty()) ++d_->escrevendo;
            travas_.push_back(t);
        }
        ++abertas_;
        return D3D_OK;
    });
}
// A placa ainda pode ler o pedaço de agora, e o jogo vai escrever por cima dele: a partir daqui ele usa outro.
void Bytes::trocar_de_pedaco(bool com_o_conteudo) {
    if (com_o_conteudo) {
        const uint64_t ate = ligados ? vivo_.aberta : usada_;
        if (ate < vivo_.aberta && vivo_.terminou(ate)) return;  // já leu tudo
        if (abertas_) {  // o jogo tem o endereço deste pedaço: só resta esperar a placa
            vivo_.esperar_tudo();
            return;
        }
        notar("o jogo reescreve um buffer em uso, sem avisar");
    }
    const Vivo::Pedaco antes = pedaco_;
    pedaco_ = vivo_.novo_pedaco(tamanho, true, de_32_);
    if (com_o_conteudo) std::memcpy(pedaco_.p, antes.p, tamanho);
    vivo_.aposentar_pedaco(antes.lugar);
    tocado_ = ligados != 0;
    if (ligados) d_->mudou_de_lugar(*this, indices_);
}
HRESULT Bytes::destravar() {
    if (!abertas_ || --abertas_) return D3D_OK;
    if (so_para_ler_) {  // ninguém escreveu na cópia: não fica ocupando a memória do jogo
        copia_ = {};
        so_para_ler_ = false;
    }
    if (travas_.empty()) return D3D_OK;
    --d_->escrevendo;
    return d_->tentar("Unlock", [&] {
        while (!travas_.empty()) {
            const Trava t = travas_.front();
            travas_.erase(travas_.begin());
            mandar(t);
        }
        return D3D_OK;
    });
}
// O jogo vai desenhar com este buffer ainda aberto: a placa recebe o que ele já escreveu. O resto vai no Unlock.
void Bytes::mandar_aberto() {
    for (const Trava& t : travas_) {
        const Vivo::Recado m = vivo_.reservar(t.n);
        std::memcpy(m.p, t.recado.caixa ? t.recado.p : copia_.data() + t.de, t.n);
        vivo_.subir_para_buffer(pedaco_.lugar, t.de, m, t.n, true);
    }
    if (!travas_.empty()) notar("o jogo desenha com um buffer comum aberto");
}
void Bytes::mandar(const Trava& t) {
    if (t.recado.caixa) {
        if (!copia_.empty()) std::memcpy(copia_.data() + t.de, t.recado.p, t.n);  // feita com este pedaço ainda aberto
        vivo_.subir_para_buffer(pedaco_.lugar, t.de, t.recado, t.n, no_meio());
    } else {
        const Vivo::Recado m = vivo_.reservar(t.n);
        std::memcpy(m.p, copia_.data() + t.de, t.n);
        vivo_.subir_para_buffer(pedaco_.lugar, t.de, m, t.n, no_meio());
    }
    std::pair<UINT, UINT> e = {t.de, t.de + t.n};
    for (size_t i = escritos_.size(); i--;) {
        if (escritos_[i].second < e.first || escritos_[i].first > e.second) continue;
        e = {std::min(e.first, escritos_[i].first), std::max(e.second, escritos_[i].second)};
        escritos_.erase(escritos_.begin() + static_cast<std::ptrdiff_t>(i));
    }
    escritos_.push_back(e);
}
bool Bytes::trazer_copia() {
    copia_.resize(tamanho);
    if (vivo_.ler_buffer(pedaco_.lugar, 0, copia_.data(), tamanho)) return true;
    copia_.clear();
    return false;
}

// ---------------------------------------------------------------- perguntas

bool Pergunta::existe(D3DQUERYTYPE t) {
    return t == D3DQUERYTYPE_EVENT || t == D3DQUERYTYPE_OCCLUSION || t == D3DQUERYTYPE_TIMESTAMP || t == D3DQUERYTYPE_TIMESTAMPDISJOINT || t == D3DQUERYTYPE_TIMESTAMPFREQ;
}
DWORD Pergunta::GetDataSize() { return tipo_ == D3DQUERYTYPE_TIMESTAMP || tipo_ == D3DQUERYTYPE_TIMESTAMPFREQ ? 8 : 4; }
Pergunta::~Pergunta() { largar(); }
void Pergunta::largar() {
    Vivo& vivo = d_->vivo();
    if (tipo_ == D3DQUERYTYPE_OCCLUSION && (como_ == kAberta || como_ == kFechada)) {
        if (como_ == kAberta) vivo.terminar_contagem(qual_);
        vivo.aposentar_contagem(qual_);
    }
    if (tipo_ == D3DQUERYTYPE_TIMESTAMP && como_ == kFechada) vivo.aposentar_hora(qual_);
    como_ = kParada;
}
HRESULT Pergunta::Issue(DWORD jeito) {
    const Dentro t(d_);
    Vivo& vivo = d_->vivo();
    if (jeito == D3DISSUE_BEGIN) {
        if (tipo_ != D3DQUERYTYPE_OCCLUSION && tipo_ != D3DQUERYTYPE_TIMESTAMPDISJOINT) return D3DERR_INVALIDCALL;
        largar();
        if (tipo_ == D3DQUERYTYPE_OCCLUSION) qual_ = vivo.comecar_contagem();
        como_ = kAberta;
        return D3D_OK;
    }
    if (tipo_ == D3DQUERYTYPE_OCCLUSION) {
        if (como_ != kAberta) return D3D_OK;
        vivo.terminar_contagem(qual_);
    } else {
        largar();
        if (tipo_ == D3DQUERYTYPE_TIMESTAMP) qual_ = vivo.marcar_hora();
    }
    como_ = kFechada;
    fatia_ = vivo.aberta;
    return D3D_OK;
}
HRESULT Pergunta::GetData(void* p, DWORD n, DWORD jeito) {
    const Dentro t(d_);
    Vivo& vivo = d_->vivo();
    if (como_ == kAberta) return S_FALSE;
    if (como_ == kParada) {
        if (tipo_ == D3DQUERYTYPE_EVENT && p && n >= 4) std::memcpy(p, "\1\0\0\0", 4);
        return tipo_ == D3DQUERYTYPE_EVENT ? S_OK : S_FALSE;
    }
    if (como_ == kFechada) {
        const bool ja_se_sabe = tipo_ == D3DQUERYTYPE_TIMESTAMPDISJOINT || tipo_ == D3DQUERYTYPE_TIMESTAMPFREQ;
        if (fatia_ == vivo.aberta && !ja_se_sabe) {
            // A fatia em que ela está ainda nem foi para a placa. Se nada mais foi anotado, já terminou a de antes.
            if (jeito & D3DGETDATA_FLUSH) vivo.fechar_fatia();
            if (fatia_ == vivo.aberta) {
                if (!(jeito & D3DGETDATA_FLUSH)) return S_FALSE;
                --fatia_;
            }
        }
        if (vivo.parou) return D3DERR_DEVICELOST;
        if (!ja_se_sabe && !vivo.terminou(fatia_)) return S_FALSE;
        switch (tipo_) {
            case D3DQUERYTYPE_OCCLUSION: valor_ = vivo.fechar_contagem(qual_); break;
            case D3DQUERYTYPE_TIMESTAMP: valor_ = vivo.que_horas(qual_); break;
            case D3DQUERYTYPE_TIMESTAMPFREQ: valor_ = static_cast<uint64_t>(1e9 / static_cast<double>(vivo.v.dados.limits.timestampPeriod)); break;
            case D3DQUERYTYPE_TIMESTAMPDISJOINT: valor_ = 0; break;
            default: valor_ = 1; break;
        }
        como_ = kRespondida;
    }
    const DWORD tem = GetDataSize();
    if (p) std::memcpy(p, &valor_, std::min(n, tem));
    return S_OK;
}

}  // namespace arc

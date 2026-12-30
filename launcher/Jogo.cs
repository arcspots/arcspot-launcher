// Tudo que o launcher faz com os arquivos do jogo. Sem nada de janela, para poder testar sozinho.
using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.Globalization;
using System.IO;
using System.Linq;
using System.Text;
using System.Text.RegularExpressions;
using Microsoft.Win32;

namespace Arcspot
{
    /// <summary>Um erro que já vem escrito para o usuário.</summary>
    public class Aviso : Exception
    {
        public Aviso(string texto) : base(texto) { }
    }

    /// <summary>Algo que dá para ligar e desligar: uma ou mais pastas e arquivos dentro de "update".</summary>
    public class Mod
    {
        public string Nome;
        public List<string> Partes = new List<string>();  // caminhos a partir de "update"
        public bool Ligado;
    }

    public class Medicao
    {
        public string Data, Mods, Api;
        public double Segundos, Fps, UmPorcento;
    }

    public class Jogo
    {
        public const string MarcaDaCamada = "ARCSPOT-CAMADA-D3D9";
        // Os plugins abrem em ordem alfabética. Com "z" a nossa entra depois do FusionFix e o
        // encontra já no lugar, em vez de ser trocada por ele.
        public const string NomeDaCamada = "z_arcspot.asi";
        // O motor próprio, em Vulkan. Mora na nossa pasta, e só entra se a opção estiver ligada.
        public const string NomeDoMotor = "arcspot_motor.dll";
        public const string MarcaDoMotor = "ARCSPOT-MOTOR-D3D9";
        const string GrupoCarros = "Carros reais (GCU Car Pack)";

        // O pacote de carros espalha cinco arquivos por pastas que outros mods também usam,
        // então só estes são movidos junto com ele.
        static readonly string[] PartesDosCarros =
        {
            "GCU_Car_Pack",
            "common/data/handling.dat", "common/data/carcols.dat", "common/data/vehicles.ide",
            "pc/textures/webphotos_0.wtd", "pc/textures/webphotos_1.wtd"
        };
        // Pastas que espelham as do jogo; não são um mod sozinhas.
        static readonly string[] PastasDoJogo = { "common", "pc", "tlad", "tbogt" };

        public readonly string Pasta;

        public Jogo(string pasta)
        {
            if (string.IsNullOrEmpty(pasta) || !File.Exists(Path.Combine(pasta, "GTAIV.exe")))
                throw new Aviso("Não achei o GTAIV.exe nessa pasta.");
            if (File.Exists(Path.Combine(pasta, "GTRFClient.asi")))
                throw new Aviso("Essa é a pasta do multiplayer (tem o GTRFClient). Nela o launcher não mexe, porque a nossa DLL pode parecer cheat. Escolha a cópia da Steam.");
            Pasta = pasta;
        }

        string Update { get { return Path.Combine(Pasta, "update"); } }
        string Desligados { get { return Path.Combine(Pasta, "update_desligados"); } }
        public string PastaArcspot { get { return Path.Combine(Pasta, "arcspot"); } }
        string MotorNoJogo { get { return Path.Combine(PastaArcspot, NomeDoMotor); } }
        string Plugin { get { return Path.Combine(Pasta, "plugins", NomeDaCamada); } }

        // ------------------------------------------------------------ achar o jogo

        public static string Procurar()
        {
            var steams = new List<string>();
            try
            {
                var r = Registry.GetValue(@"HKEY_CURRENT_USER\Software\Valve\Steam", "SteamPath", null) as string;
                if (!string.IsNullOrEmpty(r)) steams.Add(r);
            }
            catch (Exception) { }  // sem Steam no registro: tenta o lugar padrão
            steams.Add(@"C:\Program Files (x86)\Steam");
            return steams.Select(ProcurarNaSteam).FirstOrDefault(p => p != null);
        }

        public static string ProcurarNaSteam(string steam)
        {
            var bibliotecas = new List<string> { steam };
            var lista = Path.Combine(steam, "steamapps", "libraryfolders.vdf");
            if (File.Exists(lista))
            {
                foreach (Match m in Regex.Matches(File.ReadAllText(lista), "\"path\"\\s+\"([^\"]+)\""))
                    bibliotecas.Add(m.Groups[1].Value.Replace(@"\\", @"\"));
            }
            foreach (var b in bibliotecas)
            {
                var p = Path.Combine(b, "steamapps", "common", "Grand Theft Auto IV", "GTAIV");
                if (File.Exists(Path.Combine(p, "GTAIV.exe"))) return p;
            }
            return null;
        }

        public static bool Rodando()
        {
            return Process.GetProcessesByName("GTAIV").Length > 0;
        }

        // ------------------------------------------------------------ a nossa camada

        static string LerComoTexto(string arquivo)
        {
            // Latin-1 troca cada byte por um caractere, então a busca vale para arquivo binário.
            return File.Exists(arquivo) ? Encoding.GetEncoding("ISO-8859-1").GetString(File.ReadAllBytes(arquivo)) : "";
        }

        static bool EhNossa(string arquivo)
        {
            return LerComoTexto(arquivo).Contains(MarcaDaCamada);
        }

        static bool EhDoMotor(string arquivo)
        {
            return LerComoTexto(arquivo).Contains(MarcaDoMotor);
        }

        static string MotorAoLado(string nosso)
        {
            return Path.Combine(Path.GetDirectoryName(nosso) ?? "", NomeDoMotor);
        }

        static bool Iguais(string a, string b)
        {
            return File.Exists(a) && File.Exists(b) && File.ReadAllBytes(a).SequenceEqual(File.ReadAllBytes(b));
        }

        /// <summary>A versão da camada que está dentro do jogo, ou nulo se ela está desligada.</summary>
        public string VersaoNoJogo
        {
            get
            {
                if (!CamadaLigada) return null;
                var m = Regex.Match(LerComoTexto(Plugin), @"ARCSPOT-VERSAO=([0-9.]+)");
                return m.Success ? m.Groups[1].Value : "antiga";
            }
        }

        /// <summary>O jogo guarda uma cópia da camada. Verdadeiro se ela é diferente da que veio com este launcher.</summary>
        public bool CamadaDesatualizada(string nosso)
        {
            if (!CamadaLigada || !EhNossa(nosso)) return false;
            return !Iguais(Plugin, nosso) || (EhDoMotor(MotorAoLado(nosso)) && !Iguais(MotorNoJogo, MotorAoLado(nosso)));
        }

        public bool CamadaLigada
        {
            get { return EhNossa(Plugin); }
        }

        public void LigarCamada(string nosso)
        {
            if (!File.Exists(nosso))
                throw new Aviso("Falta o " + NomeDaCamada + " ao lado do launcher. Rode o compilar.bat de novo.");
            if (!EhNossa(nosso))
                throw new Aviso("O " + NomeDaCamada + " ao lado do launcher não é a nossa camada. Rode o compilar.bat de novo.");
            if (!File.Exists(Path.Combine(Pasta, "dinput8.dll")) && !File.Exists(Path.Combine(Pasta, "plugins", "GTAIV.EFLC.FusionFix.asi")))
                throw new Aviso("Não achei o FusionFix nessa pasta. É ele que carrega a nossa camada, então instale ele primeiro.");
            if (File.Exists(Plugin) && !EhNossa(Plugin))
                throw new Aviso("Já existe um " + NomeDaCamada + " na pasta plugins que não é nosso. Não mexi nele.");
            TirarVersaoAntiga();
            Directory.CreateDirectory(Path.GetDirectoryName(Plugin));
            File.Copy(nosso, Plugin, true);
            Directory.CreateDirectory(PastaArcspot);
            if (EhDoMotor(MotorAoLado(nosso))) File.Copy(MotorAoLado(nosso), MotorNoJogo, true);
            if (!File.Exists(Ini))
            {
                // Sem acento de propósito: o Windows lê este tipo de arquivo no formato antigo.
                File.WriteAllText(Ini,
                    "; Teclas em codigo do Windows: F4=115 F5=116 F6=117 F7=118 F8=119 F9=120 F11=122\r\n" +
                    "[painel]\r\nmostrar=1\r\ntecla=119\r\n\r\n[medicao]\r\ntecla=120\r\n\r\n" +
                    "[menu]\r\nabrir=118\r\ndesce=117\r\nmais=116\r\nmenos=115\r\n\r\n" +
                    "[escala]\r\nligada=0\r\n\r\n[motor]\r\nligado=0\r\n", Encoding.ASCII);
            }
        }

        string Ini
        {
            get { return Path.Combine(PastaArcspot, "arcspot.ini"); }
        }

        /// <summary>A escala: com o jogo numa resolução menor, em tela cheia, a camada amplia para o monitor.</summary>
        public bool EscalaLigada
        {
            get { return LerOpcao("escala", "ligada"); }
        }

        /// <summary>A camada lê de novo a cada troca de resolução, então pode mudar com o jogo aberto.</summary>
        public void MudarEscala(bool ligar)
        {
            MudarOpcao("escala", "ligada", ligar);
        }

        /// <summary>O motor próprio no lugar do Direct3D. Se falhar no jogo, a própria camada desliga esta opção.</summary>
        public bool MotorLigado
        {
            get { return LerOpcao("motor", "ligado"); }
        }

        /// <summary>Vale na próxima vez que o jogo abrir.</summary>
        public void MudarMotor(bool ligar)
        {
            if (ligar && !EhDoMotor(MotorNoJogo))
                throw new Aviso("Falta o " + NomeDoMotor + " dentro do jogo. Rode o compilar.bat de novo e abra o launcher outra vez.");
            MudarOpcao("motor", "ligado", ligar);
        }

        // Uma opção de sim ou não do arcspot.ini.
        bool LerOpcao(string secaoDela, string nome)
        {
            if (!File.Exists(Ini)) return false;
            var secao = "";
            foreach (var linha in File.ReadAllLines(Ini))
            {
                var t = linha.Trim();
                if (t.StartsWith("[")) secao = t.ToLowerInvariant();
                else if (secao == "[" + secaoDela + "]" && Regex.IsMatch(t, "^" + nome + @"\s*=")) return t.Substring(t.IndexOf('=') + 1).Trim() == "1";
            }
            return false;
        }

        // Muda só a linha dela; o resto do arquivo fica como estava.
        void MudarOpcao(string secaoDela, string nome, bool ligar)
        {
            Directory.CreateDirectory(PastaArcspot);
            var linhas = File.Exists(Ini) ? File.ReadAllLines(Ini).ToList() : new List<string>();
            var valor = nome + "=" + (ligar ? "1" : "0");
            var dela = "[" + secaoDela + "]";
            var secao = "";
            int inicio = -1, fim = linhas.Count;
            for (var i = 0; i < linhas.Count; ++i)
            {
                var t = linhas[i].Trim();
                if (t.StartsWith("["))
                {
                    if (secao == dela) { fim = i; break; }
                    secao = t.ToLowerInvariant();
                    if (secao == dela) inicio = i;
                }
                else if (secao == dela && Regex.IsMatch(t, "^" + nome + @"\s*="))
                {
                    linhas[i] = valor;
                    File.WriteAllText(Ini, string.Join("\r\n", linhas) + "\r\n", Encoding.ASCII);
                    return;
                }
            }
            if (inicio >= 0) linhas.Insert(fim, valor);
            else
            {
                if (linhas.Count > 0 && linhas[linhas.Count - 1].Trim() != "") linhas.Add("");
                linhas.Add(dela);
                linhas.Add(valor);
            }
            File.WriteAllText(Ini, string.Join("\r\n", linhas) + "\r\n", Encoding.ASCII);
        }

        public void DesligarCamada()
        {
            TirarVersaoAntiga();
            if (CamadaLigada) File.Delete(Plugin);
            if (EhDoMotor(MotorNoJogo)) File.Delete(MotorNoJogo);
        }

        // A versão 0.1 entrava como d3d9.dll. Só apaga se for a nossa; a do FusionFix tem o mesmo nome.
        void TirarVersaoAntiga()
        {
            var dll = Path.Combine(Pasta, "d3d9.dll");
            if (EhNossa(dll)) File.Delete(dll);
        }

        // ------------------------------------------------------------ mods

        static string Juntar(string raiz, string parte)
        {
            return Path.Combine(raiz, parte.Replace('/', Path.DirectorySeparatorChar));
        }

        static bool Existe(string caminho)
        {
            return File.Exists(caminho) || Directory.Exists(caminho);
        }

        static IEnumerable<string> Subpastas(string pasta)
        {
            return Directory.Exists(pasta)
                ? Directory.GetDirectories(pasta).Select(Path.GetFileName)
                : Enumerable.Empty<string>();
        }

        public List<Mod> Mods()
        {
            var lista = new List<Mod>();
            var nomes = Subpastas(Update).Concat(Subpastas(Desligados))
                .Distinct(StringComparer.OrdinalIgnoreCase).OrderBy(n => n, StringComparer.OrdinalIgnoreCase);
            foreach (var nome in nomes)
            {
                if (PastasDoJogo.Contains(nome.ToLowerInvariant())) continue;
                if (nome.IndexOf("FusionFix", StringComparison.OrdinalIgnoreCase) >= 0) continue;  // os outros dependem dele
                var carros = nome.Equals(PartesDosCarros[0], StringComparison.OrdinalIgnoreCase);
                var mod = new Mod { Nome = carros ? GrupoCarros : nome };
                var partes = carros ? PartesDosCarros : new[] { nome };
                mod.Partes.AddRange(partes.Where(p => Existe(Juntar(Update, p)) || Existe(Juntar(Desligados, p))));
                mod.Ligado = Directory.Exists(Path.Combine(Update, nome));
                lista.Add(mod);
            }
            return lista;
        }

        /// <summary>Move as partes do mod entre "update" e "update_desligados". Ou vai tudo, ou nada muda.</summary>
        public void Mudar(Mod mod, bool ligar)
        {
            var de = ligar ? Desligados : Update;
            var para = ligar ? Update : Desligados;
            var mover = mod.Partes.Where(p => Existe(Juntar(de, p))).ToList();
            foreach (var p in mover)
            {
                if (Existe(Juntar(para, p)))
                    throw new Aviso("\"" + p + "\" existe em update e em update_desligados ao mesmo tempo. Apague uma das cópias e tente de novo.");
            }
            var feitos = new List<string>();
            try
            {
                foreach (var p in mover)
                {
                    Mover(Juntar(de, p), Juntar(para, p));
                    feitos.Add(p);
                }
            }
            catch (Exception e)
            {
                foreach (var p in feitos) Mover(Juntar(para, p), Juntar(de, p));
                throw new Aviso("Não consegui mover os arquivos do mod, então deixei tudo como estava. " + e.Message);
            }
            foreach (var p in mover) ApagarVazias(de, p);
            mod.Ligado = ligar;
        }

        static void Mover(string de, string para)
        {
            Directory.CreateDirectory(Path.GetDirectoryName(para));
            if (Directory.Exists(de)) Directory.Move(de, para); else File.Move(de, para);
        }

        static void ApagarVazias(string raiz, string parte)
        {
            for (var d = Path.GetDirectoryName(Juntar(raiz, parte)); d != null && d.Length > raiz.Length; d = Path.GetDirectoryName(d))
            {
                if (!Directory.Exists(d) || Directory.EnumerateFileSystemEntries(d).Any()) return;
                Directory.Delete(d);
            }
        }

        // ------------------------------------------------------------ medições

        /// <summary>Deixa escrito quais mods estão ligados, para a medição saber o que mediu.</summary>
        public void AnotarMods()
        {
            if (!CamadaLigada) return;
            var ligados = Mods().Where(m => m.Ligado).Select(m => m.Nome.Split('(')[0].Trim()).ToList();
            Directory.CreateDirectory(PastaArcspot);
            File.WriteAllText(Path.Combine(PastaArcspot, "rotulo.txt"),
                ligados.Count == 0 ? "sem mods" : string.Join(" + ", ligados), new UTF8Encoding(false));
        }

        public List<Medicao> Medicoes()
        {
            var lista = new List<Medicao>();
            var arquivo = Path.Combine(PastaArcspot, "medicoes.csv");
            if (!File.Exists(arquivo)) return lista;
            foreach (var linha in File.ReadAllLines(arquivo, Encoding.UTF8).Skip(1))
            {
                var c = linha.Split(';');
                double s, f, u;
                if (c.Length < 10 || !Numero(c[4], out s) || !Numero(c[6], out f) || !Numero(c[7], out u)) continue;
                lista.Add(new Medicao { Data = c[0], Mods = c[1], Api = c[2], Segundos = s, Fps = f, UmPorcento = u });
            }
            lista.Reverse();  // a mais nova primeiro
            return lista;
        }

        // ------------------------------------------------------------ o quadro gravado

        public const string NomeDoRepetidor = "ArcspotRepetir.exe";

        /// <summary>O quadro que a camada gravou no jogo, para repetir fora dele.</summary>
        public string QuadroGravado { get { return Path.Combine(PastaArcspot, "quadro.arcq"); } }

        public const string NomeDoAnalisador = "arcspot-analisar.exe";

        /// <summary>A página que o analisador escreve sobre o quadro gravado.</summary>
        public string PaginaDaAnalise { get { return Path.Combine(PastaArcspot, "quadro_analise.html"); } }

        /// <summary>O que dizer se o analisador falhou, pelo que ele escreveu na saída de erros.</summary>
        public static string ErroDaAnalise(string erros)
        {
            var linha = (erros ?? "").Split('\n').Select(l => l.Trim()).FirstOrDefault(l => l != "");
            return "Não deu para analisar" + (linha == null ? "." : ": " + linha);
        }

        /// <summary>O que o ArcspotRepetir concluiu, em uma linha. As duas primeiras linhas do quadro.txt são para isto.</summary>
        public string ResumoDoQuadro()
        {
            var arquivo = Path.Combine(PastaArcspot, "quadro.txt");
            if (!File.Exists(arquivo)) return null;
            var linhas = File.ReadAllLines(arquivo, Encoding.UTF8);
            if (linhas.Length > 0 && linhas[0].StartsWith("ERRO: ")) return "Não deu para repetir: " + linhas[0].Substring(6) + ".";
            if (linhas.Length < 2 || !linhas[0].StartsWith("IMAGEM: ") || !linhas[1].StartsWith("QUADRO: ")) return null;
            if (linhas.Length > 2 && linhas[2].StartsWith("INCOMPLETO: ")) return "A repetição não chegou ao fim: " + linhas[2].Substring(12) + ". O que deu para medir está em quadro.txt.";
            return "Imagem " + linhas[0].Substring(8).ToLowerInvariant() + ", " + linhas[1].Substring(8) + ". Detalhes em quadro.txt.";
        }

        static bool Numero(string texto, out double valor)
        {
            return double.TryParse(texto, NumberStyles.Float, CultureInfo.InvariantCulture, out valor);
        }
    }
}

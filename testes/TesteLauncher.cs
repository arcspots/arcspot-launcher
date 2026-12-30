// O que o launcher faz com os arquivos do jogo, em uma pasta da Steam de mentira.
// A regra mais importante: nunca apagar nem trocar o que não é nosso.
using System;
using System.IO;
using System.Linq;
using System.Text;
using Arcspot;

static class TesteLauncher
{
    static string steam, g;  // g é a pasta do jogo
    static string plugin { get { return g + "/plugins/z_arcspot.asi"; } }

    static void Teste(string nome, Action rodar)
    {
        Console.Write("  " + nome.PadRight(92));
        rodar();
        Console.WriteLine("ok");
    }

    static void Exige(bool certo, string o_que)
    {
        if (certo) return;
        Console.WriteLine("\n  FALHOU: " + o_que);
        Environment.Exit(1);
    }

    static string Erro(Action a)
    {
        try { a(); return ""; }
        catch (Aviso e) { return e.Message; }
    }

    static void Por(string caminho, string texto)
    {
        Directory.CreateDirectory(Path.GetDirectoryName(caminho));
        File.WriteAllText(caminho, texto);
    }

    // Nome e conteúdo de todos os arquivos do jogo, para comparar antes e depois.
    static string Foto()
    {
        return string.Join("\n", Directory.GetFiles(g, "*", SearchOption.AllDirectories)
            .OrderBy(x => x, StringComparer.Ordinal).Select(f => f.Substring(g.Length) + "=" + File.ReadAllText(f)));
    }

    static string Camada(string nome, string versao)
    {
        var bytes = new byte[] { 0x4d, 0x5a, 0, 255, 200 }
            .Concat(Encoding.ASCII.GetBytes(Jogo.MarcaDaCamada + "\0" + (versao == null ? "" : "ARCSPOT-VERSAO=" + versao) + "\0lixo"));
        File.WriteAllBytes(Path.Combine(steam, nome), bytes.ToArray());
        return Path.Combine(steam, nome);
    }

    static void Main()
    {
        steam = Path.Combine(Path.GetTempPath(), "arcspot_steam");
        if (Directory.Exists(steam)) Directory.Delete(steam, true);
        g = Path.Combine(steam, "bib2/steamapps/common/Grand Theft Auto IV/GTAIV");
        Jogo j = null;
        string antes = null;

        Teste("acha o jogo na segunda biblioteca da Steam", () =>
        {
            Por(steam + "/steamapps/libraryfolders.vdf",
                "\"libraryfolders\"\n{\n \"0\" { \"path\"\t\t\"C:\\\\Nada\" }\n \"1\" { \"path\"  \"" + steam + "/bib2\" }\n}");
            Exige(Jogo.ProcurarNaSteam(steam) == null, "sem o jogo, nao inventa pasta");
            Por(g + "/GTAIV.exe", "x");
            Exige(Jogo.ProcurarNaSteam(steam) == g, "acha a pasta");
        });

        Teste("recusa a pasta do multiplayer e uma pasta qualquer", () =>
        {
            Por(g + "/GTRFClient.asi", "x");
            Exige(Erro(() => new Jogo(g)).Contains("multiplayer"), "multiplayer");
            File.Delete(g + "/GTRFClient.asi");
            Exige(Erro(() => new Jogo(null)) != "" && Erro(() => new Jogo(steam)) != "", "pasta sem o jogo");
        });

        Teste("lista os mods e esconde o FusionFix, porque os outros dependem dele", () =>
        {
            foreach (var p in new[] { "GTAIV.EFLC.FusionFix/a.img", "GCU_Car_Pack/IV_GCU_Car_Pack.img", "GCU_Car_Pack/sub/x.img",
                "common/data/handling.dat", "common/data/carcols.dat", "common/data/vehicles.ide", "common/data/outro_mod.dat",
                "pc/textures/webphotos_0.wtd", "pc/textures/webphotos_1.wtd", "Vegetacao/v.img" })
                Por(g + "/update/" + p, "conteudo de " + p);
            j = new Jogo(g);
            var m = j.Mods();
            Exige(m.Count == 2 && m[0].Nome.StartsWith("Carros reais") && m[0].Ligado && m[0].Partes.Count == 6 && m[1].Nome == "Vegetacao", "lista");
        });

        Teste("desliga os carros por inteiro, sem tocar no arquivo de outro mod, e religa igual", () =>
        {
            antes = Foto();
            j.Mudar(j.Mods()[0], false);
            Exige(!File.Exists(g + "/update/common/data/vehicles.ide") && !Directory.Exists(g + "/update/GCU_Car_Pack") && !Directory.Exists(g + "/update/pc"), "desligou");
            Exige(File.Exists(g + "/update/common/data/outro_mod.dat"), "o outro mod ficou");
            Exige(!j.Mods()[0].Ligado && j.Mods()[0].Partes.Count == 6, "lembra que esta desligado");
            j.Mudar(j.Mods()[0], true);
            Exige(Foto() == antes, "religar devolve tudo igual");
        });

        Teste("se algo falha no meio, desfaz: nenhum mod fica pela metade", () =>
        {
            Por(g + "/update_desligados/pc/textures/webphotos_1.wtd", "velho");
            antes = Foto();
            Exige(Erro(() => j.Mudar(j.Mods()[0], false)).Contains("webphotos_1") && Foto() == antes, "copia repetida");
            Directory.Delete(g + "/update_desligados", true);
            File.WriteAllText(g + "/update_desligados", "um arquivo no lugar da pasta");
            antes = Foto();
            Exige(Erro(() => j.Mudar(j.Mods()[0], false)).Contains("como estava") && Foto() == antes, "erro do sistema");
            File.Delete(g + "/update_desligados");
        });

        var nova = Camada("z_arcspot.asi", "0.4.0");
        Teste("sem o FusionFix ou sem a camada compilada, explica e nao mexe em nada", () =>
        {
            antes = Foto();
            Exige(Erro(() => j.LigarCamada(nova)).Contains("FusionFix") && Foto() == antes, "sem FusionFix");
            Por(g + "/dinput8.dll", "loader");
            Por(g + "/d3d9.dll", "dll do FusionFix");
            Por(g + "/plugins/GTAIV.EFLC.FusionFix.asi", "ff");
            antes = Foto();
            Exige(Erro(() => j.LigarCamada(nova + "x")) != "" && !j.CamadaLigada && Foto() == antes, "sem a camada");
        });

        Teste("liga a camada sem encostar na d3d9.dll do FusionFix, e desligar devolve a pasta igual", () =>
        {
            j.LigarCamada(nova);
            Exige(j.CamadaLigada && File.ReadAllText(g + "/d3d9.dll") == "dll do FusionFix", "ligou");
            Exige(File.ReadAllText(g + "/arcspot/arcspot.ini").Contains("[menu]"), "criou as teclas");
            j.AnotarMods();
            Exige(File.ReadAllText(g + "/arcspot/rotulo.txt") == "Carros reais + Vegetacao", "anotou os mods");
            j.DesligarCamada();
            Directory.Delete(g + "/arcspot", true);
            Exige(Foto() == antes, "desligou");
        });

        Teste("a escala muda so a linha dela no arcspot.ini", () =>
        {
            j.LigarCamada(nova);
            Exige(!j.EscalaLigada && File.ReadAllText(g + "/arcspot/arcspot.ini").Contains("[escala]\r\nligada=0"), "vem desligada");
            j.MudarEscala(true);
            var t = File.ReadAllText(g + "/arcspot/arcspot.ini");
            Exige(j.EscalaLigada && t.Contains("[escala]\r\nligada=1") && t.Contains("[menu]\r\nabrir=118") && !t.Contains("ligada=0"), "ligou");
            Por(g + "/arcspot/arcspot.ini", "[painel]\r\nmostrar=0\r\n\r\n[efeitos]\r\nligado=1\r\n");
            j.MudarEscala(true);
            t = File.ReadAllText(g + "/arcspot/arcspot.ini");
            Exige(j.EscalaLigada && t == "[painel]\r\nmostrar=0\r\n\r\n[efeitos]\r\nligado=1\r\n\r\n[escala]\r\nligada=1\r\n", "sem a secao");
            Por(g + "/arcspot/arcspot.ini", "[escala]\r\n[efeitos]\r\nligado=1\r\n");
            j.MudarEscala(true);
            Exige(j.EscalaLigada && File.ReadAllText(g + "/arcspot/arcspot.ini") == "[escala]\r\nligada=1\r\n[efeitos]\r\nligado=1\r\n", "secao vazia");
            j.MudarEscala(false);
            Exige(!j.EscalaLigada, "desligou");
            j.DesligarCamada();
            Directory.Delete(g + "/arcspot", true);
        });

        Teste("o motor proprio entra junto com a camada, vem desligado, e sai com ela", () =>
        {
            j.LigarCamada(nova);
            Exige(!j.MotorLigado && Erro(() => j.MudarMotor(true)).Contains("arcspot_motor.dll") && !j.MotorLigado, "sem a DLL nao liga");
            var dll = Path.Combine(Path.GetDirectoryName(nova), "arcspot_motor.dll");
            Por(dll, "uma DLL ARCSPOT-MOTOR-D3D9 1");
            Exige(j.CamadaDesatualizada(nova), "falta a DLL no jogo");
            j.LigarCamada(nova);
            Exige(!j.CamadaDesatualizada(nova) && File.Exists(g + "/arcspot/arcspot_motor.dll"), "copiou");
            j.MudarMotor(true);
            Exige(j.MotorLigado && !j.EscalaLigada && File.ReadAllText(g + "/arcspot/arcspot.ini").Contains("[motor]\r\nligado=1"), "ligou so ele");
            Por(dll, "uma DLL ARCSPOT-MOTOR-D3D9 2");
            Exige(j.CamadaDesatualizada(nova), "a DLL mudou");
            j.DesligarCamada();
            Exige(!File.Exists(g + "/arcspot/arcspot_motor.dll"), "saiu");
            File.Delete(dll);
            Directory.Delete(g + "/arcspot", true);
        });

        Teste("religar nao apaga a configuracao do usuario", () =>
        {
            Por(g + "/arcspot/arcspot.ini", "minhas teclas");
            j.LigarCamada(nova);
            Exige(File.ReadAllText(g + "/arcspot/arcspot.ini") == "minhas teclas", "arcspot.ini");
            j.DesligarCamada();
        });

        Teste("um plugin de outra pessoa com o nosso nome nao e trocado nem apagado", () =>
        {
            Por(plugin, "de outra pessoa");
            Exige(!j.CamadaLigada && Erro(() => j.LigarCamada(nova)) != "" && !j.CamadaDesatualizada(nova), "nao trocou");
            j.DesligarCamada();
            Exige(File.ReadAllText(plugin) == "de outra pessoa", "nao apagou");
            File.Delete(plugin);
        });

        Teste("tira a nossa d3d9.dll da versao 0.1, e so ela", () =>
        {
            var velha = Camada("velha.dll", null);
            File.Copy(velha, g + "/d3d9.dll", true);
            j.LigarCamada(nova);
            Exige(j.CamadaLigada && !File.Exists(g + "/d3d9.dll"), "ao ligar");
            File.Copy(velha, g + "/d3d9.dll", true);
            j.DesligarCamada();
            Exige(!File.Exists(g + "/d3d9.dll"), "ao desligar");
            Por(g + "/d3d9.dll", "dll do FusionFix");
        });

        Teste("percebe a camada velha dentro do jogo e troca", () =>
        {
            var velha = Camada("velha.asi", "0.3.3");
            Exige(!j.CamadaDesatualizada(nova) && j.VersaoNoJogo == null, "desligada, nao atualiza sozinha");
            j.LigarCamada(velha);
            Exige(j.VersaoNoJogo == "0.3.3" && j.CamadaDesatualizada(nova) && !j.CamadaDesatualizada(velha), "percebeu");
            Exige(!j.CamadaDesatualizada(nova + "x"), "sem a camada ao lado do launcher, nao mexe");
            j.LigarCamada(nova);
            Exige(j.VersaoNoJogo == "0.4.0" && !j.CamadaDesatualizada(nova), "trocou");
        });

        Teste("resume o quadro repetido, e nao inventa resultado de um arquivo estranho", () =>
        {
            Exige(j.ResumoDoQuadro() == null && j.QuadroGravado.EndsWith("quadro.arcq"), "sem arquivo");
            Por(g + "/arcspot/quadro.txt", "IMAGEM: IDENTICA\r\nQUADRO: 5.21 ms no processador\r\n\r\nresto");
            Exige(j.ResumoDoQuadro() == "Imagem identica, 5.21 ms no processador. Detalhes em quadro.txt.", "resumo");
            Por(g + "/arcspot/quadro.txt", "IMAGEM: IDENTICA\r\nQUADRO: 5.21 ms no processador\r\nINCOMPLETO: parou em medir as etapas\r\n\r\nresto");
            Exige(j.ResumoDoQuadro() == "A repetição não chegou ao fim: parou em medir as etapas. O que deu para medir está em quadro.txt.", "incompleto");
            Por(g + "/arcspot/quadro.txt", "ERRO: a gravacao esta incompleta\r\n");
            Exige(j.ResumoDoQuadro() == "Não deu para repetir: a gravacao esta incompleta.", "erro");
            Por(g + "/arcspot/quadro.txt", "outra coisa");
            Exige(j.ResumoDoQuadro() == null, "estranho");
            File.Delete(g + "/arcspot/quadro.txt");
        });

        Teste("diz por que a analise do quadro falhou, em uma linha", () =>
        {
            Exige(j.PaginaDaAnalise == Path.Combine(j.PastaArcspot, "quadro_analise.html"), "pagina");
            Exige(Jogo.ErroDaAnalise("\r\nquadro.arcq: acabou no meio\r\n\r\nresto") == "Não deu para analisar: quadro.arcq: acabou no meio", "motivo");
            Exige(Jogo.ErroDaAnalise("") == "Não deu para analisar." && Jogo.ErroDaAnalise(null) == "Não deu para analisar.", "sem motivo");
        });

        Teste("le as medicoes que a camada gravou, e pula linha estragada", () =>
        {
            File.Copy(Path.Combine(Path.GetTempPath(), "arcspot_teste/arcspot/medicoes.csv"), g + "/arcspot/medicoes.csv", true);
            var gravadas = j.Medicoes().Count;
            File.AppendAllText(g + "/arcspot/medicoes.csv", "linha quebrada;1\r\n2026-12-17 02:41;sem mods;Vulkan;1920x1080;60.2;3100;51.5;38.9;19.42;2.10\r\n");
            var m = j.Medicoes();
            // as 11 da camada e a linha da versao antiga, que continua sendo lida
            Exige(gravadas == 12 && m.Count == 13 && m[0].Api == "Vulkan" && m[0].Fps == 51.5 && m[11].UmPorcento == 40.0, "medicoes");
            Exige(m[12].Fps == 35.1 && m[12].Data == "2026-12-17 13:37", "linha da versao antiga");
            Exige(m[9].Mods == "Carros reais, teste + Efeitos" && m[8].Mods == "Carros reais, teste + Efeitos em parte", "marca dos efeitos");
            Exige(m[7].Mods == "Carros reais, teste + Efeitos + Raio-X", "marca do raio-x");
            Exige(m[1].Mods == "Carros reais, teste + Escala", "marca da escala");
            Exige(m[4].Mods.EndsWith(" + Reflexo alternado"), "marca do reflexo alternado");
            Exige(m[3].Mods.Contains(" + Sombras alternadas"), "marca das sombras alternadas");
        });
    }
}

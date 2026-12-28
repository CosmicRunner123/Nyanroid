// Latin kerning of LITBUS_WIN32.exe 0x447840, evaluated from its code: units for each pair (rows: the left letter, A-Z a-z), then
// what single sizes add in pixels. pixels = size * unit / 36, rounded away from 0, + the addition.
constexpr float kEarlyPairDivisor = 36.0f;
constexpr float kEarlyPairValues[] = {-2.0f, -1.5f, -1.0f, -0.5f, 1.0f, 2.0f, 3.0f, 4.0f, 6.0f};  // A, B, ...; "." is 0
constexpr const char* kEarlyPairs[52] = {
    "FFFFFFFFF.FFFFFFFFFIFIIEI..FF.F..FF..FFF.FFFFFFFF.F.",  // A
    ".CA.CCACC.CCCCACACC.C.....CEC.C..E..EE..C.C.C.C.....",  // B
    "...................F.EF.F...........................",  // C
    ".CA.CCACC.CCCCACACCFCFF.F..E.....E..EE..C...........",  // D
    "....................................................",  // E
    "I.........................F.F.F.........F.F.F.F.....",  // F
    ".......................F............................",  // G
    "F.C...C.......C.C...................................",  // H
    "F.C...C.......C.C.....................CC............",  // I
    "....................................................",  // J
    "F.........................F.F.F.........F.F.F.F...G.",  // K
    "FFFFFFFFF.FFFFFFFF.IFII.I...........................",  // L
    "C.C...C.......C.C...................................",  // M
    "F.C...C.......C.C...................................",  // N
    ".CA.CCACC.CCCCACACCFCFF.F..E.....E..EE..............",  // O
    ".CA.CCACC.CCCCACACC.C......E.....E..EE..............",  // P
    ".CA.CCACC.CCCCACACCFCFF.F..E.....E..EE..............",  // Q
    "EEEEEEEEEEEEEEEEEEEFEFFEFEEEEEEEEE.EEEEEEEEEEEEEEEEE",  // R
    ".C.ECC.CC.CCCC.C.CCFCFF.F..E........EE..............",  // S
    "I.........................G.G.G.G.....GGGGGGG.G.GGGG",  // T
    "..C...C.......C.C.........F.F.F.F.....F.FFFFF.F.FFFF",  // U
    "I..H...............F......G.G.G.G.....GGGGGGG.G.GGGG",  // V
    "IEEHEEEEEEEEEEEEEEEEEEEEEEGEGEGEGEEEEEGGGGGGGEGEGGGG",  // W
    "F...................................................",  // X
    "I.........................G.G.G.G.....GGGGGGG.G.GGGG",  // Y
    "....................................................",  // Z
    "...........................FEEEF.FFFFFFFEFEEEFFGGFGE",  // a
    "..............................C....G....C...C..FFFF.",  // b
    "...............................................FF.F.",  // c
    "..........................E.E.E...E.....E.E.E.E...E.",  // d
    "...........................FC.C..F..F...C.....BFFFF.",  // e
    "..........................E.EEE.........E.E.........",  // f
    "....................................................",  // g
    "..........................E.E.E...E.....E.E.EFE...E.",  // h
    "..........................E.E.E....G....E.E.E.EE....",  // i
    "............................C.C.........C...........",  // j
    "EEEEEEEEEEEEEEEEEEEEEEEEEEEEEEEEEEEEEEEEEEEEEEEEEEEE",  // k
    "..........................E.E.............E.E.E...E.",  // l
    "..........................EEE.E..F..F.E.EFE.E.E...E.",  // m
    "..........................E.EEE.EEE.E...E.E.EFEFF.F.",  // n
    "..........................C.CCC.........C..CC..FFFF.",  // o
    "...............................................FFFF.",  // p
    "..........................E.E.E.........E.E.E.E.....",  // q
    "....................................................",  // r
    "...........................E........EE..........EF..",  // s
    "...........................E........EE........D.....",  // t
    "..........................EFEEE..FE.E.E.EFE...F...E.",  // u
    "..........................F.FFF..F...F..FFF.........",  // v
    "EEEEEEEEEEEEEEEEEEEEEEEEEEFEFFFEEFEEEFEEFFFEEEEEEEEE",  // w
    "..........................F.FFF.........F.F.........",  // x
    "..........................F.FFF..F...F..EFF.........",  // y
    "....................................................",  // z
};
struct EarlyPairFix {
    uint8_t size;
    int8_t add;
    const char* pairs;
};
constexpr EarlyPairFix kEarlyPairFixes[] = {
    {16, -1, "Aranermp"},
    {16, 1, "MMPMfu"},
    {18, -2, "budsjulu"},
    {18, -1,
     "AuBuCuDuEuFuGuHuIuJuKuLuMuNuOuPuQuRuSuTuUuVuWuXuYuZuaubicudedidudyedeseufofuguhahehihohuiaicieioisiukumamemund"
     "nenonsnupuquruslsutuvuwiwswuxuyuzu"},
    {18, 1,
     "nboAoBoCoDoEoFoGoHoIoJoKoLoMoNoOoPoQoRoSoToUoVoWoXoYoZoaocodoeofogohoiojolomonooopoqosotovowoxoyozuAuBuCuDuEuF"
     "uGuHuIuJuKuLuMuNuOuPuQuRuSuTuUuVuWuXuYuZuaubucudueufuguhuiujukulumunuoupuqurusutuvuwuxuyuzyb"},
    {18, 2, "obokor"},
    {20, -2, "daduiejuluou"},
    {20, -1,
     "acadanaparasaubabrbudedhdidndodseaedekenereshahehihoiaicioiskelancndnengninonspapepiplpoprpurssesksnsosssutu"},
    {20, 1, "mbnbobubut"},
    {24, -1,
     "ATBoCSCoPuSeSoUrasbaeaebedehekeneresheiaicieioisjulamamempnaneogokonseskslsnucueuhuiukuoupvcvevo"},
    {24, 1, "drhrnbnvvy"},
    {28, -2, "deebehuh"},
    {28, -1,
     "AaAcBaCaDaEaFaGaHaIaJaKaLaNaOaPaQaRaSaSeSoTaUaXaYaZaaAaBaCaDaEaFaGaHaIaJaKaLaMaNaOaPaQaRaSaTaUaVaWaXaYaZaaabae"
     "afahaiajakalanaoapaqataxcaccceclcodadcdidodsdyeaedekenesevexfahahehohtiaicieioisjajcjejojskakbkikslaldlolrlsma"
     "memonAnBnCnDnEnFnGnHnInJnKnLnMnNnOnPnQnRnSnTnUnVnWnXnYnZnancndnenfnhninjnmnonpnqnrnsntnunvnwnxnynzolovowpapeph"
     "plpoprqasascseshslsnsosssttatltruaudukupvavewawdwewhwoxayaydyeyoza"},
    {28, 1, "MeMoVeVoWeWoaglworvy"},
    {30, -2, "buebehicisjajojujylaluntov"},
    {30, -1,
     "FoGoPuSeacaiakalanapatavaybabcbjblbycaccceckclcoctcudadcdedidodsdudyeaedegelenepeqeresevewexeyfafogaglgoguhahc"
     "hehihohthuiaidieigioivkekslolsmamemompmsmunancndnengninooboiokolooouowpapepiplpoppprpuqusaseslsospsssutatltrts"
     "tuvavevowawdwewhwiwoxcxeyaye"},
    {30, 1, "Maagulunut"},
    {31, -2, "CS"},
    {31, -1, "ATFSPSRSSO"},
    {31, 2, "OR"},
    {32, -1, "anbabucuedevgyhohtjulunentouowpapeprslsotawo"},
    {32, 1, "roulusut"},
    {36, -2, "caceehekesoupesaseve"},
    {36, -1,
     "AaAsBaBsCaCsDaDsEaEsFaFsGaGsHaHsIaIsJaJsKaKsLaLsMaMsOaOsPaPsQaQsRaRsSaSsTaTsUaUsVaVsWaWsXaXsYaYsZaZsaaabacaeaf"
     "anatavaybabscocrcscudadedodseaebecedeeefegeiejelemeneoepeqeteuevewexeyezfafefsgagegshahehsiaieisjajejsjukakeks"
     "lalelsmamemsnancnengnsntoaobocodoeofogohoiojokolomooopoqosotovowoxoyozpapopsqaqeqsrarersrusAsBsCsDsEsFsGsHsIsJ"
     "sKsLsMsNsOsPsQsRsSsTsUsVsWsXsYsZsbscsdsfsgshsisjskslsmsnsospsqsrssstsusvswsxsysztatetsuauevavswawewhwsxaxexsya"
     "yeyszazezs"},
    {36, 1,
     "NbNcNdNeNfNgNhNiNjNkNlNmNnNoNpNqNrNtNuNvNwNxNyNzinmiubucudufuguhuiujukulumunuouqurusutuuuvuwuxuyuz"},
};
constexpr uint8_t kEarlyPairSizes[] = {8, 12, 14, 16, 18, 20, 22, 24, 28, 30, 31, 32, 36};

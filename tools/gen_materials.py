#!/usr/bin/env python3
"""Generate data/materials.txt: the full periodic table + compounds.

Physical anchors (density, melting point, boiling point) are standard
published values. Mechanical values for common structural elements are
real-order values; for exotic/synthetic elements they are class-based
estimates (the game data file header says so). Superheavy elements
(104+) have estimated properties in reality too; they are marked
"(synthetic, estimated)" in their category.
"""
import os

OUT = os.path.join(os.path.dirname(__file__), "..", "data", "materials.txt")

# name, symbol, density kg/m3, melt K, boil K, (r,g,b), mohs, tensile MPa,
# opts: state, flamm, ignition, tcond, hcap, elec, corr, youngs(GPa), brittle
E = [
 ("Hydrogen","H",0.09,14,20,(190,220,255),0,0,dict(state="gas",flamm=1.0,ignition=800,tcond=0.18,hcap=14300,elec=0.0)),
 ("Helium","He",0.18,1,4,(220,220,235),0,0,dict(state="gas",tcond=0.15,hcap=5193)),
 ("Lithium","Li",534,454,1615,(206,206,214),0.6,15,dict(tcond=85,hcap=3582,elec=0.18,youngs=5,brittle=0.2)),
 ("Beryllium","Be",1850,1560,2742,(201,201,196),5.5,448,dict(tcond=200,hcap=1825,elec=0.42,youngs=287,brittle=0.7)),
 ("Boron","B",2340,2349,4200,(58,52,48),9.3,320,dict(tcond=27,hcap=1030,elec=0.01,youngs=400,brittle=0.95)),
 ("Carbon","C",2267,3823,4098,(38,38,42),1.5,40,dict(tcond=129,hcap=709,elec=0.05,youngs=10,brittle=0.8)),
 ("Nitrogen","N",1.25,63,77,(200,215,240),0,0,dict(state="gas",tcond=0.026,hcap=1040)),
 ("Oxygen","O",1.43,54,90,(170,205,245),0,0,dict(state="gas",tcond=0.027,hcap=918)),
 ("Fluorine","F",1.7,53,85,(214,226,160),0,0,dict(state="gas",corr=1.0,tcond=0.028,hcap=820)),
 ("Neon","Ne",0.9,25,27,(235,200,205),0,0,dict(state="gas",tcond=0.049,hcap=1030)),
 ("Sodium","Na",971,371,1156,(198,198,205),0.5,10,dict(tcond=141,hcap=1230,elec=0.35,corr=0.9,youngs=10,brittle=0.15)),
 ("Magnesium","Mg",1738,923,1363,(205,205,205),2.5,220,dict(tcond=156,hcap=1023,elec=0.37,youngs=45,flamm=0.35,ignition=750)),
 ("Aluminium","Al",2700,933,2792,(211,215,219),2.75,310,dict(tcond=237,hcap=897,elec=0.61,youngs=69,brittle=0.3)),
 ("Silicon","Si",2329,1687,3538,(104,112,128),6.5,170,dict(tcond=149,hcap=705,elec=0.02,youngs=170,brittle=0.95)),
 ("Phosphorus","P",1823,317,554,(232,228,205),0.5,10,dict(flamm=1.0,ignition=308,tcond=0.24,hcap=770,brittle=0.6)),
 ("Sulfur","S",2070,388,718,(238,214,64),2.0,16,dict(flamm=0.6,ignition=505,tcond=0.21,hcap=710,brittle=0.9)),
 ("Chlorine","Cl",3.2,172,239,(196,226,130),0,0,dict(state="gas",corr=1.0,tcond=0.009,hcap=479)),
 ("Argon","Ar",1.78,84,87,(215,215,228),0,0,dict(state="gas",tcond=0.018,hcap=520)),
 ("Potassium","K",862,337,1032,(199,199,206),0.4,8,dict(tcond=102,hcap=757,elec=0.23,corr=0.95,youngs=3,brittle=0.15)),
 ("Calcium","Ca",1550,1115,1757,(210,208,198),1.75,110,dict(tcond=200,hcap=647,elec=0.05,corr=0.6,youngs=20)),
 ("Scandium","Sc",2985,1814,3109,(208,208,208),3.0,260,dict(tcond=16,hcap=568,elec=0.03,youngs=74)),
 ("Titanium","Ti",4506,1941,3560,(198,201,206),6.0,950,dict(tcond=22,hcap=523,elec=0.04,youngs=116,brittle=0.35)),
 ("Vanadium","V",6110,2183,3680,(160,166,172),6.7,800,dict(tcond=31,hcap=489,elec=0.09,youngs=128)),
 ("Chromium","Cr",7190,2180,2944,(196,204,212),8.5,690,dict(tcond=94,hcap=449,elec=0.13,youngs=279,brittle=0.6)),
 ("Manganese","Mn",7470,1519,2334,(203,196,190),6.0,500,dict(tcond=7.8,hcap=479,elec=0.01,youngs=198,brittle=0.7)),
 ("Iron","Fe",7874,1811,3134,(168,170,173),4.0,350,dict(tcond=80,hcap=449,elec=0.17,corr=0.55,youngs=211,brittle=0.3)),
 ("Cobalt","Co",8900,1768,3200,(178,182,196),5.0,850,dict(tcond=100,hcap=421,elec=0.28,youngs=209)),
 ("Nickel","Ni",8908,1728,3186,(186,188,182),4.0,660,dict(tcond=91,hcap=444,elec=0.24,corr=0.25,youngs=200)),
 ("Copper","Cu",8960,1358,2835,(208,120,72),3.0,330,dict(tcond=401,hcap=385,elec=1.0,corr=0.3,youngs=130,brittle=0.2)),
 ("Zinc","Zn",7140,693,1180,(176,190,198),2.5,200,dict(tcond=116,hcap=388,elec=0.29,corr=0.5,youngs=108,brittle=0.5)),
 ("Gallium","Ga",5904,303,2673,(203,208,214),1.5,40,dict(tcond=41,hcap=371,elec=0.03,youngs=10,brittle=0.4)),
 ("Germanium","Ge",5323,1211,3106,(146,150,156),6.0,130,dict(tcond=60,hcap=320,elec=0.01,youngs=103,brittle=0.95)),
 ("Arsenic","As",5727,1090,887,(150,148,142),3.5,30,dict(tcond=50,hcap=329,elec=0.05,brittle=0.95)),
 ("Selenium","Se",4819,494,958,(168,84,72),2.0,30,dict(tcond=0.5,hcap=321,elec=0.0,brittle=0.9)),
 ("Bromine","Br",3110,266,332,(148,52,30),0,0,dict(state="liquid",corr=0.9,tcond=0.12,hcap=474)),
 ("Krypton","Kr",3.75,116,120,(218,220,226),0,0,dict(state="gas",tcond=0.0095,hcap=248)),
 ("Rubidium","Rb",1532,312,961,(200,198,204),0.3,6,dict(tcond=58,hcap=363,elec=0.14,corr=0.95,youngs=2.4)),
 ("Strontium","Sr",2630,1050,1655,(208,206,200),1.5,90,dict(tcond=35,hcap=300,elec=0.06,corr=0.6,youngs=16)),
 ("Yttrium","Y",4472,1799,3609,(206,206,206),3.0,260,dict(tcond=17,hcap=298,elec=0.03,youngs=64)),
 ("Zirconium","Zr",6511,2128,4682,(200,202,204),5.0,520,dict(tcond=23,hcap=278,elec=0.04,youngs=95)),
 ("Niobium","Nb",8570,2750,5017,(170,174,180),6.0,580,dict(tcond=54,hcap=265,elec=0.11,youngs=105)),
 ("Molybdenum","Mo",10280,2896,4912,(178,180,184),5.5,800,dict(tcond=139,hcap=251,elec=0.31,youngs=329,brittle=0.5)),
 ("Technetium","Tc",11000,2430,4538,(190,190,192),5.0,600,dict(tcond=51,hcap=250,elec=0.08,youngs=320)),
 ("Ruthenium","Ru",12370,2607,4423,(172,182,182),6.5,700,dict(tcond=117,hcap=238,elec=0.23,youngs=447,brittle=0.6)),
 ("Rhodium","Rh",12410,2237,3968,(206,208,210),6.0,820,dict(tcond=150,hcap=243,elec=0.37,youngs=380)),
 ("Palladium","Pd",12020,1828,3236,(208,206,202),3.75,520,dict(tcond=72,hcap=244,elec=0.16,youngs=121)),
 ("Silver","Ag",10497,1235,2435,(224,226,228),2.5,300,dict(tcond=429,hcap=235,elec=1.06,corr=0.2,youngs=83,brittle=0.25)),
 ("Cadmium","Cd",8650,594,1040,(196,200,204),2.0,200,dict(tcond=97,hcap=232,elec=0.23,corr=0.4,youngs=50)),
 ("Indium","In",7310,430,2345,(204,206,210),1.2,15,dict(tcond=82,hcap=233,elec=0.20,youngs=11,brittle=0.2)),
 ("Tin","Sn",7310,505,2875,(212,214,216),1.5,220,dict(tcond=67,hcap=228,elec=0.15,corr=0.35,youngs=50,brittle=0.3)),
 ("Antimony","Sb",6697,904,1860,(188,190,192),3.0,100,dict(tcond=24,hcap=207,elec=0.04,youngs=55,brittle=0.9)),
 ("Tellurium","Te",6240,723,1261,(176,172,168),2.25,60,dict(tcond=3,hcap=202,elec=0.01,youngs=43,brittle=0.9)),
 ("Iodine","I",4933,387,457,(96,72,120),0.5,10,dict(tcond=0.45,hcap=214,corr=0.6,brittle=0.7)),
 ("Xenon","Xe",5.9,161,165,(210,216,226),0,0,dict(state="gas",tcond=0.0057,hcap=158)),
 ("Caesium","Cs",1879,302,944,(216,206,190),0.2,4,dict(tcond=36,hcap=242,elec=0.08,corr=1.0,youngs=1.7)),
 ("Barium","Ba",3594,1000,2170,(204,206,200),1.25,60,dict(tcond=18,hcap=204,elec=0.05,corr=0.7,youngs=13)),
 ("Lanthanum","La",6146,1193,3737,(206,208,208),2.5,150,dict(tcond=13,hcap=195,elec=0.03,youngs=37)),
 ("Cerium","Ce",6689,1068,3716,(208,208,204),2.5,120,dict(tcond=11,hcap=192,elec=0.02,flamm=0.3,ignition=440)),
 ("Praseodymium","Pr",6770,1208,3793,(204,208,204),2.5,140,dict(tcond=13,hcap=193,elec=0.02,youngs=37)),
 ("Neodymium","Nd",7007,1297,3347,(202,206,208),2.5,170,dict(tcond=16,hcap=190,elec=0.03,youngs=41)),
 ("Promethium","Pm",7264,1315,3273,(204,204,204),2.5,150,dict(tcond=15,hcap=180,elec=0.02,youngs=46)),
 ("Samarium","Sm",7520,1345,2067,(208,206,200),2.5,160,dict(tcond=13,hcap=197,elec=0.02,youngs=50)),
 ("Europium","Eu",5243,1099,1802,(206,206,202),2.0,90,dict(tcond=14,hcap=182,elec=0.02,corr=0.7,youngs=18)),
 ("Gadolinium","Gd",7895,1585,3546,(206,208,208),2.5,190,dict(tcond=11,hcap=236,elec=0.02,youngs=55)),
 ("Terbium","Tb",8219,1629,3503,(204,206,206),2.5,180,dict(tcond=11,hcap=182,elec=0.02,youngs=56)),
 ("Dysprosium","Dy",8551,1680,2840,(206,208,208),2.5,230,dict(tcond=11,hcap=170,elec=0.02,youngs=61)),
 ("Holmium","Ho",8795,1734,2993,(208,208,206),2.5,230,dict(tcond=16,hcap=165,elec=0.02,youngs=60)),
 ("Erbium","Er",9066,1770,3141,(208,206,208),2.5,240,dict(tcond=15,hcap=168,elec=0.02,youngs=70)),
 ("Thulium","Tm",9321,1818,2223,(206,208,208),2.5,240,dict(tcond=17,hcap=160,elec=0.02,youngs=74)),
 ("Ytterbium","Yb",6965,1097,1469,(208,208,206),2.0,90,dict(tcond=39,hcap=155,elec=0.06,youngs=24)),
 ("Lutetium","Lu",9841,1925,3675,(206,208,210),2.5,260,dict(tcond=16,hcap=154,elec=0.03,youngs=68)),
 ("Hafnium","Hf",13310,2506,4876,(196,198,200),5.5,480,dict(tcond=23,hcap=144,elec=0.05,youngs=78)),
 ("Tantalum","Ta",16650,3290,5731,(168,176,186),6.5,760,dict(tcond=58,hcap=140,elec=0.13,youngs=186,brittle=0.3)),
 ("Tungsten","W",19250,3695,5828,(186,188,190),7.5,980,dict(tcond=173,hcap=132,elec=0.31,youngs=411,brittle=0.55)),
 ("Rhenium","Re",21020,3459,5869,(190,192,194),7.0,1100,dict(tcond=48,hcap=137,elec=0.09,youngs=463)),
 ("Osmium","Os",22590,3306,5285,(178,186,196),7.0,700,dict(tcond=88,hcap=130,elec=0.20,youngs=559,brittle=0.8)),
 ("Iridium","Ir",22560,2719,4701,(208,204,196),6.5,880,dict(tcond=147,hcap=131,elec=0.32,corr=0.05,youngs=528,brittle=0.6)),
 ("Platinum","Pt",21450,2041,4098,(214,212,206),3.5,280,dict(tcond=72,hcap=133,elec=0.16,corr=0.05,youngs=168,brittle=0.25)),
 ("Gold","Au",19320,1337,3129,(238,196,72),2.5,220,dict(tcond=318,hcap=129,elec=0.75,corr=0.02,youngs=79,brittle=0.15)),
 ("Mercury","Hg",13546,234,630,(196,200,204),0,0,dict(state="liquid",tcond=8.3,hcap=140,elec=0.02)),
 ("Thallium","Tl",11850,577,1746,(202,204,206),1.2,30,dict(tcond=46,hcap=129,elec=0.06,youngs=8,brittle=0.3)),
 ("Lead","Pb",11340,601,2022,(128,134,142),1.5,18,dict(tcond=35,hcap=129,elec=0.08,corr=0.4,youngs=16,brittle=0.3)),
 ("Bismuth","Bi",9780,545,1837,(216,190,196),2.25,32,dict(tcond=8,hcap=122,elec=0.015,youngs=32,brittle=0.9)),
 ("Polonium","Po",9196,527,1235,(200,200,198),3.0,60,dict(tcond=20,hcap=120,elec=0.04,youngs=40,brittle=0.7)),
 ("Astatine","At",7000,575,610,(90,84,80),3.0,40,dict(tcond=2,hcap=120,brittle=0.8)),
 ("Radon","Rn",9.73,202,211,(216,220,224),0,0,dict(state="gas",tcond=0.0036,hcap=94)),
 ("Francium","Fr",1870,300,950,(202,200,200),0.3,4,dict(tcond=15,hcap=120,corr=1.0)),
 ("Radium","Ra",5500,973,2010,(208,208,204),2.0,80,dict(tcond=19,hcap=120,elec=0.02,youngs=20)),
 ("Actinium","Ac",10070,1323,3471,(206,208,210),3.0,150,dict(tcond=12,hcap=120,elec=0.02,youngs=30)),
 ("Thorium","Th",11724,2023,5061,(196,198,200),3.0,300,dict(tcond=54,hcap=118,elec=0.11,youngs=79)),
 ("Protactinium","Pa",15370,1841,4300,(190,192,194),4.0,400,dict(tcond=47,hcap=120,elec=0.09,youngs=100,brittle=0.6)),
 ("Uranium","U",19050,1405,4404,(172,178,170),6.0,600,dict(tcond=27,hcap=116,elec=0.06,corr=0.4,youngs=208,brittle=0.5)),
 ("Neptunium","Np",20450,917,4273,(196,196,194),4.0,500,dict(tcond=6,hcap=120,elec=0.02,youngs=100)),
 ("Plutonium","Pu",19816,913,3501,(204,198,188),4.0,400,dict(tcond=7,hcap=130,elec=0.01,corr=0.5,youngs=96,brittle=0.6)),
 ("Americium","Am",12000,1449,2880,(204,204,202),3.5,300,dict(tcond=10,hcap=120,elec=0.02,youngs=80)),
 ("Curium","Cm",13510,1613,3383,(202,202,200),3.5,320,dict(tcond=10,hcap=120,elec=0.02,youngs=80)),
 ("Berkelium","Bk",14790,1259,2900,(202,202,202),3.5,300,dict(tcond=10,hcap=120,elec=0.02,youngs=80)),
 ("Californium","Cf",15100,1173,1743,(202,202,202),3.5,300,dict(tcond=10,hcap=120,elec=0.02,youngs=80)),
 ("Einsteinium","Es",8840,1133,1269,(204,204,204),3.0,200,dict(tcond=10,hcap=120,elec=0.02,youngs=60)),
 ("Fermium","Fm",9700,1127,1800,(204,204,204),3.0,200,dict(tcond=10,hcap=120,elec=0.02,youngs=60)),
 ("Mendelevium","Md",10300,1100,1800,(204,204,204),3.0,200,dict(tcond=10,hcap=120,elec=0.02,youngs=60)),
 ("Nobelium","No",9900,1100,1800,(204,204,204),3.0,200,dict(tcond=10,hcap=120,elec=0.02,youngs=60)),
 ("Lawrencium","Lr",15600,1900,2000,(202,202,202),3.5,250,dict(tcond=10,hcap=120,elec=0.02,youngs=70)),
 ("Rutherfordium","Rf",23000,2400,2600,(200,200,200),4.0,300,dict(tcond=10,hcap=120,elec=0.02,youngs=80)),
 ("Dubnium","Db",29000,2400,2600,(200,200,200),4.0,300,dict(tcond=10,hcap=120,elec=0.02,youngs=80)),
 ("Seaborgium","Sg",35000,2400,2600,(200,200,200),4.0,300,dict(tcond=10,hcap=120,elec=0.02,youngs=80)),
 ("Bohrium","Bh",37000,2400,2600,(200,200,200),4.0,300,dict(tcond=10,hcap=120,elec=0.02,youngs=80)),
 ("Hassium","Hs",41000,2400,2600,(200,200,200),4.5,320,dict(tcond=10,hcap=120,elec=0.02,youngs=90)),
 ("Meitnerium","Mt",35000,2400,2600,(200,200,200),4.0,300,dict(tcond=10,hcap=120,elec=0.02,youngs=80)),
 ("Darmstadtium","Ds",34800,2400,2600,(200,200,200),4.0,300,dict(tcond=10,hcap=120,elec=0.02,youngs=80)),
 ("Roentgenium","Rg",28700,2400,2600,(200,200,200),4.0,300,dict(tcond=10,hcap=120,elec=0.02,youngs=80)),
 ("Copernicium","Cn",23000,1100,1300,(200,200,200),3.0,150,dict(tcond=10,hcap=120,elec=0.02,youngs=50)),
 ("Nihonium","Nh",16000,700,1400,(202,202,202),2.5,120,dict(tcond=10,hcap=120,elec=0.02,youngs=40)),
 ("Flerovium","Fl",14000,210,300,(202,202,202),2.0,80,dict(tcond=10,hcap=120,elec=0.02,youngs=30)),
 ("Moscovium","Mc",13500,670,1400,(202,202,202),2.5,120,dict(tcond=10,hcap=120,elec=0.02,youngs=40)),
 ("Livermorium","Lv",12900,700,1100,(202,202,202),2.5,120,dict(tcond=10,hcap=120,elec=0.02,youngs=40)),
 ("Tennessine","Ts",7300,700,900,(120,110,100),3.0,60,dict(tcond=2,hcap=120,brittle=0.8)),
 ("Oganesson","Og",7200,325,450,(216,218,222),0,0,dict(state="gas",tcond=0.01,hcap=100)),
]

def fmt(x):
    if x is None: return "0"
    if isinstance(x, float) and x == int(x): return str(int(x))
    return ("%g" % x)

def row(name, formula, category, state, color, density, hardness, tensile,
        compressive=None, shear=None, youngs=10, brittle=0.5, ductile=None,
        tcond=1.0, hcap=800, melt=0, boil=0, melt_to="-", boil_to="-",
        elec=0.0, friction=0.6, flamm=0.0, ignition=0, corr=0.0,
        burn_to="-", compress_to="-", energy=0):
    if compressive is None: compressive = tensile * 1.3
    if shear is None: shear = tensile * 0.6
    if ductile is None: ductile = max(0.0, 1.0 - brittle)
    fields = [name, formula, category, state,
              "%d,%d,%d" % color, fmt(density), fmt(hardness), fmt(tensile),
              fmt(compressive), fmt(shear), fmt(youngs), fmt(brittle),
              fmt(ductile), fmt(tcond), fmt(hcap), fmt(melt), fmt(boil),
              melt_to, boil_to, fmt(elec), fmt(friction), fmt(flamm),
              fmt(ignition), fmt(corr), burn_to, compress_to, fmt(energy)]
    return "|".join(fields)

lines = []
lines.append("# Unified Voxel Sandbox material database. One material per line,")
lines.append("# pipe-separated; see src/materials/materials.c for the field list.")
lines.append("# Physical anchors (density, melt/boil) are published values;")
lines.append("# mechanicals for exotic elements are class-based estimates.")
lines.append(row("Air", "-", "Gas", "gas", (168, 206, 235), 1.2, 0, 0, 0, 0,
                 youngs=0, brittle=0, tcond=0.026, hcap=1005))

for i, (name, sym, dens, melt, boil, col, mohs, tens, o) in enumerate(E):
    z = i + 1
    state = o.get("state", "solid")
    cat = "Element"
    if z >= 104: cat = "Element (synthetic, estimated)"
    elif state == "gas": cat = "Element (gas)"
    elif state == "liquid": cat = "Element (liquid)"
    brittle = o.get("brittle", 0.35 if state == "solid" else 0.0)
    lines.append(row(name, sym, cat, state, col, dens, mohs, tens,
                     youngs=o.get("youngs", 60 if state == "solid" else 0),
                     brittle=brittle,
                     tcond=o.get("tcond", 20), hcap=o.get("hcap", 400),
                     melt=melt, boil=boil,
                     elec=o.get("elec", 0.05), friction=0.55,
                     flamm=o.get("flamm", 0.0), ignition=o.get("ignition", 0),
                     corr=o.get("corr", 0.1)))

# ---- molten forms for a few key elements (freeze_to resolves back) ----
lines.append(row("Molten Iron", "Fe(l)", "Molten metal", "liquid", (255, 140, 40), 7000, 0, 0, 0, 0, tcond=54, hcap=820, boil=3134, friction=0.3))
lines.append(row("Molten Aluminium", "Al(l)", "Molten metal", "liquid", (255, 170, 80), 2375, 0, 0, 0, 0, tcond=100, hcap=1180, boil=2792, friction=0.3))
lines.append(row("Molten Copper", "Cu(l)", "Molten metal", "liquid", (255, 150, 60), 8020, 0, 0, 0, 0, tcond=170, hcap=494, boil=2835, friction=0.3))
lines.append(row("Molten Gold", "Au(l)", "Molten metal", "liquid", (255, 190, 70), 17310, 0, 0, 0, 0, tcond=130, hcap=160, boil=3129, friction=0.3))
lines.append(row("Molten Silicon", "Si(l)", "Molten metal", "liquid", (255, 160, 90), 2570, 0, 0, 0, 0, tcond=60, hcap=900, boil=3538, friction=0.3))

# point element melt_to at the molten rows
def set_melt(name, target):
    for i, l in enumerate(lines):
        if l.startswith(name + "|"):
            f = l.split("|")
            f[17] = target
            lines[i] = "|".join(f)
            return
    raise SystemExit("missing " + name)
set_melt("Iron", "Molten Iron")
set_melt("Aluminium", "Molten Aluminium")
set_melt("Copper", "Molten Copper")
set_melt("Gold", "Molten Gold")
set_melt("Silicon", "Molten Silicon")

# ---- compounds and engineering materials (full control) ----
X = [
 row("Bedrock", "-", "Terrain", "solid", (72, 70, 76), 3000, 10, 100000, 100000, 100000, youngs=1000, brittle=0.5, tcond=2, hcap=800),
 row("Stone", "SiO2+", "Terrain", "solid", (128, 126, 122), 2650, 6.5, 15, 150, 40, youngs=50, brittle=0.9, tcond=1.4, hcap=790, melt=1923, melt_to="Molten Rock", friction=0.8, corr=0.05),
 row("Molten Rock", "lava", "Molten", "liquid", (255, 96, 16), 2600, 0, 0, 0, 0, tcond=1.2, hcap=1000, friction=0.4),
 row("Obsidian", "SiO2", "Terrain", "solid", (40, 36, 48), 2550, 5.5, 25, 180, 50, youngs=65, brittle=1.0, tcond=1.1, hcap=770, melt=1573, melt_to="Molten Rock", friction=0.5),
 row("Soil", "-", "Terrain", "solid", (110, 82, 54), 1500, 1.0, 1, 4, 1.5, youngs=0.05, brittle=0.2, tcond=0.6, hcap=1100, friction=0.9, compress_to="Compressed Soil"),
 row("Compressed Soil", "-", "Terrain", "solid", (92, 68, 44), 1900, 1.6, 2, 9, 3, youngs=0.1, brittle=0.25, tcond=0.7, hcap=1050, friction=0.95),
 row("Sand", "SiO2", "Terrain", "powder", (219, 196, 138), 1600, 1.0, 0.5, 3, 1, youngs=0.04, brittle=0.15, tcond=0.35, hcap=830, melt=1923, melt_to="Molten Glass", friction=0.85),
 row("Gravel", "-", "Terrain", "powder", (148, 142, 134), 1700, 2.0, 1, 8, 3, youngs=0.08, brittle=0.3, tcond=0.5, hcap=850, friction=0.95),
 row("Clay", "-", "Terrain", "solid", (158, 110, 84), 1750, 1.2, 1.5, 6, 2, youngs=0.06, brittle=0.3, tcond=0.7, hcap=1000, friction=0.8, compress_to="Compressed Soil"),
 row("Limestone", "CaCO3", "Terrain", "solid", (196, 190, 172), 2500, 3.5, 8, 90, 25, youngs=35, brittle=0.85, tcond=1.0, hcap=880, friction=0.75),
 row("Wood", "-", "Organic", "solid", (150, 108, 62), 600, 2.5, 90, 45, 12, youngs=11, brittle=0.35, tcond=0.15, hcap=1700, friction=0.7, flamm=0.7, ignition=573, burn_to="Char"),
 row("Char", "C", "Organic", "solid", (44, 40, 38), 380, 1.5, 8, 20, 6, youngs=2, brittle=0.7, tcond=0.1, hcap=1000, flamm=0.45, ignition=650, burn_to="Ash"),
 row("Ash", "-", "Organic", "powder", (168, 164, 158), 700, 0.5, 0.2, 1, 0.4, youngs=0.02, brittle=0.2, tcond=0.15, hcap=800, friction=0.7),
 row("Paper", "-", "Organic", "solid", (232, 228, 214), 800, 0.8, 25, 8, 6, youngs=3, brittle=0.4, tcond=0.08, hcap=1400, flamm=0.95, ignition=506, burn_to="Ash"),
 row("Glass", "SiO2", "Engineering", "solid", (178, 224, 232), 2500, 5.5, 12, 900, 30, youngs=70, brittle=1.0, tcond=1.0, hcap=840, melt=1673, melt_to="Molten Glass", friction=0.35),
 row("Molten Glass", "SiO2(l)", "Molten", "liquid", (255, 180, 90), 2400, 0, 0, 0, 0, tcond=1.2, hcap=1000, friction=0.3),
 row("Concrete", "-", "Engineering", "solid", (168, 166, 160), 2400, 5.0, 4, 40, 10, youngs=30, brittle=0.9, tcond=1.1, hcap=880, friction=0.85, corr=0.1),
 row("Brick", "-", "Engineering", "solid", (166, 84, 62), 2000, 4.5, 3, 35, 9, youngs=18, brittle=0.92, tcond=0.7, hcap=840, friction=0.85),
 row("Ceramic", "Al2O3", "Engineering", "solid", (214, 208, 198), 3900, 8.5, 300, 3000, 220, youngs=380, brittle=0.98, tcond=30, hcap=880, melt=2345, friction=0.5),
 row("Steel", "Fe-C", "Alloy", "solid", (176, 180, 186), 7850, 5.5, 800, 900, 480, youngs=200, brittle=0.25, tcond=50, hcap=490, melt=1673, elec=0.12, friction=0.5, corr=0.35),
 row("Stainless Steel", "Fe-Cr-Ni", "Alloy", "solid", (196, 200, 204), 7900, 5.5, 700, 800, 420, youngs=195, brittle=0.28, tcond=16, hcap=500, melt=1673, elec=0.10, friction=0.45, corr=0.05),
 row("Cast Iron", "Fe-C", "Alloy", "solid", (120, 122, 126), 7200, 5.0, 250, 700, 200, youngs=170, brittle=0.75, tcond=55, hcap=460, melt=1473, elec=0.10, friction=0.55, corr=0.5),
 row("Brass", "Cu-Zn", "Alloy", "solid", (200, 164, 84), 8500, 3.5, 350, 400, 210, youngs=100, brittle=0.3, tcond=120, hcap=380, melt=1190, elec=0.28, friction=0.4),
 row("Bronze", "Cu-Sn", "Alloy", "solid", (186, 138, 82), 8800, 4.0, 380, 420, 230, youngs=110, brittle=0.35, tcond=60, hcap=380, melt=1220, elec=0.15, friction=0.4),
 row("Carbon Fiber", "C composite", "Composite", "solid", (52, 54, 60), 1600, 7.0, 1200, 700, 300, youngs=150, brittle=0.55, tcond=8, hcap=800, friction=0.5, flamm=0.15, ignition=750),
 row("Plastic", "HDPE", "Polymer", "solid", (226, 224, 218), 950, 2.0, 30, 25, 15, youngs=1.0, brittle=0.3, tcond=0.45, hcap=1900, melt=410, friction=0.4, flamm=0.6, ignition=620, burn_to="Ash"),
 row("Rubber", "-", "Polymer", "solid", (56, 54, 56), 1100, 1.5, 20, 15, 10, youngs=0.05, brittle=0.05, tcond=0.15, hcap=1800, friction=1.2, flamm=0.5, ignition=620, burn_to="Char"),
 row("Foam", "-", "Polymer", "solid", (236, 232, 200), 60, 0.3, 0.5, 0.8, 0.4, youngs=0.01, brittle=0.2, tcond=0.04, hcap=1300, friction=0.6, flamm=0.9, ignition=560, burn_to="Ash"),
 row("Diamond", "C", "Mineral", "solid", (206, 236, 242), 3510, 10, 1200, 5000, 900, youngs=1050, brittle=0.85, tcond=2000, hcap=509, friction=0.25),
 row("Ice", "H2O", "Water", "solid", (196, 228, 244), 917, 2.0, 3, 12, 3, youngs=9, brittle=0.9, tcond=2.2, hcap=2090, melt=273, melt_to="Water", friction=0.1),
 row("Snow", "H2O", "Water", "powder", (240, 246, 250), 300, 0.3, 0.2, 0.6, 0.2, youngs=0.01, brittle=0.3, tcond=0.25, hcap=2090, melt=273, melt_to="Water", friction=0.4),
 row("Water", "H2O", "Water", "liquid", (52, 110, 200), 1000, 0, 0, 0, 0, tcond=0.6, hcap=4186, boil=373, boil_to="Steam", elec=0.02, friction=0.15),
 row("Steam", "H2O", "Water", "gas", (228, 236, 240), 0.6, 0, 0, 0, 0, tcond=0.03, hcap=2080, friction=0.05),
 row("Carbon Dioxide", "CO2", "Gas", "gas", (206, 214, 218), 1.98, 0, 0, 0, 0, tcond=0.017, hcap=840, friction=0.05),
 row("Methane", "CH4", "Gas", "gas", (206, 226, 206), 0.66, 0, 0, 0, 0, tcond=0.034, hcap=2226, flamm=1.0, ignition=810, friction=0.05),
 row("Fuel", "game fuel", "Fuel", "liquid", (214, 164, 60), 800, 0, 0, 0, 0, tcond=0.15, hcap=2200, boil=450, flamm=0.9, ignition=520, energy=3, friction=0.2),
 row("Acid", "game acid", "Chemical", "liquid", (140, 220, 90), 1100, 0, 0, 0, 0, tcond=0.5, hcap=3000, corr=1.0, friction=0.2),
 row("Quicklime", "CaO", "Chemical", "powder", (228, 224, 214), 1650, 1.5, 1, 6, 2, youngs=0.1, brittle=0.4, tcond=0.8, hcap=750, friction=0.8),
 row("Slaked Lime", "Ca(OH)2", "Chemical", "powder", (232, 230, 222), 1450, 1.2, 1, 5, 2, youngs=0.08, brittle=0.4, tcond=0.7, hcap=1100, friction=0.8),
 row("Wax", "-", "Organic", "solid", (238, 226, 190), 960, 0.6, 2, 3, 1, youngs=0.2, brittle=0.3, tcond=0.25, hcap=2500, melt=340, melt_to="Molten Wax", flamm=0.7, ignition=560, friction=0.35),
 row("Molten Wax", "-", "Organic", "liquid", (244, 214, 150), 800, 0, 0, 0, 0, tcond=0.2, hcap=2800, flamm=0.7, ignition=560, friction=0.2),
 row("Novacite", "fictional", "Fictional energy material", "solid", (120, 240, 190), 1600, 3.0, 60, 80, 40, youngs=20, brittle=0.6, tcond=2, hcap=900, flamm=0.25, ignition=900, energy=25),
]
lines.extend(X)

with open(OUT, "w") as f:
    f.write("\n".join(lines) + "\n")
print("wrote", OUT, "materials:", len(lines) - 4)

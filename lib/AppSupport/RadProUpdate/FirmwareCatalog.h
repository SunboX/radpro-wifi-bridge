// SPDX-FileCopyrightText: 2026 André Fiedler
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "UpdatePolicy.h"
// Rad Pro 3.1.1 images from https://github.com/Gissio/radpro-installer
// Source commit: b76d6371ea48bad34e54a2bef237d34116b5607b
// SHA-256 pins downloaded bytes; these are not upstream digital signatures.
namespace RadProUpdate
{
/** Every flashable image: one per supported model environment and locale. */
static constexpr FirmwareImage images[] = {
    {"bosean-fs600", "bg", 45056, "c3198ef7dd8ce8ff388d91b6ed5ad001b58340baa0de665d4c366e079bee2c11"},
    {"bosean-fs600", "cs", 43008, "6cde1976e68bbcba535c50d4146904d27bafe2d6039b70cc1d9af947f51ef8ef"},
    {"bosean-fs600", "da", 43008, "55478c5da42232733d5eb05521a57dd22b2aa84a559c189e67092fc1403f04f8"},
    {"bosean-fs600", "de", 43008, "5afe9c1c5fd30d63af9a9741c0ae9aca4ecc94f9ae12ef366d3483bcaa660245"},
    {"bosean-fs600", "el", 45056, "36f835f7e919b0000c48b1e995827ceca997973bd1e323eabd16b8426af45e9c"},
    {"bosean-fs600", "en", 43008, "d640aa7d2f354b990f8beee5eeb79ae8d903774c0dc9a833db8229d1e83bab3c"},
    {"bosean-fs600", "es", 43008, "a1dd7c6f69c549dc0a41a31223ef815bd9c16dde3c5342c0ce8747d86302f144"},
    {"bosean-fs600", "fi", 43008, "101fd3cc9b2532617528041257a2e5af9e4d6aea77ef87e671d9b70ff05adae2"},
    {"bosean-fs600", "fr", 43008, "f9f052bc0ba5f05f68b94151fb82fdeeb10fc69aa53b388474f950ca370b30c2"},
    {"bosean-fs600", "hr", 43008, "3344a4528a434b2eed43249b458e795fef45375c8363e282e83aedbb9ade38a9"},
    {"bosean-fs600", "hu", 43008, "fda4e217ff84a8581b62f214f16739bda1d7c2050d68fbc7f09b69083c3587f3"},
    {"bosean-fs600", "id", 43008, "8192c47f0c244e74880906f8cbdc4618158e062d23e59f25699d0f6f418e9c26"},
    {"bosean-fs600", "it", 43008, "e4ae6c427608f5040167d54e6059d7b04c920f6e9f1c14198e857ac02270f122"},
    {"bosean-fs600", "ja", 51200, "514931844bca37d1452a6fd5b7aeb9c4025286a7d519b9b884495f170b016cbd"},
    {"bosean-fs600", "ko", 51200, "1cea634bc5f06847a3907c7a43cecb71207dd59f2d8287b8a001d552dc5da067"},
    {"bosean-fs600", "lt", 43008, "b32a621b20ab38fede896f4e9d288693e47025e257df3b494976ee69e5ca7afe"},
    {"bosean-fs600", "lv", 43008, "87d961bae1673a0adeb68d098c311c601f95826051f85d626e30d1f16c0f4f12"},
    {"bosean-fs600", "nl", 43008, "6eb9949348e4977891f651f47a34a18d03b641e8ad34f8dff214a4f0370d25a7"},
    {"bosean-fs600", "no", 43008, "136739d265e9836a3b9c271d42a2e7a699c97409b9f1e52a62e597602e952975"},
    {"bosean-fs600", "pl", 43008, "bfe0cfafc6a89990eff91af215a96f328a963dabdd15bdc79f7738ee3023397a"},
    {"bosean-fs600", "pt", 43008, "e66f3ae45b994b6c5634f2a2c8ad36b8b33867757958aef55fb479bbfd152e28"},
    {"bosean-fs600", "ro", 43008, "5af9166c391400dd809542588b414a866d64ef90a14b159158e8ddce716f473f"},
    {"bosean-fs600", "ru", 45056, "129178832fe6f7a5e855a1d27649e4aae5c5e8af0231a3b7d223ebf5ada511f4"},
    {"bosean-fs600", "sk", 43008, "8c75b4e2564eba45fa2a9d3c4b03a3529e1b30895e4f3e1893c2b6bec062007f"},
    {"bosean-fs600", "sl", 43008, "38906024af55ceeaf82df1509132f20fa756c25be9d7abfa932cbe741b412b4e"},
    {"bosean-fs600", "sv", 43008, "29a83cdf89240cb0272e59499a18bd3475159e71022a7cda3cc17df1be1854f7"},
    {"bosean-fs600", "tr", 43008, "a3d63e88a81d5b185bc6e693e0e139493d77a6a98138bc3aef9a6bc38d006492"},
    {"bosean-fs600", "uk", 45056, "8ed026f55df0d4192c0cfc0de8fa5ce9063b7e8117bd77c3edf154d16937c04a"},
    {"bosean-fs600", "vi", 45056, "c9166859f6c8181c1e0ed94830c03963bd0c8d8c33136c8c8c1e745ffeed61d3"},
    {"bosean-fs600", "zh_CN", 51200, "5513bd88986c63f6060394651883aa6d5045d511fc0e405316d345be47485648"},
    {"bosean-fs1000", "bg", 45056, "7f36212d7a351c581cf8f48f272a44f7142f482fd1ba972a04ee2cb24256b37f"},
    {"bosean-fs1000", "cs", 43008, "ab712f1fe45d1989218aaaa74785780a5f48d25d968fddd3ed4208906a92b605"},
    {"bosean-fs1000", "da", 43008, "2451fd22a5c4708b6571d79eb0b07f70ba954b0d33e6d86f2a67fcdcd935b782"},
    {"bosean-fs1000", "de", 43008, "fc03c51af04f723a5b6a15b887a910db27697b6b183fda1151c6959b3efa943d"},
    {"bosean-fs1000", "el", 45056, "eef6a68d101e7e51763fe0f667ca01e25f6c3ac56ea23fcc29b8d43175ee1cbf"},
    {"bosean-fs1000", "en", 43008, "229f8385e20a7aaf18188dee79e174d664d8b8a12fdcacda601c6fa863b221aa"},
    {"bosean-fs1000", "es", 43008, "541bc3656f1fb61cfa17a00c0b2ed09b8805d5ba1c774030e3e4a8f415101ce4"},
    {"bosean-fs1000", "fi", 43008, "1cab0bc2dc81559a6bb78be017c731e2b794b1437fba0ee92cc56887450a5720"},
    {"bosean-fs1000", "fr", 43008, "163b3b53e79f99e4c2f1f41db97ba198286e16455a9af0dcc1785806615f1e92"},
    {"bosean-fs1000", "hr", 43008, "61d6e8d7e5144fd88617762cba1d8de72e9943b79ed4cec81dce8e01275aabc9"},
    {"bosean-fs1000", "hu", 43008, "fd0f0b1c34c416d8baa4d8379d46f59f9262e9c4001fc5dcc3ff3204ae47b768"},
    {"bosean-fs1000", "id", 43008, "fc28b8c16604d972c6fe7a257bf7ba5b59874b9846f7b053fb60f6ae33014c0c"},
    {"bosean-fs1000", "it", 43008, "040dbbd9775e9315394f0ca1c7baedc6fded71c5a5d30595b8e9cffbba6a088a"},
    {"bosean-fs1000", "ja", 51200, "7838c81230d617e02dba33f098d76a5ec18d9a78b410262461ed3666642c0086"},
    {"bosean-fs1000", "ko", 51200, "914f6f12e94f0ac44f402a1641ce7ed8384e87310ee8ad88fdc0d4b41bbe9ebd"},
    {"bosean-fs1000", "lt", 43008, "2c78f5981788f80bb04ffc97da4c7fbc540b36f2e63ef2a711debefb5255cc52"},
    {"bosean-fs1000", "lv", 43008, "603a0863d9e8a2cf8726403a4ceb690f605edf2ab6e9a1874d59e35a09927a85"},
    {"bosean-fs1000", "nl", 43008, "2d5cbda91da59259a15ce6fe867e673d4d6cebe17c675021243e4d856981d5a6"},
    {"bosean-fs1000", "no", 43008, "81749f1a70ac15777a18c0b19cccfb0841dd32c166f04fc60808587a3f38daca"},
    {"bosean-fs1000", "pl", 43008, "bdbfae253025b49fddefc9ab967291aedfff656d6ff250883c70548ff2a13815"},
    {"bosean-fs1000", "pt", 43008, "d07f23a6669b906eb506058b9b5daec26155c68bbf146adbf7c528adcd2b58e7"},
    {"bosean-fs1000", "ro", 43008, "d101d14582530a879699a95caf3abeb57eb0ea7efcb53fa4e13dab2f11cccc3e"},
    {"bosean-fs1000", "ru", 45056, "ba16e514428a002cc61bba56de23f805aa4c5639973e7472fe653ad751c1434b"},
    {"bosean-fs1000", "sk", 43008, "9c565d36e6c8386eae6ccb09b1ab8eb5b193e774895701f80bcb5701897b10ab"},
    {"bosean-fs1000", "sl", 43008, "e75d582d529c714ae249b795cee36dc36294442353fd4d2978c49728fedf0b72"},
    {"bosean-fs1000", "sv", 43008, "f2b6f7f281e06f05896c7620968ac7de10f0439941e1d2ccdd3bb8399f6babfd"},
    {"bosean-fs1000", "tr", 43008, "1fabef0138d5fe0c6643324501faf840d51b907d0d79e90986d64e0178f9108e"},
    {"bosean-fs1000", "uk", 45056, "1e7a88c94e28c0ec63fcd47444a2f23460ea33dde4422907c5f9461019be52c1"},
    {"bosean-fs1000", "vi", 45056, "34c59ee107f26cea4a3d8ef1eb683632a0a8dcb6675595405ad3c53677c25dce"},
    {"bosean-fs1000", "zh_CN", 51200, "c2007ad642d34fc7d93362a405a707924774edab4a0936b6ffb0f4bdfb1dc7f2"},
    {"bosean-fs5000", "bg", 57344, "f9edabb071e65cece81fb1e9d27774f140ea6f16e3267bfa0c6823656cd165ef"},
    {"bosean-fs5000", "cs", 53248, "f33cae19483003b444a449564ca9b5209a62f16351dacdfbabcd572624dfff53"},
    {"bosean-fs5000", "da", 53248, "24271d93f42af35ffaecc983d603db71b859fda1926ecce9e3da392be7a9e886"},
    {"bosean-fs5000", "de", 53248, "db71b1fa43da225dfce8fbc0983f6e05b80be45c3ffa0a0d5b7843d5d974c622"},
    {"bosean-fs5000", "el", 57344, "443f51163001ab17aa9d6fd0c64c2adf114a8bad69c1fe65a00ba22fdeec5f0b"},
    {"bosean-fs5000", "en", 53248, "c224147c21194c2137a7bc3b5a8aad7b9ad9b29524151cb7656be1f64228ff60"},
    {"bosean-fs5000", "es", 53248, "aa9d7c29220aa8f313961c7eb7cf37df17d4247e2b48aa34ba9fee472a6b1ac3"},
    {"bosean-fs5000", "fi", 53248, "344b083ff21020f8022838b56eb3aba89ef11a255aa928f027b0a68874c75adb"},
    {"bosean-fs5000", "fr", 53248, "f83340f3e2e10fa65bb7249bffbe0483cc6921b3813344ad7fd7d45fdbe208b5"},
    {"bosean-fs5000", "hr", 53248, "eb02a33841335c604bfd91e907c7d9d746b40d7ff15872bee30a89a4c89f57ad"},
    {"bosean-fs5000", "hu", 53248, "5b003b44885756857bbf9462210326c6d34930314737aebe2da2ce6350f9f407"},
    {"bosean-fs5000", "id", 53248, "4ed6b6888bd6707689cc18e9f111ff022834589f602616a375d6cdb7629735c2"},
    {"bosean-fs5000", "it", 53248, "7d006f05f42aca2ef80e12338d471eaba99abdc0489a3677a442c3ff340336b5"},
    {"bosean-fs5000", "ja", 81920, "e4c7be998c3ac3f11c612323ca1f3f71d33836d4a839e2fbcac435b9f0a7c2eb"},
    {"bosean-fs5000", "ko", 81920, "7be6e9a3c026da3b7e5818c448167084b4bf71a0b8050383c60c6192036fa2d6"},
    {"bosean-fs5000", "lt", 53248, "60d2d128c067e0a94ce54d3dacafbfe6102e18528dc6a689ca1e4e2bce879958"},
    {"bosean-fs5000", "lv", 53248, "cebd88269f4f5057214032f1141e7256550729ad6753ad6b26b908a96dac724f"},
    {"bosean-fs5000", "nl", 53248, "46214a7491b04a2dac5f6e7c0924e4ed5868818c7275e00431679f71db11d22e"},
    {"bosean-fs5000", "no", 53248, "74953d7674622b53eeb0cd9a995fa05d503b8de49770e388f03eac9510e660c1"},
    {"bosean-fs5000", "pl", 53248, "af0f3a56cb578e4d39805af5394543e48631bf134c12e6f5564ab4e7bf78b23d"},
    {"bosean-fs5000", "pt", 53248, "0bdb2d2035bcf2e366797910c8001f7942f258dc170d01b5dd6607df19388b9b"},
    {"bosean-fs5000", "ro", 53248, "9980c1bbc6575e3a92910b1733746e499b8e6637b38c1f2620d72a127c590ec1"},
    {"bosean-fs5000", "ru", 57344, "8b29e05076f84a5982248dcb45882c969caa85935ae92548173332ffe96e417d"},
    {"bosean-fs5000", "sk", 53248, "c5e58cf1920a5232373dfe4ef59d24a2475a3dbb853a7771362ead63223f692b"},
    {"bosean-fs5000", "sl", 53248, "b34fe80ad204b874f3fd8f15c2cf3b955b595ed8de692ef23d3bb7caa37ff27c"},
    {"bosean-fs5000", "sv", 53248, "06df88ccc879182f31349df4bfe71db3573ac2fc88ff9e03cc30fe045707e628"},
    {"bosean-fs5000", "tr", 53248, "ecbc3ef83f5817bd093a0b0b10dab45578ff5d225b921121e95c7506714bb09b"},
    {"bosean-fs5000", "uk", 57344, "911be75688abeef1c312340cb6b496a8effcc752b5f75edba6c6ca49571dc430"},
    {"bosean-fs5000", "vi", 57344, "08d428a264e016ced946ab425e7dfa685d1ff9b4248446450f9c1852b6e1e28c"},
    {"bosean-fs5000", "zh_CN", 81920, "a0b098bb2c12d5bbcc8442ca6ed805d5e2c12e31e84361edd12a96ab06d7ffc5"},
    {"gq-gmc800", "bg", 57344, "0e2f3575b6422614b11f04a5dd97f487222b2c8c82dcd388cadaa16c3bc02986"},
    {"gq-gmc800", "cs", 53248, "d7f6be3dc14e09048bc85daefabcd67f5e92f78d7e8f2b4dec57f8b618857d09"},
    {"gq-gmc800", "da", 53248, "805bc1fbdb32593095d847f256c40abc220bc6efe872239a8b9e532733cd080a"},
    {"gq-gmc800", "de", 53248, "91fbcfb5f6efd1c46a2e7a3a914e4d6beec392f5d7f57a38f0ac43878bfb6914"},
    {"gq-gmc800", "el", 57344, "fa0c664e052b4955dba7a52d2476915c79d160c77507daf300ba989c90ba48f4"},
    {"gq-gmc800", "en", 53248, "7639b7d967001052a6440d8ea50d232ef3abb6d1d136a8ca4eecca096dad12df"},
    {"gq-gmc800", "es", 53248, "6fb4626694f338fa30a6998ccbc460c845657e36eebd97343e8f0431ee11384e"},
    {"gq-gmc800", "fi", 53248, "eba0dd277bf7fa5cb76681d92054bb0067e5b42f5b9716a7a41d55ae60430fc8"},
    {"gq-gmc800", "fr", 53248, "9a5bca70a326a4890e9d803570640e88eae5d460589ec7d2d2180b10fbd14d81"},
    {"gq-gmc800", "hr", 53248, "db518e26c4ebd5acc27158b5e7432c12022c82375a5aa47867186d2ca7691617"},
    {"gq-gmc800", "hu", 53248, "cca5be8374e3a8af97b0e7e07f68f24aed3ae4f24608587618cb70d5fca53de5"},
    {"gq-gmc800", "id", 53248, "7ec421a44fa98a5d131c0fe5cc0eec59ff411fe7b163b68c3064723e3ce38329"},
    {"gq-gmc800", "it", 53248, "e5e2fbc37979393b468dca9d5efb402bb51a915e26f84a735170c00db0bde651"},
    {"gq-gmc800", "ja", 81920, "46aa758598a48e32d8279fa307d86c3342ca9b880336f83f2d381d205a161bcf"},
    {"gq-gmc800", "ko", 81920, "86ab10b790a8cf796a575636a5c42c61fe2fa7a2cc0ef2aab2e30b16a30037a6"},
    {"gq-gmc800", "lt", 53248, "95886313ed510984870aa4a968b158236a57ccdba654cfa653a0e5f725ba609a"},
    {"gq-gmc800", "lv", 53248, "4c8f82f177064d9c1a5aaa2f313a367521c5b1f8f33b9e9d324fdb03fee06832"},
    {"gq-gmc800", "nl", 53248, "6806271dbaa7c712ba29469c81c589fda393a9d7b384881ea08a70a7b8876b6d"},
    {"gq-gmc800", "no", 53248, "590cebffdf8442293fc03bfc27b2dc67a3ac23736611dc626f6d7d363c321e69"},
    {"gq-gmc800", "pl", 53248, "2656cd1806d9dddb2992c79bf14cc3e2986ad5301d6532ac52921cca7d77fb50"},
    {"gq-gmc800", "pt", 53248, "198ce1d01c0c833fae67b8f1c83694ffc1a7ebf969a45da1aedd28de88037417"},
    {"gq-gmc800", "ro", 53248, "eff8c3c5c8051d9aa630eecd5f7950c2e02eb423d1778f9a28b7890ade41a011"},
    {"gq-gmc800", "ru", 57344, "31b52db57f68f1821bb7032b7be9b322bf030cac9f32af48c361709305e65d53"},
    {"gq-gmc800", "sk", 53248, "0ee48517605c59aeaec7b213d3a050583edddf5905c3491d0786857a1c9f37ce"},
    {"gq-gmc800", "sl", 53248, "2bf19975ca424c3fadaa6fbbb77eb4d4dde5d1122f5bccbf67c284806bb03b0c"},
    {"gq-gmc800", "sv", 53248, "537ccaa59e9ca75c114bc3a3439e6165854ac30349860f137e4b07c9097e4469"},
    {"gq-gmc800", "tr", 53248, "52604e574fa82f49e07109427f1cf37e2cb496e08dc86f93b67dff4f99b1ea6d"},
    {"gq-gmc800", "uk", 57344, "cc8e5d9b60c7a232dc2b44e9e43b142fe3255edf71e46ba4e3a83b1faf342b8f"},
    {"gq-gmc800", "vi", 57344, "de28cee067aa2e20e15e31ce8b0acb90dfd568dc25836206f6ff74057ebbdd33"},
    {"gq-gmc800", "zh_CN", 81920, "b8a0be0caea001b9180810f4c6b81778a21dfae23e02170ab96997ca67fac373"},
};
/**
 * @param model  Supported detector model.
 * @param locale Firmware language code; must not be null.
 * @return Pinned image for @p model and @p locale, or null if none exists.
 */
inline const FirmwareImage *findImage(const Model &model, const char *locale)
{
    for (const auto &image : images)
    {
        if (std::strcmp(image.environment, model.environment) == 0 && std::strcmp(image.locale, locale) == 0)
        {
            return &image;
        }
    }
    return nullptr;
}
}

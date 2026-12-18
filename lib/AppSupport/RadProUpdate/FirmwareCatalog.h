// SPDX-FileCopyrightText: 2026 André Fiedler
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "UpdatePolicy.h"
// Images from https://github.com/Gissio/radpro-installer at kSourceCommit.
// Regenerate the marked block with `python3 tools/update_radpro_catalog.py --commit <sha>`.
// SHA-256 pins downloaded bytes; these are not upstream digital signatures.
namespace RadProUpdate
{
// BEGIN GENERATED CATALOG (tools/update_radpro_catalog.py; do not edit by hand)
/** Rad Pro release of every image in this catalog. */
static constexpr const char *kVersion = "3.2";
/** Gissio/radpro-installer commit the images were downloaded from and are served from. */
static constexpr const char *kSourceCommit = "8a8c3bb0a6aa56a0d3e21b068825408f2ff0fef6";
/** Every flashable image: one per supported model environment and locale. */
static constexpr FirmwareImage images[] = {
    {"bosean-fs600", "bg", 45056, "18f2821304ba4bf4fa8709100d6f148aaea679360f54d69305aa61a3dd5da114"},
    {"bosean-fs600", "cs", 43008, "a148ec7e4362268397177f0d13705bc7ac9c07e45e0fcd2a18f23ec3f3eb1688"},
    {"bosean-fs600", "da", 43008, "08bbf6ad50706e35486824b543707298a9490114445c4f4a895359114135b80f"},
    {"bosean-fs600", "de", 43008, "51a9226768eb57f31b78169ca159f81d59aa8be1c9abd60b1f6a854ac96056d0"},
    {"bosean-fs600", "el", 45056, "256e1f3bf4a3436f18f8c63b4a0038ada1f38b05c0a9179d3330639efa22b141"},
    {"bosean-fs600", "en", 43008, "ecbd1cf87a9da4aba180eb56e0e8b4bde2ca9203dbc7ae1b09594c4cc591b70f"},
    {"bosean-fs600", "es", 43008, "a96b4ef350b1654474156ab09fdae6c6d268aa57d95d70a533a6b5f2cd38ad76"},
    {"bosean-fs600", "et", 43008, "df3dbf503e3243336672aa99e378d27613104d964444c307d0ec63c6d1703544"},
    {"bosean-fs600", "fi", 43008, "71b9d2693ed9fee51aaba6716e2df3461466469e3a0ca28bda4509365afca5f0"},
    {"bosean-fs600", "fr", 43008, "d3f0a5096a69275e6297b027f1aa70e44e7206f277251c4fd5358c6fac3f2f6b"},
    {"bosean-fs600", "hr", 43008, "65c4d434199622be980db4e0471ba7b953ed167801b39a042ac4644b4522e21d"},
    {"bosean-fs600", "hu", 43008, "6ba0641bddb2ab5eb59a917e7f055fb2381de9eca9ab91aa02a7b64ac9835073"},
    {"bosean-fs600", "id", 43008, "d34b1b46935fe01f0ccbe1207026096bdc559717389ef1aa3a4cbc6639dcf8f3"},
    {"bosean-fs600", "it", 43008, "6b73a1fb287b098e9e18e742f7df0eb8be11ee1a29bfe2ef6701be1181a7d809"},
    {"bosean-fs600", "ja", 51200, "2e4e1271ed5f9a68df519778186b9e49dc18dde282907a02eec4468992f2d110"},
    {"bosean-fs600", "ko", 51200, "2b249a91de3400991ba5e72edc6c359d935f2cfa792d4c10357706fd1af9cef3"},
    {"bosean-fs600", "lt", 43008, "813027429821ca318bea17c12f300ea1f65d0c0c5c080cc9b53c97761f22458f"},
    {"bosean-fs600", "lv", 43008, "ba9033c842701f322d94c4cce10b57f9fc1247ba446dee08f90f5d932fccb6e5"},
    {"bosean-fs600", "nl", 43008, "36f2672cb5c96aa1ff87a788afe340e36ebd49c3f9e04c0cb038a641a20764fa"},
    {"bosean-fs600", "no", 43008, "59d2c0cab90e89f4bbfd06802727d659556847550dd28a724d304f92236a42db"},
    {"bosean-fs600", "pl", 43008, "b809f8d6a22a7e1251124b6c05e36ac6829e5b4e9a95936fd7ef59083baca4d0"},
    {"bosean-fs600", "pt", 43008, "480de58b7db98cdfe2bb16ac19c86f1276f77525a4873503ea4459ba5476e0fb"},
    {"bosean-fs600", "ro", 43008, "eb8ba04f84156dfcdabdacc489889eb02251c07feac9e1701c3dd34096ddcdd0"},
    {"bosean-fs600", "ru", 45056, "5cf6871eb27544edaacf9b19ead1b3deea0ea8ffb3485213c1cd3b1b343e938d"},
    {"bosean-fs600", "sk", 43008, "2369e94410f53174e1b2d1d5a5b649145d835dd11a81842b934dd2e7953117cd"},
    {"bosean-fs600", "sl", 43008, "ad75788469b1736ec370091bf52eaa75703d8dae07bcf197bec64f19762bbfdd"},
    {"bosean-fs600", "sv", 43008, "b791105eb8b094088aeca8830d8868364e6bb2eb2b473463d339d5aa6abe8d68"},
    {"bosean-fs600", "tr", 43008, "6e42e3e098a9fa01e92a9688a4f2651a83c39fdf59b29c9f2df5c8c15d741a5a"},
    {"bosean-fs600", "uk", 45056, "687c4a58127e206268bbcfa4406c341ddd79f1fece36f054b783575ffa025c1e"},
    {"bosean-fs600", "vi", 45056, "acb49c61e80cdc0bf4cd0c1c0798b3cd7c4fd864f7011465905ec919fe3fd435"},
    {"bosean-fs600", "zh_CN", 51200, "5c7a39d75709a8e1e4a82657788ccc52d43a18f702967a29df3d3adf7a041362"},
    {"bosean-fs1000", "bg", 45056, "ea339bcccc1332e32438eed2f19562a1066de98fb89f535abf0ef51399d1d9b4"},
    {"bosean-fs1000", "cs", 43008, "749a05d3eac88b97d674a4eec25417b9d6899a9751064e3200ae7c886019c8c2"},
    {"bosean-fs1000", "da", 43008, "09cc87b193d151ea8399c5f5d540d594b0764982be7279147ed8c0dcbba30ff2"},
    {"bosean-fs1000", "de", 43008, "67a0ec679abd84b13fa8d19711361f4a969472b57db6cc931903eb291ea5cca5"},
    {"bosean-fs1000", "el", 45056, "0dad14f8964008b1f3e5f3aef36e4c3bd11096ba49c17c75363c762d3c81063d"},
    {"bosean-fs1000", "en", 43008, "2785cdc56f98fb00b4684bfae031d6685b72f531d82dffc1fa369fa9c6d89ac5"},
    {"bosean-fs1000", "es", 43008, "1c56ec4ab5e1cea2ef2d0e162ea91519d5fa2b4a0c5d61d552e9b001beecd35b"},
    {"bosean-fs1000", "et", 43008, "c296ab8dc5c487c57b6f1e773a77033e4dce6a1228d8a93f9c62f36dc047d0c1"},
    {"bosean-fs1000", "fi", 43008, "955ed5a654cdf3c56137cf1b67805ab57336bea749fd15733606430f2a7b1834"},
    {"bosean-fs1000", "fr", 43008, "4d28223624d765f6c6eefb396d3a56af707fdaa350de52549512a4570603c848"},
    {"bosean-fs1000", "hr", 43008, "1aa7281fe7fa72ce727692ba3d438e38a8a11584c9b17a1965d41594d49e61fc"},
    {"bosean-fs1000", "hu", 43008, "a4e94fc8ca592b273d6d1ea71592d13c0ac3cfa5c691ba84afdc39fe34a21ef5"},
    {"bosean-fs1000", "id", 43008, "ecfd81ceb32205ab4d37dbd9a9c86812b1b01ae871e8eb1ddc9e369ce5a6bd5a"},
    {"bosean-fs1000", "it", 43008, "41793dd3e2a09e7f45c63fdc7e1cde1d78d95834d09d4e7a018f88a38edadc42"},
    {"bosean-fs1000", "ja", 51200, "00fd35befd3e960e9ac2da76aac816878197c89204d460c0b94e4fa65dbcc919"},
    {"bosean-fs1000", "ko", 51200, "d56dba803191c184bf1d72a79201e7ecb6a32aca42be0322f065c90eaedcbf62"},
    {"bosean-fs1000", "lt", 43008, "aeb37eb83308cef370408afbba906a08aa34d27a7a684674ec614e8cd912aa6a"},
    {"bosean-fs1000", "lv", 43008, "543ad05487ac95510d93e0947a77eda377534e9f2814e66eb9c63c304d762148"},
    {"bosean-fs1000", "nl", 43008, "296b1a77738730685299291e573a5ae0d3c338022c0e3cd0aa391dd06ac486a9"},
    {"bosean-fs1000", "no", 43008, "d3f773177a434585318103a58304fb32469d6a2bcc71a7d92e30ff498fa56b98"},
    {"bosean-fs1000", "pl", 43008, "ba650418cbc69d230dfd8f110fd295f6508ad8465baf5447ae65e742d31307c1"},
    {"bosean-fs1000", "pt", 43008, "d6d84954c02ca555f3cf0c3477526a088d468a8a0118a6233092ce909ec63767"},
    {"bosean-fs1000", "ro", 43008, "1e9930df6ddd0e7a28b5ae90662de0076146d057e9fb864aa85a03c6e5f9b808"},
    {"bosean-fs1000", "ru", 45056, "8f2e723b07541708fdf1a606415b8931bb939aa0bac2a2b2b311451e3ba31a04"},
    {"bosean-fs1000", "sk", 43008, "31b35c580828146276119f19e3e4625a7607ff2153c48486e5e534c7f4acd0f4"},
    {"bosean-fs1000", "sl", 43008, "9ef629dae75fc0b953834525aadb21f1075de4ef51e8dfd89ce88066da3e0a7e"},
    {"bosean-fs1000", "sv", 43008, "bb3384032065d0bd236b95865c466205ba3acf3b4bb65a23b1987d13d1d24d5a"},
    {"bosean-fs1000", "tr", 43008, "922d20d483e58b997a941d55d86beaa87d59696bd0018214544beebceed4fc67"},
    {"bosean-fs1000", "uk", 45056, "5d229f245ac2d53a274b3f9a520e4afe83b80579cddae93b23ae23f382aa983c"},
    {"bosean-fs1000", "vi", 45056, "a2629adba09e576f725a69d8e6500f535e5710753245584bebb0a2e3933aee65"},
    {"bosean-fs1000", "zh_CN", 51200, "9787bb0f38869c6905d7575c8694d976e0104971444254414bbffb484174d413"},
    {"bosean-fs5000", "bg", 57344, "92e24bd715550ab14ae0d1dd232bfcf9db822b876c4c389fc2b19b953b4e0364"},
    {"bosean-fs5000", "cs", 53248, "9523b3933671256d861379fa40de960a17b69144ee3fff62c5e6a0f9d29c3252"},
    {"bosean-fs5000", "da", 53248, "9e0aea06b2897cf8a8906b400c5c781ee5d0df22c13e989da9a200d5bfc5184d"},
    {"bosean-fs5000", "de", 53248, "b07460bad9eca2864c95809a3a73c7e0ae0353a4b894911d5f9ee0b142860d09"},
    {"bosean-fs5000", "el", 57344, "8091685ac4b4ee3667d57c6c23464f4eba4b64488eefb17a014892e7f754168a"},
    {"bosean-fs5000", "en", 53248, "1ce63c970b98131293ad843e1e05301eec6e296ebc9eca9487c9d756bb4c162c"},
    {"bosean-fs5000", "es", 53248, "7657855f4700525390b06d7fd56c7db751bc0f191d010c4ef5912077778a15de"},
    {"bosean-fs5000", "et", 53248, "b18c53afef21fa8a67015c7787cb5a3ea3b26d01d130fb8b9c778ecc2568c1a2"},
    {"bosean-fs5000", "fi", 53248, "8f90bbf992cf96603ba17ed20f3db20f43a8fbd997027e52c3db22a581e5e16d"},
    {"bosean-fs5000", "fr", 53248, "e3ce4106a7d92e4ecdc35a0653878b9446441a11fb90ee3fd225d3a886e1c6cf"},
    {"bosean-fs5000", "hr", 53248, "b52d860bc274f525eababf6dd7c77f6d004e847144628cce804d09f21179bd09"},
    {"bosean-fs5000", "hu", 53248, "9e85819bf87058b61d69dd15d042ac863c0f67d4aa3d763722c37e3837c02dfa"},
    {"bosean-fs5000", "id", 53248, "4d8359affc05f413021ebe34647e6125de095a27e26aec1188b7107fc4929ec3"},
    {"bosean-fs5000", "it", 53248, "25855bd48f3e00ab8d492e9098bbd01c3027687eca0f6d37116fcd597203d61e"},
    {"bosean-fs5000", "ja", 81920, "0d07612036c1b82d346aecb2bb7f8727aebbbe07745dd83f347f89e16cf8ba72"},
    {"bosean-fs5000", "ko", 81920, "5abe94a259c9cfaf3f4403895ae71ef29955a5700c1d55ce077768cf344b75ce"},
    {"bosean-fs5000", "lt", 53248, "8f068318dea3ffd0399aeef14dfd0394c56ec9c7c33bbcae99bdfaa35918a1cd"},
    {"bosean-fs5000", "lv", 53248, "97ca583ac288902327d8056a685db5e6b0a0f486a7516d316012de37ddd1b5ec"},
    {"bosean-fs5000", "nl", 53248, "357b3a0bc4d91b29d927c5bc5210312e50aa1e7be16ce7f5cf7c38c4fc2715ce"},
    {"bosean-fs5000", "no", 53248, "7203e126c60331b430408f82b56b2b453547c0985704b91f813864fd05f1519b"},
    {"bosean-fs5000", "pl", 53248, "a4734b4cf62e7f5aa3e4f23d2da7c2366e04cd0fa74e198c2b1024d7b3ce9d6f"},
    {"bosean-fs5000", "pt", 53248, "a18798820bc3488c10f466ef610ebba99ca71d5af0a705a36a013300446e2873"},
    {"bosean-fs5000", "ro", 53248, "82469682423762110d0f0e0940dc870803f594c018c99a343ede57c8c667bfc8"},
    {"bosean-fs5000", "ru", 57344, "27c3994f83ee4af6eee1ab58dabb708f8a6d79695070f35bb703db7ed8804274"},
    {"bosean-fs5000", "sk", 53248, "9661d892d4425fc3a8bb0959c89642cbc57d776dfc23c8283fc5c3dace0ee5e2"},
    {"bosean-fs5000", "sl", 53248, "96359b3915bcb4349cf98431b1729e95dba3f6e43d9079910631afc5ab6dc03c"},
    {"bosean-fs5000", "sv", 53248, "56fffb275781fa51d570069d19270fa71fb6b739b4869953407d5557042871e3"},
    {"bosean-fs5000", "tr", 53248, "8c2e69f3af8453d0963dc13a53b4adb93e1798881abefd55d0bbb49de510386c"},
    {"bosean-fs5000", "uk", 57344, "5e577f0cf10d0bff6d139020f0096b26c724b0136ddd4d4dade9ee999872c172"},
    {"bosean-fs5000", "vi", 57344, "7583594b5c29b0cad3971970fffedcf46d36d0e10145b76a717bc746b0487adf"},
    {"bosean-fs5000", "zh_CN", 81920, "3c3701d6e35b6a7c43327cd112316f4db2db5dfe78ee31143bcb6eef106f9aee"},
    {"gq-gmc800", "bg", 57344, "a40b369393656b21e84a64471ffe5e6731cda6ceac9b4d89061c317efd1f29a2"},
    {"gq-gmc800", "cs", 53248, "2eef00ef6190b55ae4278edae029ea119ed97ec7e709cf40f67fb42ef63707db"},
    {"gq-gmc800", "da", 53248, "9807b8ef1b6d2392a174007a5687abf3a373d6c12c67bc6ce40f5653ffe0c29c"},
    {"gq-gmc800", "de", 53248, "babebedaf3845d5ffbd65a339b856678e8b455b422360c1c65be4d7e7e4cae55"},
    {"gq-gmc800", "el", 57344, "93c46d548feb20d7bef52f870a004f86f7818dde05ddd99cb9fc8b4555f49236"},
    {"gq-gmc800", "en", 53248, "e200b45edb1fc6ad71c08bdff086ac473d75a22477bbde344b9dd9df01b19ae8"},
    {"gq-gmc800", "es", 53248, "d9e55ceeb6ab3eb614eb2a4be559e6e17e6cafc2697948c351969d3512a8f4f0"},
    {"gq-gmc800", "et", 53248, "faffcff2db944c6dff8193481948d4b7a4c6b33e684bf390f3d390f9ac829fcd"},
    {"gq-gmc800", "fi", 53248, "999be97bf580183abad9182b68dfa37170c7cd26ee2287b0849387b6ac833deb"},
    {"gq-gmc800", "fr", 53248, "eb3bfe425c1a7744f32464139c240e3a43e0fa8a6ecec2831b6bca2286288c75"},
    {"gq-gmc800", "hr", 53248, "e92185f4fa2989c5df60be5c7076d234b22b3ef89f4f2f3f2b8ac6298c4f1eac"},
    {"gq-gmc800", "hu", 53248, "714a41d75b135601559689393d62e826d692f7e17f2d9c34a45762be6cad3dfc"},
    {"gq-gmc800", "id", 53248, "f9d1ed1b37ea571dbfb068ea7b03e4ad4e25dd4401c0cedb5d7fb4928988c06c"},
    {"gq-gmc800", "it", 53248, "b11d92c239839558919a9a0597ea04121d50d77c9e97429dedee5888a0d455ea"},
    {"gq-gmc800", "ja", 81920, "f86132aa6b2d8a6d7d24ee6d0207662231c16f6d7e99f81d538d6a7795eac20d"},
    {"gq-gmc800", "ko", 81920, "c718748b08eafecd92502556f6d2226e0d7548dadc01cd2d489d4a7c788b4713"},
    {"gq-gmc800", "lt", 53248, "46564f5daf61ceb0dfae5d4cd30f4302ae2647c21c43b6b14d6b4f7442298693"},
    {"gq-gmc800", "lv", 53248, "8f7d391f96b12f7336a9c79c0f0d6abafe0f99601f50a4f727ff20cc1bbfb40c"},
    {"gq-gmc800", "nl", 53248, "42dffbdcac0af3f032a2926739da1e0c2bc88dead11423671677f81d1cafeea1"},
    {"gq-gmc800", "no", 53248, "7271c33ce50924a34cd15c3b92fbef9c1d95269058af04742a23bb9a4bae798e"},
    {"gq-gmc800", "pl", 53248, "e24aaefc345530167036d408e7d84861d7063347b4ce1c09249b9deb8ef0621a"},
    {"gq-gmc800", "pt", 53248, "b226a33fa0f04af5c8f9f08c9787d2672a6bee5b6fbb0896513e849b4892fe7d"},
    {"gq-gmc800", "ro", 53248, "51c7b2f5f3e5a8f64aa3b9ea5efe340fa7fd9b52e62500ad7fd874bd9ef2faf2"},
    {"gq-gmc800", "ru", 57344, "a47b7194288fd3c0a930de633e7a86559763a8ca3cf059f18ac122b08eeb5c96"},
    {"gq-gmc800", "sk", 53248, "4d55073074d8c0a07e9417b5be71e2f03e47fac795453e9f070d9cb47abbf6f2"},
    {"gq-gmc800", "sl", 53248, "4cdb36d4ef709d1257844bf059d3bb8263222b17097719afe39d99a1c865b427"},
    {"gq-gmc800", "sv", 53248, "417fe09d870eeebadd961342fd1cba7b7542777ff08aaca14bd3ba806d639b24"},
    {"gq-gmc800", "tr", 53248, "c29589f76cc5b0cfc8185e7b421d4ef367883e5391af62db3e13c04cc89524ba"},
    {"gq-gmc800", "uk", 57344, "eace3280562d7dd7a1da7060d747c638f6648c27ec0d8ec4149a7258b46ed585"},
    {"gq-gmc800", "vi", 57344, "2f97931a0ddb8b6900d28b6070ee010bb07cb935a8f49accc61a1fb79e1c5cdd"},
    {"gq-gmc800", "zh_CN", 81920, "fbacf345a9c808f86d6a1b841ed535f82738ca3be8eeb095c6787d713574d3b1"},
};
// END GENERATED CATALOG

/**
 * Raw file base of the upstream installer repository. Followed by kSourceCommit, the
 * URL addresses an immutable tree, so links keep working after upstream publishes the
 * next release (the GitHub Pages installer only hosts the current one). The host sends
 * `Access-Control-Allow-Origin: *`, which lets the portal download images in the browser.
 */
static constexpr const char *kInstallerRawBaseUrl = "https://raw.githubusercontent.com/Gissio/radpro-installer/";

/** Buffer size (bytes, including the terminator) that holds any formatFilename() or formatDownloadUrl() result. */
static constexpr size_t kMaxDownloadUrlSize = 256;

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

/**
 * Formats the upstream file name `radpro-<environment>-<locale>-<kVersion>.bin`.
 *
 * @param image Catalog image.
 * @param out   Destination; must not be null. Always NUL-terminated.
 * @param size  Capacity of @p out in bytes, at least 1; kMaxDownloadUrlSize always suffices.
 * @return False when the name did not fit; @p out then holds a truncated name.
 */
inline bool formatFilename(const FirmwareImage &image, char *out, size_t size)
{
    const int length = std::snprintf(out, size, "radpro-%s-%s-%s.bin", image.environment, image.locale, kVersion);
    return length > 0 && static_cast<size_t>(length) < size;
}

/**
 * Formats the commit-pinned download URL
 * `<kInstallerRawBaseUrl><kSourceCommit>/<environment>/firmware/<file name>`.
 *
 * @param image Catalog image.
 * @param out   Destination; must not be null. Always NUL-terminated.
 * @param size  Capacity of @p out in bytes, at least 1; kMaxDownloadUrlSize always suffices.
 * @return False when the URL did not fit; @p out then holds a truncated URL.
 */
inline bool formatDownloadUrl(const FirmwareImage &image, char *out, size_t size)
{
    char filename[kMaxDownloadUrlSize];
    if (!formatFilename(image, filename, sizeof(filename)))
    {
        return false;
    }
    const int length = std::snprintf(out, size, "%s%s/%s/firmware/%s", kInstallerRawBaseUrl, kSourceCommit, image.environment, filename);
    return length > 0 && static_cast<size_t>(length) < size;
}
}

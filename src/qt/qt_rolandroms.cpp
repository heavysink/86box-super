// Local, read-only Roland ROM discovery.
#include "qt_rolandroms.hpp"

#include <algorithm>
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDirIterator>
#include <QFile>
#include <QMap>
#include <QSet>
#include <QThread>
#include <QVector>
#include <86box/ini.h>
#include <86box/config.h>
#ifdef USE_MUNT
#    include <mt32emu/c_interface/c_interface.h>
#endif

namespace RolandRoms {
// Standard raw images from 88emu's checksum.txt. Shared chips count once
// per model. Model indices follow the append-only table in midi_88emu.c.
enum Sc55Firmware : unsigned {
    V100 = 1, V110 = 2, V120 = 4, V121 = 8, V200 = 16
};

const std::vector<PluginChip> emu88Chips = {
    {    65536, "0e65ff79230b314ceb13688060ff6ae27db8c78e2674db277ecd9c7c9724db21", { { 22, "cm32p_program.bin" } } },
    {   524288, "51eaac7ced70519d7f7c3461872c17614aa6dfdc88e7ab5a31ab488a6a1d449a", { { 22, "cm32p_wave0.bin" }, { 25, "mv30_wave_a.bin" } } },
    {   524288, "6072c44916bfd68eeacb5f7a2ea0e5f7d7e33ee2c4326c563c3bf55af9f03c73", { { 22, "cm32p_wave1.bin" }, { 25, "mv30_wave_b.bin" } } },
    {   524288, "3e5f6cc5ae5a18e69fac7170f30ef11b84280ece454c83b93d63b948fff9ac59", { { 22, "cm32p_wave2.bin" }, { 25, "mv30_wave_c.bin" } } },
    {    16384, "48ecdc2b225cfd2952296767711d80c4dccc597120e26fe1184d4d928b25f6ac", { { 25, "mv30_boot.bin" } } },
    {   524288, "f736827ab8262659321543b3f9c287a9e4c6f4994a6f9fd9f3261f957e7620c1", { { 25, "mv30_wave_d.bin" } } },
    {   524288, "12bed688df76cc7dd1d69b1b9a519fcc5554e92e45360175c1842114c9995b61", { { 25, "mv30_wave_e.bin" } } },
    {   524288, "96b9bc16367cbacbb4c14fcf67bbb5958c328106624976453bf6d6d3da84a4b7", { { 25, "mv30_wave_f.bin" } } },
    {     1024, "e0de133c126cae1a06b265b01b9101d7a86f6c9e19e3ecdc532c4049db05a3d4", { { 25, "mv30_lcd_font.bin" } } },
    {   737280, "25ace3e3254ef3468bd3ed210bd62b443083446b1e325fa4f0e09c09d66e707b", { { 25, "mv30_system.img" } } },
    {   737280, "145bda7ca6af9d90e59433468008f93495e007f313a2e301058de3f499119cf2", { { 25, "mv30_system.img" } } },
    {   524288, "875f561d009fba79296c745b02a83df91105346e292f575d16cf484a17b85be8", { { 9, "sc88_control.bin" } } },
    {   524288, "5490b14a1bbcca9c8c9d056fb7e07ac86646a3cf200a7af2f5301596b9f6bf08", { { 9, "sc88_control.bin" } } },
    {   524288, "35b10ac47580cf377ce86e785de945b6f17de456e975a66575b087ce9ae6f750", { { 10, "sc88vl_control.bin" } } },
    {   524288, "712bb3f0cb40f98ef60b491d6c75c077e6ed536474614b61f6a344d9e7f96b0e", { { 10, "sc88vl_control.bin" } } },
    {   524288, "fabb7b7035fe5067a8f4e62ce65a224c209e874eddb9b496502c76c25e122c9a", { { 11, "xpgs_control.bin" } } },
    {   524288, "b90d0105a5a60db122f7ae73aaaf592967625601e705ebf5e24031bd5bd30b87", { { 11, "xpgs_control.bin" } } },
    {  2097152, "aaa05b4cb883ca0b6daaf5166c1dd227e2fb2f1a9052a8752f91965140ef68ec", { { 11, "xpgs_wave4.bin" } } },
    {  2097152, "4d8fbb7f089e500a5cdefcc45caaeeca3434eb2c67a3754b7a22d4b097e771e7", { { 9, "sc88_wave0.bin" }, { 10, "sc88vl_wave0.bin" }, { 11, "xpgs_wave0.bin" } } },
    {  2097152, "c36f96c4a17a17eba668958efa95382c90f375b32fad28b7519a2f66c965debd", { { 9, "sc88_wave1.bin" }, { 10, "sc88vl_wave1.bin" }, { 11, "xpgs_wave1.bin" } } },
    {  2097152, "be62816e655cf71244f7b06cbc06279ae424ba079a582b883c8840720e356d1e", { { 9, "sc88_wave2.bin" }, { 10, "sc88vl_wave2.bin" }, { 11, "xpgs_wave2.bin" } } },
    {  2097152, "cd2ba0643fe22fcd5bb8121f27220f29966f146217fcda3bf206b9d80a26d86d", { { 9, "sc88_wave3.bin" }, { 10, "sc88vl_wave3.bin" }, { 11, "xpgs_wave3.bin" } } },
    {  1048576, "efcdbe43f5810d34cb774edfdd4e785a7ce77f5646e94addcf2ee5a217e53234", { { 12, "sc88pro_control.bin" }, { 13, "sc88pro_control.bin" } } },
    {  1048576, "64747d3d5163ddb788abd0ca2550be1329b878dbe8e00a8f3844d56e1e730667", { { 12, "sc88pro_control.bin" }, { 13, "sc88pro_control.bin" } } },
    {  1048576, "07ef4e8e3862678a7bbd5ae433221bb29d5d0dcff9c9aed96e112c1c5f1355a5", { { 12, "sc88pro_control.bin" } } },
    {  1048576, "3ec2debff349db12c5c49e7176b5ba9c91ecab6573cdfcf4b9ec6e5c78523c80", { { 12, "sc88pro_control.bin" } } },
    {  8388608, "3c6a96298e0de126c885f7111c62c8cce6afe8e446d86f5d57624c9540506212", { { 12, "sc88pro_wave0.bin" }, { 13, "sc88pro_wave0.bin" }, { 29, "vegspro_wave0.bin" }, { 15, "sc88pro_wave0.bin" } } },
    {  8388608, "42bcbba9506a667c26bed3ed02afb1f0c1d2c1a132af3f11ab439fd28aa16ae6", { { 12, "sc88pro_wave1.bin" }, { 13, "sc88pro_wave1.bin" }, { 29, "vegspro_wave1.bin" }, { 15, "sc88pro_wave1.bin" } } },
    {  4194304, "db40d8624fceec5af4883dd2ff93c9a47acfdb3b7aed677a2eddb046db3a2a03", { { 12, "sc88pro_wave2.bin" }, { 13, "sc88pro_wave2.bin" }, { 29, "vegspro_wave2.bin" }, { 15, "sc88pro_wave2.bin" } } },
    {  1048576, "ce02abff103b7226d748a5a12e3d81bfc7723cf9819b650dadca7c3583e3e3b7", { { 29, "vegspro_control.bin" } } },
    {  1048576, "8922dfa3262f70fbe05a29c6ddd3740b8d26212b1b51e809d8c7546969fa69b6", { { 29, "vegspro_control.bin" } } },
    {   524288, "4c3d528b6d6a878a49563f669a480ecf48cd7d69446dac1a8f35601427788624", { { 13, "sk88pro_program.bin" } } },
    {   524288, "aac4315b20182efcd68a619cdc26394c5e8242a1b2e00f6ca4471d04c8a365da", { { 13, "sk88pro_program.bin" } } },
    {  2097152, "e5e9f788ad3e33b7e54b785df101705b0db7a2305c8f022713c3505657b03515", { { 15, "sc880_control.bin" } } },
    {  2097152, "dc35248ec017c38908ecd41469f6cb33e4ae8f6c637afa26d0460aa94516940e", { { 15, "sc880_control.bin" } } },
    {    65536, "dc5caf0841819fce6b9279af92b381a7211baa85822ef2bb1f9249296975ced0", { { 17, "sc8850_internal.bin" } } },
    {  1048576, "19e670a82eebe4ff8610aab8013470a749d31a029483ce9e46ade85acdff5aab", { { 17, "sc8850_program.bin" } } },
    {  2097152, "48eeceb4dbba45b66e0d3f3c325896bc7913ba19bdf61c4a0690ae6f936cd863", { { 17, "sc8850_data.bin" } } },
    { 33554432, "3cfac9db381527a4bc21033a297518c4122b0af392996b036bd38dbada4ba1e2", { { 17, "sc8850_wave.bin" } } },
    {    65536, "7f3be975fc9ada3dee0c69e750380705b38aa814c3e68205dc35afba1ba113d6", { { 16, "sc8820_internal.bin" } } },
    {   131072, "aa046d68dec1a8dbb9ddf91cac44bcf84ff885010fdce81f0debd84d633c0999", { { 16, "sc8820_internal.bin" } }, true },
    {  2097152, "934df22a9056426ce855a1a6361bab9b3fba762d736ad925d3a5742de3d6fd35", { { 16, "sc8820_program.bin" } } },
    { 16777216, "34a8a0af36fe38cba9f442d17881cb96305ec905d5baa4cc819f10d8d4ec49f7", { { 16, "sc8820_wave0.bin" } } },
    { 16777216, "23692a6b93a265519058aa2b0d1b1dffc18a0b6e85d4a9387f852936c1714b1a", { { 16, "sc8820_wave0.bin" } } },
    {  8388608, "7284bf21923f966c78019a5d697c8a11bb82ff3bf7a1af95957397feb8dfc597", { { 16, "sc8820_wave1.bin" } } },
    {    32768, "8a1eb33c7599b746c0c50283e4349a1bb1773b5c0ec0e9661219bf6c067d2042", { { 1, "sc55mk2_internal.bin" }, { 2, "sc55st_internal.bin" }, { 8, "sc155mk2_internal.bin" } } },
    {   524288, "a4c9fd821059054c7e7681d61f49ce6f42ed2fe407a7ec1ba0dfdc9722582ce0", { { 1, "sc55mk2_program.bin" }, { 8, "sc155mk2_program.bin" } } },
    {   524288, "10b3f09485a74bb014f1a940d5c67f380c7979b62891d540d788154c83f17430", { { 1, "sc55mk2_program.bin" } } },
    {   524288, "a2c720be1ab9115930d27f821a413c0366b7bf0c4ddfe0dadc5086136a1a4345", { { 1, "sc55mk2_program.bin" } } },
    {   524288, "64f8c9daf1021cf86ea4ddf03a29b81b5ea0c18e74f462833023436388bb9dc4", { { 1, "sc55mk2_program.bin" } } },
    {   524288, "14d14778caf46ffa9e3d608aa8e9c1a60c32bd4a536c26af3b2e1d81784c60f9", { { 1, "sc55mk2_program.bin" } } },
    {   524288, "16cec615da10089beffe6de5129ba8ba33fa1bf017a5e6b78ad1d6d15cf4708e", { { 1, "sc55mk2_program.bin" } } },
    {   524288, "c22bf7d34a3406530924d750b007bbdb470f3216c65086edb6e53023383ee907", { { 1, "sc55mk2_program.bin" } } },
    {   262144, "03517ac0a3b1ad8b69a1a4ee045e0c21da0170027bd1ba1bd3cf72cd017bbe6a", { { 2, "sc55st_program.bin" } } },
    {  2097152, "c6429e21b9b3a02fbd68ef0b2053668433bee0bccd537a71841bc70b8874243b", { { 1, "sc55mk2_wave0.bin" }, { 2, "sc55st_wave0.bin" }, { 5, "scb55_wave0.bin" }, { 8, "sc155mk2_wave0.bin" } } },
    {  1048576, "5b753f6cef4cfc7fcafe1430fecbb94a739b874e55356246a46abe24097ee491", { { 1, "sc55mk2_wave1.bin" }, { 2, "sc55st_wave1.bin" }, { 3, "scc1a_wave2.bin" }, { 4, "cm300_wave2.bin" }, { 5, "scb55_wave1.bin" }, { 8, "sc155mk2_wave1.bin" } } },
    {    32768, "7e1bacd1d7c62ed66e465ba05597dcd60dfc13fc23de0287fdbce6cf906c6544", { { 0, "sc55mk1_internal.bin", V120 | V121 } } },
    {   262144, "effc6132d68f7e300aaef915ccdd08aba93606c22d23e580daf9ea6617913af1", { { 0, "sc55mk1_program.bin", V121 } } },
    {   262144, "22ce6ca59e6332143b335525e81fab501ea6fccce4b7e2f3bfc2cc8bf6612ff6", { { 0, "sc55mk1_program.bin", V120 } } },
    {    32768, "24a65c97cdbaa847d6f59193523ce63c73394b4b693a6517ee79441f2fb8a3ee", { { 0, "sc55mk1_internal.bin", V200 }, { 7, "sc155_internal.bin" } } },
    {   262144, "f5dac35d450ab986570a209dff3816eec75cee669e161f54b51224b467dd0bcc", { { 0, "sc55mk1_program.bin", V200 } } },
    {    32768, "2fe88ec39f3ef4b1de8cdf74527419467975c47f7aacfcd07605e01d54bd89b5", { { 0, "sc55mk1_internal.bin", V110 } } },
    {   262144, "ec064d6c4fc70ec990911089d966043cb819fba0e26e6f6afdd0a05e5301b91b", { { 0, "sc55mk1_program.bin", V110 } } },
    {    32768, "b4ecf44bc0520322b0d114d397951d3bf92ca6fa51d0d27b2407df58a6be2efe", { { 0, "sc55mk1_internal.bin", V100 } } },
    {   262144, "014e2e21ea30de7a1e4f1cdea14dd9a719960535e257a9e40e98dbb1a5870226", { { 0, "sc55mk1_program.bin", V100 } } },
    {  1048576, "5655509a531804f97ea2d7ef05b8fec20ebf46216b389a84c44169257a4d2007", { { 0, "sc55mk1_wave0.bin" }, { 7, "sc155_wave0.bin" } } },
    {  1048576, "c655b159792d999b90df9e4fa782cf56411ba1eaa0bb3ac2bdaf09e1391006b1", { { 0, "sc55mk1_wave1.bin" }, { 7, "sc155_wave1.bin" } } },
    {  1048576, "334b2d16be3c2362210fdbec1c866ad58badeb0f84fd9bf5d0ac599baf077cc2", { { 0, "sc55mk1_wave2.bin" }, { 7, "sc155_wave2.bin" } } },
    {  1048576, "40c093cbfb4441a5c884e623f882a80b96b2527f9fd431e074398d206c0f073d", { { 3, "scc1a_wave0.bin" }, { 4, "cm300_wave0.bin" } } },
    {  1048576, "9bbbcac747bd6f7a2693f4ef10633db8ab626f17d3d9c47c83c3839d4dd2f613", { { 3, "scc1a_wave1.bin" }, { 4, "cm300_wave1.bin" } } },
    {    32768, "72ed35481efbf25b3c492b83183655d17a3b266ecb30ffbc6dc977e6a8d261b2", { { 4, "cm300_internal.bin" } } },
    {   262144, "fef1acb1969525d66238be5e7811108919b07a4df5fbab656ad084966373483f", { { 4, "cm300_program.bin" } } },
    {   262144, "0283d32e6993a0265710c4206463deb937b0c3a4819b69f471a0eca5865719f9", { { 4, "cm300_program.bin" } } },
    {    32768, "9ec66abb5231b6c6f46f48b33d5412703041037d69a6803626ac402f25552af2", { { 3, "scc1a_internal.bin" } } },
    {   262144, "f89442734fdebacae87c7707c01b2d7fdbf5940abae738987aee912d34b5882e", { { 3, "scc1a_program.bin" } } },
    {    32768, "00df835d3f97fc8b0059db63f36d608eec2bfd1f51ad54eb5af52c868c1111b1", { { 5, "scb55_internal.bin" }, { 6, "rlp3237_internal.bin" } } },
    {   262144, "541be4d0b1ef0d07bb042ba67ffd099c8a5d746aac4cd24ce8842c034379f213", { { 5, "scb55_program.bin" } } },
    {   262144, "e0a3d6d9b05e82374a0d289901273ce560ce1ead86459c75f844158b32d204a9", { { 6, "rlp3237_program.bin" } } },
    {  2097152, "dae2a8bc0fd3bcaf3f5e3ab6c4c6fd30e2663bf26ca17afe52924874c0afc4e2", { { 6, "rlp3237_wave0.bin" } } },
    {   262144, "ceb7b9d3d9d264efe5dc3ba992b94f3be35eb6d0451abc574b6f6b5dc3db237b", { { 7, "sc155_program.bin" } } },
    {    65536, "24c8b1f29bbc91b4ce94f95ccda7b21fe27164ee8d4c23cbe190d0204fe14633", { { 26, "nu10b_internal.bin" } } },
    {  1048576, "6101e1fd4c662419d0ee06dc160f72e60ced84d7294481a104be64c993254f56", { { 26, "nu10b_program.bin" } } },
    {  2097152, "051aed694ce2e6d818261b019d041dd84ff5bdcdad0a6b3871d3431900d31ded", { { 26, "nu10b_wave0.bin" }, { 27, "nu10b_wave0.bin" } } },
    {  2097152, "c5ac57906fe6c89a6a553ec8715debec8e08850e2fa9faf87dc5c82158e605b3", { { 26, "nu10b_wave1.bin" }, { 27, "nu10b_wave1.bin" } } },
    {  2097152, "4fbd578df2cb5fd7d13204ba76f7b81be768686b319b9f97b8508c7795365668", { { 26, "nu10b_wave2.bin" }, { 27, "nu10b_wave2.bin" } } },
    {  2097152, "6ee6feafef679c2663080e7860c0647a04aaffe12036aceabd187da351bb5bc0", { { 26, "nu10b_wave3.bin" }, { 27, "nu10b_wave3.bin" } } },
    {   262144, "d1e32cf1c3497a4d0e36edaf53d537f460b20c09126b610f94fcd7250d3f5c4b", { { 28, "miig5_internal.bin" } } },
    {  2097152, "9751ac061b303aa8286e28d1764f907395555b31353c822537dc81a53d5662ea", { { 28, "miig5_program.bin" } } },
    { 33554432, "ca8b7b7d64b5281f6ca6e64233469d8b4b29ad6afdf36ac8a14ef8dd20bc74d5", { { 28, "miig5_wave.bin" } } },
    {    65536, "1722609e474ab526324d5e409622c6f1ebfbb156055a7523de95ba3dfafafdff", { { 27, "nu20b_internal.bin" } } },
    {  2097152, "9eb430ad2063c91a2bea53656baeda7c7680c532846f2f9c02502ebbe0ceb5dd", { { 27, "nu20b_program.bin" } } },
};

static QByteArray
digestOf(const RolandRomSet::Chip &chip)
{
    return QByteArray(reinterpret_cast<const char *>(chip.sha256.data()), chip.sha256.size());
}

QString
pathError(const QString &folder, bool emu88)
{
    // INI values occupy one line and include a terminating byte in data[512].
    if (folder.toUtf8().size() >= 512 || folder.contains('\r') || folder.contains('\n') || folder.contains(QChar::Null))
        return QCoreApplication::translate("RolandRoms", "Use a single line of at most 511 UTF-8 bytes.");
    if (emu88 && folder.contains(QDir::listSeparator()))
        return QCoreApplication::translate("RolandRoms", "88emu treats “%1” as a folder separator. Choose a path without it.")
            .arg(QDir::listSeparator());
    return {};
}

QString
scanRootError(const QString &folder)
{
    const auto error = pathError(folder, false);
    if (!error.isEmpty())
        return error;
    const QFileInfo dir(folder);
    if (!dir.isAbsolute() || !dir.isDir() || !dir.isReadable())
        return QCoreApplication::translate("RolandRoms", "Choose a readable folder using an absolute path.");
    return {};
}

QString
Match::pathError() const
{
    for (const auto &path : { folder, control, pcm, controlB }) {
        const auto error = RolandRoms::pathError(path, device == "88emu");
        if (!error.isEmpty())
            return error;
    }
    if (control.isEmpty() != pcm.isEmpty() || (control.isEmpty() && !controlB.isEmpty()))
        return QCoreApplication::translate("RolandRoms", "Incomplete Munt ROM set");
    return {};
}

#ifdef USE_MUNT
static QString
muntDevice(const QByteArray &id)
{
    if (id.startsWith("ctrl_mt32_2_"))
        return "mt32_new";
    if (id.startsWith("ctrl_mt32_"))
        return "mt32";
    if (id.startsWith("ctrl_cm32ln_"))
        return "cm32ln";
    return id.startsWith("ctrl_cm32l_") ? "cm32l" : QString();
}

static QByteArray
identifyMunt(const QFileInfo &file, QString *revision = nullptr)
{
    const auto size = file.size();
    if (!file.isFile() || file.isSymLink() || size < 32768 || size > 1048576 || (size & (size - 1)))
        return {};
    mt32emu_rom_info rom{};
    if (mt32emu_identify_rom_file(&rom, file.absoluteFilePath().toUtf8().constData(), nullptr) != MT32EMU_RC_OK)
        return {};
    if (revision && rom.control_rom_id)
        *revision = QString::fromUtf8(rom.control_rom_description).section(' ', -1);
    return rom.control_rom_id ? rom.control_rom_id : rom.pcm_rom_id;
}
#endif

bool
Match::verifyMunt() const
{
#ifdef USE_MUNT
    QString actual;
    const auto id = identifyMunt(QFileInfo(control), &actual);
    if (muntDevice(id) != device || actual != revision || id.endsWith("_b"))
        return false;
    if (id.endsWith("_a") ? controlB.isEmpty() || identifyMunt(QFileInfo(controlB)) != id.left(id.size() - 1) + "b"
                          : !controlB.isEmpty())
        return false;
    return identifyMunt(QFileInfo(pcm)) == (device.startsWith("mt32") ? "pcm_mt32" : "pcm_cm32l");
#else
    return false;
#endif
}

bool
Match::changed(const char *section) const
{
    if (storesRevision() && revision != QString::fromUtf8(config_get_string(section, "rom_revision", nullptr)))
        return true;
    if (isMunt())
        return control != QString::fromUtf8(config_get_string(section, "control_rom", nullptr)) ||
               controlB != QString::fromUtf8(config_get_string(section, "control_rom_b", nullptr)) ||
               pcm != QString::fromUtf8(config_get_string(section, "pcm_rom", nullptr));
    return folder != QString::fromUtf8(config_get_string(section, "rom_path", nullptr)) ||
           (model >= 0 && model != config_get_int(section, "model", 0)) ||
           (gain >= 0 && gain != config_get_int(section, "output_gain", 100));
}

void
Match::save(const char *section) const
{
    if (!changed(section) || !pathError().isEmpty())
        return;
    if (storesRevision())
        config_set_string(section, "rom_revision", revision.toUtf8().constData());
    if (isMunt()) {
        config_set_string(section, "control_rom_b", controlB.toUtf8().constData());
        config_set_string(section, "control_rom", control.toUtf8().constData());
        config_set_string(section, "pcm_rom", pcm.toUtf8().constData());
    } else if (device != "soundcanvas")
        config_set_string(section, "rom_path", folder.toUtf8().constData());
    if (model >= 0)
        config_set_int(section, "model", model);
    if (gain >= 0)
        config_set_int(section, "output_gain", gain);
}

// A slot can have several valid dumps, each compatible with a set of revisions.
using Alternatives = QMap<QByteArray, unsigned>;
using Requirements = QMap<QString, Alternatives>;

struct Inventory {
    int entries = 0;
    QSet<QByteArray> hashes;
    QMap<QString, QByteArray> named;

    void recordName(const QString &name, const QByteArray &digest)
    {
        auto it = named.find(name);
        if (it == named.end())
            named.insert(name, digest);
        else if (it.value() != digest)
            it.value().clear(); // Conflicting names would make selection depend on path order.
    }

    unsigned supportedRevisions(const Requirements &chips) const
    {
        unsigned compatible = ~0u;
        for (auto slot = chips.cbegin(); slot != chips.cend(); ++slot) {
            unsigned available = 0;
            const auto file = named.constFind(slot.key());
            if (file != named.cend())
                available = slot->value(*file);
            else {
                for (auto chip = slot->cbegin(); chip != slot->cend(); ++chip)
                    if (hashes.contains(chip.key()))
                        available |= chip.value();
            }
            compatible &= available;
            if (!compatible)
                return false;
        }
        return compatible;
    }
};

struct Folder {
    QString path;
    int parent;
    Inventory reachable;
    QSet<int> completeBelow;
};

static QByteArray
fileDigest(const QFileInfo &info)
{
    QFile file(info.filePath());
    if (info.isSymLink() || !info.isFile() || !file.open(QIODevice::ReadOnly))
        return {};
    QCryptographicHash hash(QCryptographicHash::Sha256);
    if (!hash.addData(&file) || file.pos() != info.size())
        return {};
    return hash.result();
}

// The file the native backend opens for this chip, by size and content.
static bool
chipInFolder(const QString &folder, const RolandRomSet::Chip &chip)
{
    const QFileInfo file(QDir(folder), chip.filename);
    return file.size() == qint64(chip.size) && fileDigest(file) == digestOf(chip);
}

bool
Match::verifyNative(const std::vector<RolandRomSet> &sets) const
{
    return std::any_of(sets.begin(), sets.end(), [&](const RolandRomSet &set) {
        return device == set.device && revision == set.name &&
               std::all_of(set.chips.begin(), set.chips.end(), [&](const auto &chip) { return chipInFolder(folder, chip); });
    });
}

QList<Match>
scan(const QString &root, const std::vector<RolandRomSet> &native, const std::vector<PluginChip> &plugin, bool munt)
{
    if (root.isEmpty() || !QDir(root).exists())
        return {};

    QMap<qint64, QSet<QByteArray>> known;
    for (const auto &set : native)
        for (const auto &chip : set.chips)
            known[chip.size].insert(digestOf(chip));

    QMap<int, Requirements> required;
    QMap<QString, qint64> namedSizes;
    for (const auto &chip : plugin) {
        const auto digest = QByteArray::fromHex(chip.sha256);
        known[chip.size].insert(digest);
        for (const auto &slot : chip.names) {
            required[slot.model][slot.filename].insert(digest, slot.revisions);
            if (!chip.contentOnly)
                namedSizes.insert(slot.filename, chip.size);
        }
    }

    // The plugin walks six levels below its root and counts every directory entry.
    constexpr int maxDepth = 6;
    constexpr int maxEntries = 50000;
    QList<Match> results;
#ifdef USE_MUNT
    QMap<QByteArray, QString> muntFiles;
    QMap<QByteArray, QString> revisions;
#endif
    QVector<Folder> folders{ { QDir(root).absolutePath(), -1, {}, {} } };
    for (int i = 0; i < folders.size(); ++i) {
        if (QThread::currentThread()->isInterruptionRequested())
            return {};
        Inventory local;
        QMap<QString, QByteArray> files;
        const QString path = folders.at(i).path;
        QDirIterator it(path, QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot);
        while (it.hasNext()) {
            if (QThread::currentThread()->isInterruptionRequested())
                return {};
            it.next();
            const auto info = it.fileInfo();
            if (local.entries <= maxEntries)
                ++local.entries;
            if (info.isDir()) {
                if (!info.isSymLink())
                    folders.append({ info.absoluteFilePath(), i, {}, {} });
                else
                    local.entries = maxEntries + 1; // 88emu follows directory links we cannot verify.
                continue;
            }
#ifdef USE_MUNT
            // Munt identifies chips by content. Old and new MT-32 controls share the same PCM.
            QString revision;
            const auto id = munt ? identifyMunt(info, &revision) : QByteArray();
            if (!id.isEmpty()) {
                const auto file = info.absoluteFilePath();
                if (!muntFiles.contains(id) || file.size() < muntFiles.value(id).size())
                    muntFiles.insert(id, file);
                if (!revision.isEmpty())
                    revisions.insert(id, revision);
            }
#endif
            if (!info.isFile() || !known.contains(info.size()))
                continue;

            const auto digest = fileDigest(info);
            if (!plugin.empty()) {
                // 88emu prefers a correctly sized, explicitly named dump over a hash match.
                const auto name = info.fileName().toLower();
                if (namedSizes.value(name) == info.size())
                    local.recordName(name, digest);
                // Split banks can override the verified combined SC-8850 wave.
                if (info.size() == 0x1000000 && (name == "sc8850_wave0.bin" || name == "sc8850_wave1.bin"))
                    local.recordName("sc8850_wave.bin", {});
            }
            if (known.value(info.size()).contains(digest)) {
                files.insert(info.fileName(), digest);
                local.hashes.insert(digest);
            }
        }

        for (const auto &set : native) {
            const auto matches = [&](const RolandRomSet::Chip &chip) {
                const auto expected = digestOf(chip);
                if (files.contains(chip.filename))
                    return files.value(chip.filename) == expected;
                // Let the filesystem resolve the same spelling the native backend opens.
                return local.hashes.contains(expected) && chipInFolder(path, chip);
            };
            if (std::all_of(set.chips.begin(), set.chips.end(), matches))
                results.append({ set.device, set.name, path });
        }

        if (plugin.empty())
            continue;

        // Credit only the ancestors that can reach this directory, even in a deep library.
        int parent = i;
        for (int depth = 0; parent >= 0 && depth <= maxDepth; ++depth) {
            auto &inventory = folders[parent].reachable;
            inventory.entries = std::min(maxEntries + 1, inventory.entries + local.entries);
            inventory.hashes.unite(local.hashes);
            for (auto file = local.named.cbegin(); file != local.named.cend(); ++file)
                inventory.recordName(file.key(), file.value());
            parent = folders[parent].parent;
        }
    }

#ifdef USE_MUNT
    for (auto it = revisions.cbegin(); it != revisions.cend(); ++it) {
        const auto id = it.key();
        if (id.endsWith("_b"))
            continue;
        QString second;
        if (id.endsWith("_a")) {
            const auto base = id.left(id.size() - 2);
            second = muntFiles.value(base + "_b");
            if (second.isEmpty() || muntFiles.contains(base))
                continue;
        }
        const auto device = muntDevice(id);
        if (device.isEmpty())
            continue;
        const auto pcm = muntFiles.value(device.startsWith("mt32") ? "pcm_mt32" : "pcm_cm32l");
        if (!pcm.isEmpty())
            results.append({ device, it.value(), {}, -1, -1, muntFiles.value(id), pcm, second });
    }
#endif
    if (plugin.empty())
        return results;

    // Visit children first so a self-contained set never inherits unrelated siblings.
    for (int i = folders.size() - 1; i >= 0; --i) {
        auto &folder = folders[i];
        const auto &inventory = folder.reachable;
        if (inventory.entries <= maxEntries && !inventory.hashes.isEmpty()) {
            for (auto model = required.cbegin(); model != required.cend(); ++model) {
                if (folder.completeBelow.contains(model.key()))
                    continue;
                const unsigned revisions = inventory.supportedRevisions(model.value());
                if (!revisions)
                    continue;
                QString revision;
                if (model.key() == 0) {
                    switch (revisions) {
                        case V100: revision = "v1.00"; break;
                        case V110: revision = "v1.10"; break;
                        case V120: revision = "v1.20"; break;
                        case V121: revision = "v1.21"; break;
                        case V200: revision = "v2.00"; break;
                    }
                }
                results.append({ "88emu", revision, folder.path, model.key() });
                folder.completeBelow.insert(model.key());
            }
        }
        if (folder.parent >= 0)
            folders[folder.parent].completeBelow.unite(folder.completeBelow);
    }
    return results;
}
} // namespace RolandRoms

// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

// WideDecimal.composeWide(double) and Decimal.compose(double) of QD, ported line by line from the sources of QD 3.359
// (com.devexperts.util.WideDecimal and com.devexperts.qd.util.Decimal). The port does not follow the QD of the build by
// itself: when QD changes these classes, port them again (the tables below are their static arrays, as hex doubles).
// DecimalParityTest of TapeWriterGoldenTest is the tripwire: it compares the port, and the library as it ships, with a
// table that the QD of the build writes in the Maven build (src/build/GenerateTapeGolden.java): its edge values, a
// few hundred thousand random doubles and prices, and the hashes of every cent to $100000.00 and of sub-cent steps.
// Two steps are faster than in QD and give the same results by construction, as their comments say: the search of the
// rank (findRank) and the stripping of the trailing zeros (composeFitting). A price with cents converts about 2.5-3 times
// faster so (MDAPI-744: about 45 ns to about 16 ns with MSVC and GCC on x64); a whole number takes the same time.

#include "decimal.hpp"

#include <cstdint>
#include <cstring>
#include <limits>

// No fused multiply-add: Java rounds the product and the sum (value * divisor + 0.5) one by one. GCC fuses by default
// in C++ (its ISO-mode default of no fusing is for C only) and Clang fuses inside an expression, so both are told not
// to; MSVC does not fuse with /fp:precise, and the pragma says so for any other /arch or target.
#if defined(__clang__)
#    pragma STDC FP_CONTRACT OFF
#elif defined(__GNUC__)
#    pragma GCC optimize("fp-contract=off")
#elif defined(_MSC_VER)
#    pragma fp_contract(off)
#endif

namespace dxfg::tape::decimal {

namespace {

constexpr double INF = std::numeric_limits<double>::infinity();

// (long) of Java: NaN is 0, the values out of range saturate, the rest is truncated toward 0.
std::int64_t javaLong(double value) {
    if (value != value) {
        return 0;
    }

    if (value >= 9223372036854775808.0) {
        return INT64_MAX;
    }

    if (value <= -9223372036854775808.0) {
        return INT64_MIN;
    }

    return static_cast<std::int64_t>(value);
}

// (int) of Java.
std::int32_t javaInt(double value) {
    if (value != value) {
        return 0;
    }

    if (value >= 2147483648.0) {
        return INT32_MAX;
    }

    if (value <= -2147483648.0) {
        return INT32_MIN;
    }

    return static_cast<std::int32_t>(value);
}

// >> of Java on a long: the arithmetic shift, defined for a negative value too.
std::int64_t shiftRight(std::int64_t value, int bits) {
    return value >= 0 ? value >> bits : ~(~value >> bits);
}

// << of Java on a long: the bits shifted out are lost.
std::int64_t shiftLeft(std::int64_t value, int bits) {
    return static_cast<std::int64_t>(static_cast<std::uint64_t>(value) << bits);
}

// Math.abs(double) for the comparisons of Decimal (NaN never comes here).
double absolute(double value) {
    return value < 0 ? -value : value;
}

// ========== WideDecimal ==========

constexpr int WIDE_BIAS = 128;
constexpr std::int64_t MAX_SIGNIFICAND = INT64_MAX / 256; // Long.MAX_VALUE >> 8
constexpr std::int64_t MIN_SIGNIFICAND = INT64_MIN / 256; // Long.MIN_VALUE >> 8 (exact: no remainder)
constexpr int EXACT_LONG_POWERS = 18;

constexpr std::int64_t WIDE_NAN = 0;
constexpr std::int64_t WIDE_POSITIVE_INFINITY = 0x100;
constexpr std::int64_t WIDE_NEGATIVE_INFINITY = -0x100;
// NF_WIDE, by Long.signum(significand) & 3.
constexpr std::int64_t NF_WIDE[] = {WIDE_NAN, WIDE_POSITIVE_INFINITY, WIDE_NAN, WIDE_NEGATIVE_INFINITY};

constexpr std::int64_t LONG_POWERS[EXACT_LONG_POWERS + 1] = {1,
                                                             10,
                                                             100,
                                                             1000,
                                                             10000,
                                                             100000,
                                                             1000000,
                                                             10000000,
                                                             100000000,
                                                             1000000000,
                                                             10000000000,
                                                             100000000000,
                                                             1000000000000,
                                                             10000000000000,
                                                             100000000000000,
                                                             1000000000000000,
                                                             10000000000000000,
                                                             100000000000000000,
                                                             1000000000000000000};

// DIVISORS of WideDecimal, by rank: 0, then Double.parseDouble("1E" + (rank - 128)). The exact doubles of QD.
constexpr double WIDE_DIVISORS[256] = {
    0x0p+0, 0x1.1544581b7dec2p-422, 0x1.5a956e225d672p-419, 0x1.b13ac9aaf4c0fp-416,
    0x1.0ec4be0ad8f89p-412, 0x1.5275ed8d8f36cp-409, 0x1.a71368f0f3047p-406, 0x1.086c219697e2cp-402,
    0x1.4a8729fc3ddb7p-399, 0x1.9d28f47b4d525p-396, 0x1.023998cd10537p-392, 0x1.42c7ff0054685p-389,
    0x1.9379fec069826p-386, 0x1.f8587e7083e3p-383, 0x1.3b374f06526dep-379, 0x1.8a0522c7e7095p-376,
    0x1.ec866b79e0cbap-373, 0x1.33d4032c2c7f5p-369, 0x1.80c903f7379f2p-366, 0x1.e0fb44f50586ep-363,
    0x1.2c9d0b1923745p-359, 0x1.77c44ddf6c516p-356, 0x1.d5b561574765bp-353, 0x1.25915cd68c9f9p-349,
    0x1.6ef5b40c2fc77p-346, 0x1.cab3210f3bb95p-343, 0x1.1eaff4a98553dp-339, 0x1.665bf1d3e6a8dp-336,
    0x1.bff2ee48e053p-333, 0x1.17f7d4ed8c33ep-329, 0x1.5df5ca28ef40dp-326, 0x1.b5733cb32b111p-323,
    0x1.116805effaeaap-319, 0x1.55c2076bf9a55p-316, 0x1.ab328946f80eap-313, 0x1.0aff95cc5b092p-309,
    0x1.4dbf7b3f71cb7p-306, 0x1.a12f5a0f4e3e5p-303, 0x1.04bd984990e6fp-299, 0x1.45ecfe5bf520bp-296,
    0x1.97683df2f268dp-293, 0x1.fd424d6faf031p-290, 0x1.3e497065cd61fp-286, 0x1.8ddbcc7f40ba6p-283,
    0x1.f152bf9f10e9p-280, 0x1.36d3b7c36a91ap-276, 0x1.8488a5b44536p-273, 0x1.e5aacf2156838p-270,
    0x1.2f8ac174d6123p-266, 0x1.7b6d71d20b96cp-263, 0x1.da48ce468e7c7p-260, 0x1.286d80ec190dcp-256,
    0x1.7288e1271f513p-253, 0x1.cf2b1970e7258p-250, 0x1.217aefe690777p-246, 0x1.69d9abe034955p-243,
    0x1.c45016d841baap-240, 0x1.1ab20e472914ap-236, 0x1.615e91d8f359dp-233, 0x1.b9b6364f30304p-230,
    0x1.1411e1f17e1e3p-226, 0x1.59165a6ddda5bp-223, 0x1.af5bf109550f2p-220, 0x1.0d9976a5d5297p-216,
    0x1.50ffd44f4a73dp-213, 0x1.a53fc9631d10dp-210, 0x1.0747ddddf22a8p-206, 0x1.4919d5556eb52p-203,
    0x1.9b604aaaca626p-200, 0x1.011c2eaabe7d8p-196, 0x1.41633a556e1cep-193, 0x1.91bc08eac9a41p-190,
    0x1.f62b0b257c0d2p-187, 0x1.39dae6f76d883p-183, 0x1.8851a0b548ea4p-180, 0x1.ea6608e29b24dp-177,
    0x1.327fc58da0f7p-173, 0x1.7f1fb6f10934cp-170, 0x1.dee7a4ad4b81fp-167, 0x1.2b50c6ec4f313p-163,
    0x1.7624f8a762fd8p-160, 0x1.d3ae36d13bbcep-157, 0x1.244ce242c5561p-153, 0x1.6d601ad376ab9p-150,
    0x1.c8b8218854567p-147, 0x1.1d7314f534b61p-143, 0x1.64cfda3281e39p-140, 0x1.be03d0bf225c7p-137,
    0x1.16c262777579cp-133, 0x1.5c72fb1552d83p-130, 0x1.b38fb9daa78e4p-127, 0x1.1039d428a8b8fp-123,
    0x1.54484932d2e72p-120, 0x1.a95a5b7f87a0fp-117, 0x1.09d8792fb4c49p-113, 0x1.4c4e977ba1f5cp-110,
    0x1.9f623d5a8a733p-107, 0x1.039d66589688p-103, 0x1.4484bfeebc2ap-100, 0x1.95a5efea6b347p-97,
    0x1.fb0f6be506019p-94, 0x1.3ce9a36f23c1p-90, 0x1.8c240c4aecb14p-87, 0x1.ef2d0f5da7dd9p-84,
    0x1.357c299a88ea7p-80, 0x1.82db34012b251p-77, 0x1.e392010175ee6p-74, 0x1.2e3b40a0e9b4fp-70,
    0x1.79ca10c924223p-67, 0x1.d83c94fb6d2acp-64, 0x1.2725dd1d243acp-60, 0x1.70ef54646d497p-57,
    0x1.cd2b297d889bcp-54, 0x1.203af9ee75616p-50, 0x1.6849b86a12b9bp-47, 0x1.c25c268497682p-44,
    0x1.19799812dea11p-40, 0x1.5fd7fe1796495p-37, 0x1.b7cdfd9d7bdbbp-34, 0x1.12e0be826d695p-30,
    0x1.5798ee2308c3ap-27, 0x1.ad7f29abcaf48p-24, 0x1.0c6f7a0b5ed8dp-20, 0x1.4f8b588e368f1p-17,
    0x1.a36e2eb1c432dp-14, 0x1.0624dd2f1a9fcp-10, 0x1.47ae147ae147bp-7, 0x1.999999999999ap-4,
    0x1.0p0, 0x1.4p3, 0x1.9p6, 0x1.f4p9,
    0x1.388p13, 0x1.86ap16, 0x1.e848p19, 0x1.312dp23,
    0x1.7d784p26, 0x1.dcd65p29, 0x1.2a05f2p33, 0x1.74876e8p36,
    0x1.d1a94a2p39, 0x1.2309ce54p43, 0x1.6bcc41e9p46, 0x1.c6bf52634p49,
    0x1.1c37937e08p53, 0x1.6345785d8ap56, 0x1.bc16d674ec8p59, 0x1.158e460913dp63,
    0x1.5af1d78b58c4p66, 0x1.b1ae4d6e2ef5p69, 0x1.0f0cf064dd592p73, 0x1.52d02c7e14af6p76,
    0x1.a784379d99db4p79, 0x1.08b2a2c280291p83, 0x1.4adf4b7320335p86, 0x1.9d971e4fe8402p89,
    0x1.027e72f1f1281p93, 0x1.431e0fae6d721p96, 0x1.93e5939a08ceap99, 0x1.f8def8808b024p102,
    0x1.3b8b5b5056e17p106, 0x1.8a6e32246c99cp109, 0x1.ed09bead87c03p112, 0x1.3426172c74d82p116,
    0x1.812f9cf7920e3p119, 0x1.e17b84357691bp122, 0x1.2ced32a16a1b1p126, 0x1.78287f49c4a1dp129,
    0x1.d6329f1c35ca5p132, 0x1.25dfa371a19e7p136, 0x1.6f578c4e0a061p139, 0x1.cb2d6f618c879p142,
    0x1.1efc659cf7d4cp146, 0x1.66bb7f0435c9ep149, 0x1.c06a5ec5433c6p152, 0x1.18427b3b4a05cp156,
    0x1.5e531a0a1c873p159, 0x1.b5e7e08ca3a8fp162, 0x1.11b0ec57e649ap166, 0x1.561d276ddfdcp169,
    0x1.aba4714957d3p172, 0x1.0b46c6cdd6e3ep176, 0x1.4e1878814c9cep179, 0x1.a19e96a19fc41p182,
    0x1.05031e2503da9p186, 0x1.4643e5ae44d13p189, 0x1.97d4df19d6057p192, 0x1.fdca16e04b86dp195,
    0x1.3e9e4e4c2f344p199, 0x1.8e45e1df3b015p202, 0x1.f1d75a5709c1bp205, 0x1.3726987666191p209,
    0x1.84f03e93ff9f5p212, 0x1.e62c4e38ff872p215, 0x1.2fdbb0e39fb47p219, 0x1.7bd29d1c87a19p222,
    0x1.dac74463a989fp225, 0x1.28bc8abe49f64p229, 0x1.72ebad6ddc73dp232, 0x1.cfa698c95390cp235,
    0x1.21c81f7dd43a7p239, 0x1.6a3a275d49491p242, 0x1.c4c8b1349b9b5p245, 0x1.1afd6ec0e1411p249,
    0x1.61bcca7119916p252, 0x1.ba2bfd0d5ff5bp255, 0x1.145b7e285bf99p259, 0x1.59725db272f7fp262,
    0x1.afcef51f0fb5fp265, 0x1.0de1593369d1bp269, 0x1.5159af8044462p272, 0x1.a5b01b605557bp275,
    0x1.078e111c3556dp279, 0x1.4971956342ac8p282, 0x1.9bcdfabc1357ap285, 0x1.0160bcb58c16cp289,
    0x1.41b8ebe2ef1c7p292, 0x1.922726dbaae39p295, 0x1.f6b0f092959c7p298, 0x1.3a2e965b9d81dp302,
    0x1.88ba3bf284e24p305, 0x1.eae8caef261adp308, 0x1.32d17ed577d0cp312, 0x1.7f85de8ad5c4fp315,
    0x1.df67562d8b363p318, 0x1.2ba095dc7701ep322, 0x1.7688bb5394c25p325, 0x1.d42aea2879f2ep328,
    0x1.249ad2594c37dp332, 0x1.6dc186ef9f45cp335, 0x1.c931e8ab87173p338, 0x1.1dbf316b346e8p342,
    0x1.652efdc6018a2p345, 0x1.be7abd3781ecap348, 0x1.170cb642b133fp352, 0x1.5ccfe3d35d80ep355,
    0x1.b403dcc834e12p358, 0x1.108269fd210cbp362, 0x1.54a3047c694fep365, 0x1.a9cbc59b83a3dp368,
    0x1.0a1f5b8132466p372, 0x1.4ca732617ed8p375, 0x1.9fd0fef9de8ep378, 0x1.03e29f5c2b18cp382,
    0x1.44db473335defp385, 0x1.961219000356bp388, 0x1.fb969f40042c5p391, 0x1.3d3e2388029bbp395,
    0x1.8c8dac6a0342ap398, 0x1.efb1178484135p401, 0x1.35ceaeb2d28c1p405, 0x1.83425a5f872f1p408,
    0x1.e412f0f768fadp411, 0x1.2e8bd69aa19ccp415, 0x1.7a2ecc414a03fp418, 0x1.d8ba7f519c84fp421,
};

// MAX_DOUBLES of WideDecimal, by rank: (double) (1L << 51) * MULTIPLIERS[rank], where MULTIPLIERS[rank] is infinity
// for the rank 0, else Double.parseDouble("1E" + (128 - rank)). The exact doubles of QD.
constexpr double WIDE_MAX_DOUBLES[256] = {
    INF, 0x1.d8ba7f519c84fp472, 0x1.7a2ecc414a03fp469, 0x1.2e8bd69aa19ccp466,
    0x1.e412f0f768fadp462, 0x1.83425a5f872f1p459, 0x1.35ceaeb2d28c1p456, 0x1.efb1178484135p452,
    0x1.8c8dac6a0342ap449, 0x1.3d3e2388029bbp446, 0x1.fb969f40042c5p442, 0x1.961219000356bp439,
    0x1.44db473335defp436, 0x1.03e29f5c2b18cp433, 0x1.9fd0fef9de8ep429, 0x1.4ca732617ed8p426,
    0x1.0a1f5b8132466p423, 0x1.a9cbc59b83a3dp419, 0x1.54a3047c694fep416, 0x1.108269fd210cbp413,
    0x1.b403dcc834e12p409, 0x1.5ccfe3d35d80ep406, 0x1.170cb642b133fp403, 0x1.be7abd3781ecap399,
    0x1.652efdc6018a2p396, 0x1.1dbf316b346e8p393, 0x1.c931e8ab87173p389, 0x1.6dc186ef9f45cp386,
    0x1.249ad2594c37dp383, 0x1.d42aea2879f2ep379, 0x1.7688bb5394c25p376, 0x1.2ba095dc7701ep373,
    0x1.df67562d8b363p369, 0x1.7f85de8ad5c4fp366, 0x1.32d17ed577d0cp363, 0x1.eae8caef261adp359,
    0x1.88ba3bf284e24p356, 0x1.3a2e965b9d81dp353, 0x1.f6b0f092959c7p349, 0x1.922726dbaae39p346,
    0x1.41b8ebe2ef1c7p343, 0x1.0160bcb58c16cp340, 0x1.9bcdfabc1357ap336, 0x1.4971956342ac8p333,
    0x1.078e111c3556dp330, 0x1.a5b01b605557bp326, 0x1.5159af8044462p323, 0x1.0de1593369d1bp320,
    0x1.afcef51f0fb5fp316, 0x1.59725db272f7fp313, 0x1.145b7e285bf99p310, 0x1.ba2bfd0d5ff5bp306,
    0x1.61bcca7119916p303, 0x1.1afd6ec0e1411p300, 0x1.c4c8b1349b9b5p296, 0x1.6a3a275d49491p293,
    0x1.21c81f7dd43a7p290, 0x1.cfa698c95390cp286, 0x1.72ebad6ddc73dp283, 0x1.28bc8abe49f64p280,
    0x1.dac74463a989fp276, 0x1.7bd29d1c87a19p273, 0x1.2fdbb0e39fb47p270, 0x1.e62c4e38ff872p266,
    0x1.84f03e93ff9f5p263, 0x1.3726987666191p260, 0x1.f1d75a5709c1bp256, 0x1.8e45e1df3b015p253,
    0x1.3e9e4e4c2f344p250, 0x1.fdca16e04b86dp246, 0x1.97d4df19d6057p243, 0x1.4643e5ae44d13p240,
    0x1.05031e2503da9p237, 0x1.a19e96a19fc41p233, 0x1.4e1878814c9cep230, 0x1.0b46c6cdd6e3ep227,
    0x1.aba4714957d3p223, 0x1.561d276ddfdcp220, 0x1.11b0ec57e649ap217, 0x1.b5e7e08ca3a8fp213,
    0x1.5e531a0a1c873p210, 0x1.18427b3b4a05cp207, 0x1.c06a5ec5433c6p203, 0x1.66bb7f0435c9ep200,
    0x1.1efc659cf7d4cp197, 0x1.cb2d6f618c879p193, 0x1.6f578c4e0a061p190, 0x1.25dfa371a19e7p187,
    0x1.d6329f1c35ca5p183, 0x1.78287f49c4a1dp180, 0x1.2ced32a16a1b1p177, 0x1.e17b84357691bp173,
    0x1.812f9cf7920e3p170, 0x1.3426172c74d82p167, 0x1.ed09bead87c03p163, 0x1.8a6e32246c99cp160,
    0x1.3b8b5b5056e17p157, 0x1.f8def8808b024p153, 0x1.93e5939a08ceap150, 0x1.431e0fae6d721p147,
    0x1.027e72f1f1281p144, 0x1.9d971e4fe8402p140, 0x1.4adf4b7320335p137, 0x1.08b2a2c280291p134,
    0x1.a784379d99db4p130, 0x1.52d02c7e14af6p127, 0x1.0f0cf064dd592p124, 0x1.b1ae4d6e2ef5p120,
    0x1.5af1d78b58c4p117, 0x1.158e460913dp114, 0x1.bc16d674ec8p110, 0x1.6345785d8ap107,
    0x1.1c37937e08p104, 0x1.c6bf52634p100, 0x1.6bcc41e9p97, 0x1.2309ce54p94,
    0x1.d1a94a2p90, 0x1.74876e8p87, 0x1.2a05f2p84, 0x1.dcd65p80,
    0x1.7d784p77, 0x1.312dp74, 0x1.e848p70, 0x1.86ap67,
    0x1.388p64, 0x1.f4p60, 0x1.9p57, 0x1.4p54,
    0x1.0p51, 0x1.999999999999ap47, 0x1.47ae147ae147bp44, 0x1.0624dd2f1a9fcp41,
    0x1.a36e2eb1c432dp37, 0x1.4f8b588e368f1p34, 0x1.0c6f7a0b5ed8dp31, 0x1.ad7f29abcaf48p27,
    0x1.5798ee2308c3ap24, 0x1.12e0be826d695p21, 0x1.b7cdfd9d7bdbbp17, 0x1.5fd7fe1796495p14,
    0x1.19799812dea11p11, 0x1.c25c268497682p7, 0x1.6849b86a12b9bp4, 0x1.203af9ee75616p1,
    0x1.cd2b297d889bcp-3, 0x1.70ef54646d497p-6, 0x1.2725dd1d243acp-9, 0x1.d83c94fb6d2acp-13,
    0x1.79ca10c924223p-16, 0x1.2e3b40a0e9b4fp-19, 0x1.e392010175ee6p-23, 0x1.82db34012b251p-26,
    0x1.357c299a88ea7p-29, 0x1.ef2d0f5da7dd9p-33, 0x1.8c240c4aecb14p-36, 0x1.3ce9a36f23c1p-39,
    0x1.fb0f6be506019p-43, 0x1.95a5efea6b347p-46, 0x1.4484bfeebc2ap-49, 0x1.039d66589688p-52,
    0x1.9f623d5a8a733p-56, 0x1.4c4e977ba1f5cp-59, 0x1.09d8792fb4c49p-62, 0x1.a95a5b7f87a0fp-66,
    0x1.54484932d2e72p-69, 0x1.1039d428a8b8fp-72, 0x1.b38fb9daa78e4p-76, 0x1.5c72fb1552d83p-79,
    0x1.16c262777579cp-82, 0x1.be03d0bf225c7p-86, 0x1.64cfda3281e39p-89, 0x1.1d7314f534b61p-92,
    0x1.c8b8218854567p-96, 0x1.6d601ad376ab9p-99, 0x1.244ce242c5561p-102, 0x1.d3ae36d13bbcep-106,
    0x1.7624f8a762fd8p-109, 0x1.2b50c6ec4f313p-112, 0x1.dee7a4ad4b81fp-116, 0x1.7f1fb6f10934cp-119,
    0x1.327fc58da0f7p-122, 0x1.ea6608e29b24dp-126, 0x1.8851a0b548ea4p-129, 0x1.39dae6f76d883p-132,
    0x1.f62b0b257c0d2p-136, 0x1.91bc08eac9a41p-139, 0x1.41633a556e1cep-142, 0x1.011c2eaabe7d8p-145,
    0x1.9b604aaaca626p-149, 0x1.4919d5556eb52p-152, 0x1.0747ddddf22a8p-155, 0x1.a53fc9631d10dp-159,
    0x1.50ffd44f4a73dp-162, 0x1.0d9976a5d5297p-165, 0x1.af5bf109550f2p-169, 0x1.59165a6ddda5bp-172,
    0x1.1411e1f17e1e3p-175, 0x1.b9b6364f30304p-179, 0x1.615e91d8f359dp-182, 0x1.1ab20e472914ap-185,
    0x1.c45016d841baap-189, 0x1.69d9abe034955p-192, 0x1.217aefe690777p-195, 0x1.cf2b1970e7258p-199,
    0x1.7288e1271f513p-202, 0x1.286d80ec190dcp-205, 0x1.da48ce468e7c7p-209, 0x1.7b6d71d20b96cp-212,
    0x1.2f8ac174d6123p-215, 0x1.e5aacf2156838p-219, 0x1.8488a5b44536p-222, 0x1.36d3b7c36a91ap-225,
    0x1.f152bf9f10e9p-229, 0x1.8ddbcc7f40ba6p-232, 0x1.3e497065cd61fp-235, 0x1.fd424d6faf031p-239,
    0x1.97683df2f268dp-242, 0x1.45ecfe5bf520bp-245, 0x1.04bd984990e6fp-248, 0x1.a12f5a0f4e3e5p-252,
    0x1.4dbf7b3f71cb7p-255, 0x1.0aff95cc5b092p-258, 0x1.ab328946f80eap-262, 0x1.55c2076bf9a55p-265,
    0x1.116805effaeaap-268, 0x1.b5733cb32b111p-272, 0x1.5df5ca28ef40dp-275, 0x1.17f7d4ed8c33ep-278,
    0x1.bff2ee48e053p-282, 0x1.665bf1d3e6a8dp-285, 0x1.1eaff4a98553dp-288, 0x1.cab3210f3bb95p-292,
    0x1.6ef5b40c2fc77p-295, 0x1.25915cd68c9f9p-298, 0x1.d5b561574765bp-302, 0x1.77c44ddf6c516p-305,
    0x1.2c9d0b1923745p-308, 0x1.e0fb44f50586ep-312, 0x1.80c903f7379f2p-315, 0x1.33d4032c2c7f5p-318,
    0x1.ec866b79e0cbap-322, 0x1.8a0522c7e7095p-325, 0x1.3b374f06526dep-328, 0x1.f8587e7083e3p-332,
    0x1.9379fec069826p-335, 0x1.42c7ff0054685p-338, 0x1.023998cd10537p-341, 0x1.9d28f47b4d525p-345,
    0x1.4a8729fc3ddb7p-348, 0x1.086c219697e2cp-351, 0x1.a71368f0f3047p-355, 0x1.5275ed8d8f36cp-358,
    0x1.0ec4be0ad8f89p-361, 0x1.b13ac9aaf4c0fp-365, 0x1.5a956e225d672p-368, 0x1.1544581b7dec2p-371,
};

// Long.signum(value) & 3.
int signumIndex(std::int64_t value) {
    return value > 0 ? 1 : value < 0 ? 3 : 0;
}

std::int64_t wideNeg(std::int64_t wide) {
    return static_cast<std::int64_t>((static_cast<std::uint64_t>(wide) ^ static_cast<std::uint64_t>(-0x100)) + 0x100u);
}

std::int64_t div10(std::int64_t significand, std::int64_t pow10) {
    return significand >= 0 ? shiftRight(significand / (pow10 >> 1) + 1, 1)
                            : shiftRight((significand + 1) / (pow10 >> 1), 1);
}

std::int64_t composeFitting(std::int64_t significand, int rank, int targetRank) {
    if (significand == 0) {
        return targetRank;
    }

    // The trailing zeros in chunks of 8, 4 and 2 first, then one by one as QD strips them. A chunk goes only when the
    // loop of QD would strip all its zeros too (they are zeros, and the rank stays at least the target), and the loop
    // ends where that of QD ends: the same significand and rank with about 4 divisions instead of up to 16 (123.45
    // comes here as 1234500000000000 at the rank 141, 11 zeros). A significand with less than 2 zeros skips the chunks
    // with one check: a sum like 123.45000000000002 has none.
    if (rank - targetRank >= 2 && significand % 100 == 0) {
        if (rank - targetRank >= 8 && significand % 100000000 == 0) {
            significand /= 100000000;
            rank -= 8;
        }

        if (rank - targetRank >= 4 && significand % 10000 == 0) {
            significand /= 10000;
            rank -= 4;
        }

        if (rank - targetRank >= 2 && significand % 100 == 0) {
            significand /= 100;
            rank -= 2;
        }
    }

    while (rank > targetRank && significand % 10 == 0) {
        significand /= 10;
        rank--;
    }

    while (rank < targetRank && MIN_SIGNIFICAND / 10 <= significand && significand <= MAX_SIGNIFICAND / 10) {
        significand *= 10;
        rank++;
    }

    if (rank == WIDE_BIAS + 1 && targetRank == WIDE_BIAS && MIN_SIGNIFICAND / 10 <= significand &&
        significand <= MAX_SIGNIFICAND / 10) {
        significand *= 10;
        rank++;
    }

    return shiftLeft(significand, 8) | rank;
}

std::int64_t composeNonFitting(std::int64_t significand, int rank, int targetRank) {
    if (rank <= 0) {
        return NF_WIDE[signumIndex(significand)];
    }

    if (rank > 255 + EXACT_LONG_POWERS) {
        return targetRank;
    }

    int reduction;

    if (MIN_SIGNIFICAND <= significand && significand <= MAX_SIGNIFICAND) {
        reduction = 0;
    } else if (MIN_SIGNIFICAND * 10 - 5 <= significand && significand < MAX_SIGNIFICAND * 10 + 5) {
        reduction = 1;
    } else if (MIN_SIGNIFICAND * 100 - 50 <= significand && significand < MAX_SIGNIFICAND * 100 + 50) {
        reduction = 2;
    } else {
        reduction = 3;
    }

    if (rank <= reduction) {
        return NF_WIDE[signumIndex(significand)];
    }

    reduction = reduction > rank - 255 ? reduction : rank - 255;

    if (reduction > 0) {
        significand = div10(significand, LONG_POWERS[reduction]);
        rank -= reduction;
    }

    return composeFitting(significand, rank, targetRank);
}

std::int64_t composeWideLong(std::int64_t value) {
    return MIN_SIGNIFICAND <= value && value <= MAX_SIGNIFICAND ? shiftLeft(value, 8) | WIDE_BIAS
                                                                : composeNonFitting(value, WIDE_BIAS, WIDE_BIAS);
}

// The table must fall: the rank of findRank() is then the only one whose bound is at least the value while the bound of
// the next rank is not.
constexpr bool fallsStrictly(const double (&table)[256]) {
    for (int rank = 1; rank < 256; rank++) {
        if (!(table[rank] < table[rank - 1])) {
            return false;
        }
    }

    return true;
}

static_assert(fallsStrictly(WIDE_MAX_DOUBLES), "WIDE_MAX_DOUBLES must fall strictly");

// findRank of WideDecimal (a binary search over the 256 ranks): the largest rank whose MAX_DOUBLES is at least the
// value. The search costs 8 dependent loads and comparisons, and its last branches are random for prices of a few
// magnitudes. The binary exponent of the value gives the rank within one instead, and the comparisons with the same
// table move it to the rank that meets the condition, which is unique since the table falls: so the rank is that of
// QD for any value, and the estimate decides only how many comparisons it takes (one or two).
int findRank(double value) {
    std::uint64_t bits = 0;
    std::memcpy(&bits, &value, sizeof(bits));

    // The value (positive, or the infinity) is at least 2 ^ exponent, and MAX_DOUBLES[rank] is about
    // 2 ^ 51 * 10 ^ (128 - rank): so the rank is about 128 + (51 - exponent) * log10(2). 1233 / 4096 is log10(2) to
    // 4 digits, and the bias of 400 * 4096 keeps the shifted number non-negative for every exponent.
    const int exponent = static_cast<int>(bits >> 52) - 1023;
    int rank = 128 + (((51 - exponent) * 1233 + 400 * 4096) >> 12) - 400;
    rank = rank < 0 ? 0 : rank > 255 ? 255 : rank;

    while (rank < 255 && value <= WIDE_MAX_DOUBLES[rank + 1]) {
        rank++;
    }

    while (rank > 0 && value > WIDE_MAX_DOUBLES[rank]) {
        rank--;
    }

    return rank;
}

std::int64_t composeNonNegative(double value, int targetRank) {
    const int rank = findRank(value);

    if (rank <= 0) {
        return WIDE_POSITIVE_INFINITY;
    }

    const double scaled = value * WIDE_DIVISORS[rank];
    const std::int64_t significand = javaLong(scaled + 0.5);
    return composeFitting(significand, rank, targetRank);
}

// ========== Decimal ==========

constexpr int STD_SHIFT = 4;
constexpr int EXTRA_SHIFT = 7;
constexpr std::int32_t STD_MASK = 0x0F;
constexpr std::int32_t EXTRA_MASK = 0x7F;
constexpr std::int32_t M128_FLAG = 0x60;
constexpr int UNITY_POWER = 9;
constexpr int MAX_STD_POWER = 15;
constexpr int MAX_EXTRA_POWER = 17;

constexpr std::int32_t DECIMAL_NAN = 0;
constexpr std::int32_t DECIMAL_POSITIVE_INFINITY = 0x10;
constexpr std::int32_t DECIMAL_ZERO = 0x01;

// (MAX_EXTRA_MANTISSA + 0.499) / 128.0 and 5e-8.
constexpr double MAX_M128_VALUE = 0x1.fffffeff7ced9p16;
constexpr double ULP_128 = 0x1.ad7f29abcaf48p-25;

// EXTRA_DIVISORS of Decimal, by the bits 4 to 6 of a decimal whose power is 0.
constexpr std::int32_t EXTRA_DIVISORS[] = {-1, -1, 10000000, 100000000, 0, 0, 128, -1};

// MULTIPLIERS, DIVISORS and MAX_VALUES of Decimal, by power: the exact doubles of QD.
constexpr double DECIMAL_MULTIPLIERS[MAX_EXTRA_POWER + 1] = {
    INF, 0x1.7d784p26, 0x1.312dp23, 0x1.e848p19,
    0x1.86ap16, 0x1.388p13, 0x1.f4p9, 0x1.9p6,
    0x1.4p3, 0x1.0p0, 0x1.999999999999ap-4, 0x1.47ae147ae147bp-7,
    0x1.0624dd2f1a9fcp-10, 0x1.a36e2eb1c432dp-14, 0x1.4f8b588e368f1p-17, 0x1.0c6f7a0b5ed8dp-20,
    0x1.ad7f29abcaf48p-24, 0x1.5798ee2308c3ap-27,
};

constexpr double DECIMAL_DIVISORS[MAX_EXTRA_POWER + 1] = {
    0x0p+0, 0x1.5798ee2308c3ap-27, 0x1.ad7f29abcaf48p-24, 0x1.0c6f7a0b5ed8dp-20,
    0x1.4f8b588e368f1p-17, 0x1.a36e2eb1c432dp-14, 0x1.0624dd2f1a9fcp-10, 0x1.47ae147ae147bp-7,
    0x1.999999999999ap-4, 0x1.0p0, 0x1.4p3, 0x1.9p6,
    0x1.f4p9, 0x1.388p13, 0x1.86ap16, 0x1.e848p19,
    0x1.312dp23, 0x1.7d784p26,
};

constexpr double DECIMAL_MAX_VALUES[MAX_EXTRA_POWER + 1] = {
    INF, 0x1.7d783fe81c47p53, 0x1.312cffece36cp50, 0x1.e847ffe16bep46,
    0x1.869fffe7898p43, 0x1.387fffec6ep40, 0x1.f3ffffe0bp36, 0x1.8fffffe6f3333p33,
    0x1.3fffffebf5c29p30, 0x1.ffffffdfef9dbp26, 0x1.9999997ff2e49p23, 0x1.47ae14665bea1p20,
    0x1.0624dd1eafee7p17, 0x1.a36e2e977fe3fp13, 0x1.4f8b5879331ccp10, 0x1.0c6f79fa8f4a3p7,
    0x1.ad7f28d49d6c3p0, 0x1.5798ed76e4569p-3,
};

// SHIFT[decimal & EXTRA_MASK] of Decimal.
int decimalShift(std::int32_t decimal) {
    const std::int32_t flag = decimal & EXTRA_MASK;
    return (flag & STD_MASK) != 0 || EXTRA_DIVISORS[flag >> STD_SHIFT] < 0 ? STD_SHIFT : EXTRA_SHIFT;
}

std::int32_t decimalNeg(std::int32_t decimal) {
    const std::uint32_t negator = 1u << decimalShift(decimal);
    return static_cast<std::int32_t>((static_cast<std::uint32_t>(decimal) ^ (0u - negator)) + negator);
}

double toDoubleInternal(std::int32_t mantissa, int power) {
    return power <= UNITY_POWER ? mantissa * DECIMAL_MULTIPLIERS[power] : mantissa / DECIMAL_DIVISORS[power];
}

std::int32_t canonicalizeRegularDecimal(std::int32_t mantissa, int power) {
    if (mantissa % 10000 == 0 && power > 4) {
        mantissa /= 10000;
        power -= 4;
    }

    if (mantissa % 100 == 0 && power > 2) {
        mantissa /= 100;
        power -= 2;
    }

    if (mantissa % 10 == 0 && power > 1) {
        mantissa /= 10;
        power--;

        if (mantissa % 10 == 0 && power > 1) {
            mantissa /= 10;
            power--;
        }
    }

    if (power > MAX_STD_POWER) {
        return static_cast<std::int32_t>((static_cast<std::uint32_t>(mantissa) << EXTRA_SHIFT) |
                                         (static_cast<std::uint32_t>(power - MAX_STD_POWER + 1) << STD_SHIFT));
    }

    return static_cast<std::int32_t>((static_cast<std::uint32_t>(mantissa) << STD_SHIFT) |
                                     static_cast<std::uint32_t>(power));
}

std::int32_t composeNonNegativeInternal(double value) {
    int power = MAX_EXTRA_POWER;

    while (value > DECIMAL_MAX_VALUES[power]) {
        power--;
    }

    // Infinity: the power is 0, DIVISORS[0] is 0, infinity * 0 is NaN and (int) (NaN + 0.5) is 0.
    const double scaled = value * DECIMAL_DIVISORS[power];
    const std::int32_t mantissa = javaInt(scaled + 0.5);

    if (mantissa == 0) {
        return power == 0 ? DECIMAL_POSITIVE_INFINITY : DECIMAL_ZERO;
    }

    // Whether the mantissa and the power are the number exactly, else whether 128ths are closer.
    const double error = toDoubleInternal(mantissa, power) - value;

    if (error != 0 && value < MAX_M128_VALUE) {
        const double scaled128 = value * 128;
        const std::int32_t m128 = javaInt(scaled128 + 0.5);

        if (absolute(m128 / 128.0 - value) < absolute(error) - ULP_128) {
            return static_cast<std::int32_t>((static_cast<std::uint32_t>(m128) << EXTRA_SHIFT) |
                                             static_cast<std::uint32_t>(M128_FLAG));
        }
    }

    return canonicalizeRegularDecimal(mantissa, power);
}

// Decimal.toDouble(int). A divisor of 0 gives an infinity or NaN, as the int divided as a double does in Java.
double decimalToDouble(std::int32_t decimal) {
    const int power = decimal & STD_MASK;

    if (power == 0) {
        // The extra precision and the special values.
        const std::int32_t divisor = EXTRA_DIVISORS[shiftRight(decimal, STD_SHIFT) & 0x07];

        if (divisor >= 0) {
            return static_cast<double>(shiftRight(decimal, EXTRA_SHIFT)) / divisor;
        }
    }

    return toDoubleInternal(static_cast<std::int32_t>(shiftRight(decimal, STD_SHIFT)), power);
}

} // namespace

std::int64_t composeWide(double value) {
    const std::int64_t integer = javaLong(value);

    // value == (long) value of Java: the long is widened to a double for the comparison.
    if (value == static_cast<double>(integer)) {
        return composeWideLong(integer);
    }

    return value >= 0 ? composeNonNegative(value, WIDE_BIAS)
           : value < 0 ? wideNeg(composeNonNegative(-value, WIDE_BIAS))
                       : WIDE_NAN;
}

std::int32_t composeDecimal(double value) {
    return value >= 0  ? composeNonNegativeInternal(value)
           : value < 0 ? decimalNeg(composeNonNegativeInternal(-value))
                       : DECIMAL_NAN;
}

std::int32_t decimalToShares(std::int32_t decimal) {
    return composeDecimal(decimalToDouble(decimal) / 1000.0);
}

} // namespace dxfg::tape::decimal

// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

#ifndef DXFG_TAPE_DECIMAL_HPP
#define DXFG_TAPE_DECIMAL_HPP

#include <cstdint>

/// The decimal values of QD from a double, rounded bit for bit as QD rounds them (dxfg_v4_tape_writer_set_double()):
/// a port of WideDecimal.composeWide(double) (com.devexperts.util) and Decimal.compose(double)
/// (com.devexperts.qd.util) of QD 3.359 (decimal.cpp says what to do when QD changes them). Java's semantics are kept
/// explicitly: the casts of a double to a long or an int saturate and take NaN to 0, the integer arithmetic wraps, and
/// the tables are the doubles of QD.
namespace dxfg::tape::decimal {

/// WideDecimal.composeWide(double): the raw WideDecimal of the double. NaN is 0 (WideDecimal.NaN), the infinities are
/// 0x100 and -0x100.
std::int64_t composeWide(double value);

/// Decimal.compose(double): the packed Decimal of the double. NaN is 0 (Decimal.NaN), the infinities are 0x10 and
/// 0xFFFFFFF0.
std::int32_t composeDecimal(double value);

/// Decimal.compose(Decimal.toDouble(decimal) / 1000.0): a DECIMAL field Shares of the record Profile as QD writes it
/// in the binary format (the FLD_DECIMAL_TO_SHARES conversion of BinaryRecordDesc, which takes the field on the wire
/// for thousands of shares).
std::int32_t decimalToShares(std::int32_t decimal);

} // namespace dxfg::tape::decimal

#endif // DXFG_TAPE_DECIMAL_HPP

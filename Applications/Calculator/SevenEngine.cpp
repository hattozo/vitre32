// SPDX-License-Identifier: BSD-2-Clause
#include "SevenEngine.h"

#include <algorithm>
#include <cmath>

namespace Vitre {

static std::uint64_t MaskOf(int bits) { return bits >= 64 ? ~std::uint64_t(0) : (std::uint64_t(1) << bits) - 1; }

std::int64_t FitInto(std::int64_t value, int bits)
{
    if (bits >= 64)
        return value;
    auto part = std::uint64_t(value) & MaskOf(bits);
    if (part >> (bits - 1))
        part |= ~MaskOf(bits);
    return std::int64_t(part);
}

std::int64_t Rotate(std::int64_t value, int bits, bool toLeft)
{
    auto const part = std::uint64_t(value) & MaskOf(bits);
    return FitInto(std::int64_t(toLeft ? part << 1 | part >> (bits - 1) : part >> 1 | part << (bits - 1)), bits);
}

std::string InBase(std::int64_t value, int base, int bits)
{
    if (base == 10)
        return std::to_string(value);
    auto rest = std::uint64_t(value) & MaskOf(bits);
    std::string text;
    do {
        text += "0123456789ABCDEF"[rest % unsigned(base)];
        rest /= unsigned(base);
    } while (rest != 0);
    std::ranges::reverse(text);
    return text;
}

std::optional<std::int64_t> FromBase(std::string const& text, int base, int bits)
{
    if (text.empty())
        return {};
    std::uint64_t value = 0;
    // What a sign makes negative has one more.
    auto const largest = base == 10 ? MaskOf(bits - 1) : MaskOf(bits);
    std::size_t i = base == 10 && text.front() == '-' ? 1 : 0;
    bool const isNegative = i == 1;
    if (i == text.size())
        return {};
    for (; i < text.size(); ++i) {
        char const c = text[i];
        int const digit = c >= '0' && c <= '9' ? c - '0' : c >= 'A' && c <= 'F' ? c - 'A' + 10 : c >= 'a' && c <= 'f' ? c - 'a' + 10 : 99;
        if (digit >= base || value > (largest + isNegative - unsigned(digit)) / unsigned(base))
            return {};
        value = value * unsigned(base) + unsigned(digit);
    }
    return FitInto(std::int64_t(isNegative ? 0 - value : value), bits);
}

static std::optional<Number> Good(Number value) { return std::isfinite(value) ? std::optional(value) : std::nullopt; }

std::optional<Number> ComputeReal(Number a, Binary operation, Number b)
{
    switch (operation) {
    case Binary::Add:
    case Binary::Subtract: {
        auto const result = operation == Binary::Add ? a + b : a - b;
        // 0.3 - 0.1 - 0.2 is nothing, and not what is left of rounding.
        return Good(std::abs(result) < std::max(std::abs(a), std::abs(b)) * 1e-18L ? 0 : result);
    }
    case Binary::Multiply:
        return Good(a * b);
    case Binary::Divide:
        return b == 0 ? std::nullopt : Good(a / b);
    case Binary::Power:
        return Good(std::powl(a, b));
    case Binary::Root:
        if (b == 0)
            return {};
        // Odd roots of negative numbers exist, too.
        if (a < 0 && std::fmodl(b, 2) != 0 && b == std::floor(b))
            return Good(-std::powl(-a, 1 / b));
        return Good(std::powl(a, 1 / b));
    case Binary::Modulo:
        return b == 0 ? std::nullopt : Good(std::fmodl(a, b));
    default:
        break;
    }
    return {};
}

std::optional<std::int64_t> ComputeWhole(std::int64_t a, Binary operation, std::int64_t b, int bits)
{
    auto const x = std::uint64_t(a);
    auto const y = std::uint64_t(b);
    auto const fit = [bits](std::uint64_t value) { return FitInto(std::int64_t(value), bits); };
    switch (operation) {
    case Binary::Add:
        return fit(x + y);
    case Binary::Subtract:
        return fit(x - y);
    case Binary::Multiply:
        return fit(x * y);
    case Binary::Divide:
        // The smallest number has no positive counterpart.
        return b == 0 ? std::nullopt : std::optional(b == -1 ? fit(0 - x) : a / b);
    case Binary::Modulo:
        return b == 0 ? std::nullopt : std::optional(b == -1 ? 0 : a % b);
    case Binary::And:
        return fit(x & y);
    case Binary::Or:
        return fit(x | y);
    case Binary::Xor:
        return fit(x ^ y);
    case Binary::ShiftLeft:
        return b < 0 ? std::nullopt : std::optional(b >= bits ? 0 : fit(x << b));
    case Binary::ShiftRight:
        return b < 0 ? std::nullopt : std::optional(a >> std::min<std::int64_t>(b, 63));
    default:
        break;
    }
    return {};
}

Statistics Summarize(std::span<Number const> values)
{
    Statistics all;
    for (auto const value : values) {
        ++all.count;
        all.sum += value;
        all.squares += value * value;
    }
    return all;
}

std::optional<Number> Statistics::Mean() const { return count ? Good(sum / count) : std::nullopt; }
std::optional<Number> Statistics::MeanOfSquares() const { return count ? Good(squares / count) : std::nullopt; }
std::optional<Number> Statistics::Deviation(bool ofSample) const
{
    int const divisor = count - ofSample;
    return divisor > 0 ? Good(std::sqrtl(std::max(Number(0), squares - sum * sum / count) / divisor)) : std::nullopt;
}

std::span<UnitKind const> UnitKinds()
{
    static constexpr Number pi = 3.14159265358979323846264L;
    static constexpr Number foot = 0.3048L;
    static constexpr Number mile = 1609.344L;
    static constexpr Number pound = 0.45359237L;
    static constexpr Number gallon = 3.785411784e-3L;
    static constexpr Number british = 4.54609e-3L;
    static constexpr Number btu = 1055.05585262L;
    static std::vector<UnitKind> const s_kinds {
        { "Angle", { { "Degree", pi / 180 }, { "Gradian", pi / 200 }, { "Radian", 1 } } },
        { "Area", { { "Acres", 4046.8564224L }, { "Hectares", 10000 }, { "Square centimeter", 1e-4L }, { "Square feet", foot * foot }, { "Square inch", 0.0254L * 0.0254L }, { "Square kilometer", 1e6L }, { "Square meters", 1 }, { "Square mile", mile * mile }, { "Square millimeter", 1e-6L }, { "Square yard", 9 * foot * foot } } },
        { "Energy", { { "British thermal unit", btu }, { "Calorie", 4.1868L }, { "Electron-volts", 1.602176634e-19L }, { "Foot-pound", 1.3558179483314004L }, { "Joule", 1 }, { "Kilocalorie", 4186.8L }, { "Kilojoule", 1000 } } },
        { "Length", { { "Angstrom", 1e-10L }, { "Centimeters", 0.01L }, { "Chain", 20.1168L }, { "Fathom", 1.8288L }, { "Feet", foot }, { "Hand", 0.1016L }, { "Inch", 0.0254L }, { "Kilometers", 1000 }, { "Link", 0.201168L }, { "Meter", 1 }, { "Microns", 1e-6L }, { "Mile", mile }, { "Millimeters", 1e-3L }, { "Nanometers", 1e-9L }, { "Nautical miles", 1852 }, { "PICA", 0.0254L / 6 }, { "Rods", 5.0292L }, { "Span", 0.2286L }, { "Yard", 3 * foot } } },
        { "Power", { { "BTU/minute", btu / 60 }, { "Foot-pound/minute", 1.3558179483314004L / 60 }, { "Horsepower", 745.69987158227022L }, { "Kilowatt", 1000 }, { "Watt", 1 } } },
        { "Pressure", { { "Atmosphere", 101325 }, { "Bar", 100000 }, { "Kilo Pascal", 1000 }, { "Millimeter of mercury", 133.322387415L }, { "Pascal", 1 }, { "Pound per square inch (PSI)", 6894.757293168361L } } },
        { "Temperature", { { "Degrees Celsius", 1, 273.15L }, { "Degrees Fahrenheit", 5 / 9.0L, 459.67L }, { "Kelvin", 1 } } },
        { "Time", { { "Day", 86400 }, { "Hour", 3600 }, { "Microsecond", 1e-6L }, { "Millisecond", 1e-3L }, { "Minute", 60 }, { "Second", 1 }, { "Week", 604800 } } },
        { "Velocity", { { "Centimeters per second", 0.01L }, { "Feet per second", foot }, { "Kilometers per hour", 1 / 3.6L }, { "Knots", 1852 / 3600.0L }, { "Mach (at std. atm.)", 340.29L }, { "Meters per second", 1 }, { "Miles per hour", mile / 3600 } } },
        { "Volume", { { "Cubic centimeter", 1e-6L }, { "Cubic feet", foot * foot * foot }, { "Cubic inch", 0.0254L * 0.0254L * 0.0254L }, { "Cubic meter", 1 }, { "Cubic yard", 27 * foot * foot * foot }, { "Fluid ounce (UK)", british / 160 }, { "Fluid ounce (US)", gallon / 128 }, { "Gallon (UK)", british }, { "Gallon (US)", gallon }, { "Liter", 1e-3L }, { "Pint (UK)", british / 8 }, { "Pint (US)", gallon / 8 }, { "Quart (UK)", british / 4 }, { "Quart (US)", gallon / 4 } } },
        { "Weight/Mass", { { "Carat", 2e-4L }, { "Centigram", 1e-5L }, { "Decigram", 1e-4L }, { "Dekagram", 0.01L }, { "Gram", 1e-3L }, { "Hectogram", 0.1L }, { "Kilogram", 1 }, { "Long ton", 2240 * pound }, { "Milligram", 1e-6L }, { "Ounce", pound / 16 }, { "Pound", pound }, { "Short ton", 2000 * pound }, { "Stone", 14 * pound }, { "Tonne", 1000 } } },
    };
    return s_kinds;
}

Number Convert(Number value, Unit const& from, Unit const& to) { return (value + from.offset) * from.factor / to.factor - to.offset; }

// The rate over all payments, and what one paid each time is worth now
static std::optional<std::pair<Number, Number>> Factors(Loan const& loan)
{
    if (!(loan.payments > 0) || !(loan.rate > -1))
        return {};
    if (loan.rate == 0)
        return std::pair(Number(1), loan.payments);
    auto const growth = std::powl(1 + loan.rate, loan.payments);
    if (!std::isfinite(growth) || growth == 0)
        return {};
    return std::pair(growth, (1 - 1 / growth) / loan.rate);
}

std::optional<Number> PaymentOf(Loan const& loan)
{
    auto const factors = Factors(loan);
    return factors ? Good((loan.present - loan.later / factors->first) / factors->second) : std::nullopt;
}
std::optional<Number> PresentOf(Loan const& loan, Number payment)
{
    auto const factors = Factors(loan);
    return factors ? Good(payment * factors->second + loan.later / factors->first) : std::nullopt;
}
std::optional<Number> LaterOf(Loan const& loan, Number payment)
{
    auto const factors = Factors(loan);
    return factors ? Good((loan.present - payment * factors->second) * factors->first) : std::nullopt;
}
std::optional<Number> CountOf(Loan const& loan, Number payment)
{
    if (loan.rate == 0)
        return payment > 0 ? Good((loan.present - loan.later) / payment) : std::nullopt;
    auto const above = payment - loan.later * loan.rate;
    auto const below = payment - loan.present * loan.rate;
    if (!(above > 0) || !(below > 0)) // It never ends.
        return {};
    return Good(std::logl(above / below) / std::log1pl(loan.rate));
}

}

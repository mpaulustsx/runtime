// Config number expressions with malformed or over-long hex constants.
class ui_test_HexEmpty
{
    type = 0;
    idc = 5;
    x = "0x";
    y = "0x10 + 0x0A";
    w = "0X1f";
    h = "0x + 1";
};
class ui_test_HexLong
{
    type = 0;
    idc = 6;
    w = "0xFFFFFFFFFFFFFFFFFFFFFF";
};

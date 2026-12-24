// Table 11-1: += takes integral, real or shortreal operands, not strings.
module top;
  real r;
  int i;
  string s;
  initial begin
    r = 7.0;
    i = 7;
    s = "ab";
    i %= 4;
    i |= 8;
    i <<= 1;
    i = i ** 2;
    s += "c";
    $display("r=%4.2f i=%0d s=%s", r, i, s);
  end
endmodule

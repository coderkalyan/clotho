// 11.4.1: **= is not one of the assignment operators.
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
    i **= 2;
    s = {s, "c"};
    $display("r=%4.2f i=%0d s=%s", r, i, s);
  end
endmodule

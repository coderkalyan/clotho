// 6.11 Table 6-8, 6.9: the width of each integer type.
module top;
  byte     y;
  shortint s;
  int      i;
  longint  l;
  integer  n;
  time     t;
  bit      b;
  logic    c;
  reg      r;
  initial begin
    y = '1; s = '1; i = '1; l = '1; n = '1; t = '1; b = '1; c = '1; r = '1;
    $display("byte %b", y);
    $display("shortint %h", s);
    $display("int %h", i);
    $display("longint %h", l);
    $display("integer %h", n);
    $display("time %h", t);
    $display("bit %b", b);
    $display("logic %b", c);
    $display("reg %b", r);
  end
endmodule

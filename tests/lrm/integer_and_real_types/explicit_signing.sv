// 6.11.3: signed and unsigned override the default signing of a type.
module top;
  byte     unsigned     y;
  shortint unsigned     s;
  int      unsigned     i;
  longint  unsigned     l;
  int      signed       k;
  bit      signed [7:0] b;
  logic    signed [7:0] c;
  reg      signed [7:0] r;
  initial begin
    y = '1; s = '1; i = '1; l = '1; k = '1; b = '1; c = '1; r = '1;
    $display("byte unsigned %0d", y);
    $display("shortint unsigned %0d", s);
    $display("int unsigned %0d", i);
    $display("longint unsigned %0d", l);
    $display("int signed %0d", k);
    $display("bit signed %0d", b);
    $display("logic signed %0d", c);
    $display("reg signed %0d", r);
  end
endmodule

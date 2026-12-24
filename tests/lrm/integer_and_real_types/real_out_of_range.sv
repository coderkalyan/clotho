// 6.12.1, 10.7: a finite real too large for its target is rounded exactly, and
// the low bits of that integer are kept.
module top;
  real         r;
  byte         b;
  int          i;
  longint      l;
  logic [63:0] u;
  initial begin
    r = 300.0;
    b = r;
    $display("byte %0d", b);
    r = 5.0e9;
    i = r;
    $display("int %0d", i);
    r = -1.0e19;
    l = r;
    $display("longint %0d", l);
    r = 1.0e20;
    u = r;
    $display("64 bits %0d", u);
  end
endmodule

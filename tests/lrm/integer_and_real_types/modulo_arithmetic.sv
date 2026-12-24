// 6.9.1: an n-bit vector obeys arithmetic modulo 2^n.
module top;
  logic        [3:0] u;
  logic signed [3:0] s;
  int                i;
  longint            l;
  initial begin
    u = 4'd15;
    u = u + 4'd1;
    $display("unsigned up %0d", u);
    u = u - 4'd1;
    $display("unsigned down %0d", u);
    s = 4'sd7;
    s = s + 4'sd1;
    $display("signed %0d", s);
    i = 32'sh7fff_ffff;
    i = i + 1;
    $display("int %0d", i);
    l = 64'sh7fff_ffff_ffff_ffff;
    l = l + 1;
    $display("longint %0d", l);
  end
endmodule

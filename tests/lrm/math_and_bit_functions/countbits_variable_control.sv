// 20.9: control bits may be variables; a value two of them share counts once.
// The vector has one 0, two 1s, four xs, eight zs.
module top;
  logic [14:0] v;
  logic c, d;
  initial begin
    v = 15'b0_11_xxxx_zzzzzzzz;
    c = 1'b0;
    $display("0 %0d", $countbits(v, c));
    c = 1'b1;
    d = 1'b1;
    $display("1 1 %0d", $countbits(v, c, d));
    c = 1'bx;
    d = 1'bx;
    $display("x x %0d", $countbits(v, c, d));
    d = 1'bz;
    $display("x z %0d", $countbits(v, c, d));
  end
endmodule

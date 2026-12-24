// 20.9: a value that a literal and a variable control bit share counts once.
// The vector has one 0, two 1s, four xs, eight zs.
module top;
  logic [14:0] v;
  logic c;
  initial begin
    v = 15'b0_11_xxxx_zzzzzzzz;
    c = 1'b1;
    $display("c=1: %0d %0d", $countbits(v, c, '1), $countbits(v, '0, c));
    c = 1'b0;
    $display("c=0: %0d %0d", $countbits(v, c, '1), $countbits(v, '0, c));
    c = 1'bx;
    $display("c=x: %0d", $countbits(v, 'x, c));
  end
endmodule

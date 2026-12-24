// 20.9: $countbits counts the bits matching any control bit; a repeated
// control bit counts once. The vector has one 0, two 1s, four xs, eight zs.
module top;
  logic [14:0] v;
  initial begin
    v = 15'b0_11_xxxx_zzzzzzzz;
    $display("0 %0d", $countbits(v, '0));
    $display("1 %0d", $countbits(v, '1));
    $display("x %0d", $countbits(v, 'x));
    $display("z %0d", $countbits(v, 'z));
    $display("1 0 %0d", $countbits(v, '1, '0));
    $display("x z %0d", $countbits(v, 'x, 'z));
    $display("0 1 x z %0d", $countbits(v, '0, '1, 'x, 'z));
    $display("1 1 %0d", $countbits(v, '1, '1));
    $display("x 1 x %0d", $countbits(v, 'x, '1, 'x));
  end
endmodule

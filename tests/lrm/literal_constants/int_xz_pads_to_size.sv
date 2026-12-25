// 5.7.1: a leftmost x or z bit pads the literal with x or z up to its size; an x
// or z elsewhere does not.
module t;
  initial begin
    $display("bx0 %b", 8'bx0);
    $display("bz1 %b", 8'bz1);
    $display("oz1 %b", 9'oz1);
    $display("hx3 %b", 12'hx3);
    $display("b1x %b", 8'b1x);
    $display("o0x %b", 9'o0x);
  end
endmodule

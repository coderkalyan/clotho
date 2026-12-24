// 11.3.3, 11.4.3.1: the minus before a based literal is an operator on it. The
// literal keeps its own sign: -4'd12 is unsigned, and 4'sd12 is already -4.
module test;
  initial begin
    $display("-4'd12 / 3 = %0d", -4'd12 / 32'sd3);
    $display("-4'sd12 / 3 = %0d", -4'sd12 / 32'sd3);
  end
endmodule

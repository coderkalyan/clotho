// 11.4.3: the result is x even where every value of the unknown bits would
// give the same result. For x ** 0 this is a ruling: the x rule of 11.4.3 comes
// before its rule that a zero exponent gives 1.
module test;
  logic [3:0] zero = 4'd0, one = 4'd1, x = 4'b00x1;
  initial begin
    $display("0 * x = %b", zero * x);
    $display("0 / x = %b", zero / x);
    $display("x %% 1 = %b", x % one);
    $display("x - x = %b", x - x);
    $display("1 ** x = %b", one ** x);
    $display("x ** 0 = %b", x ** zero);
  end
endmodule

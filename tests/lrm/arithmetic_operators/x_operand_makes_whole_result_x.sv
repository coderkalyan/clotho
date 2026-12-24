// 11.4.3, 11.3.4: one x or z bit in an operand of an arithmetic operator makes
// the entire result x, including the bits below it and next to a 2-state
// operand. For unary plus this is a ruling: the x rule of 11.4.3 applies to it,
// although Table 11-6 calls +m the same as m.
module test;
  bit   [3:0] one = 4'd1, two = 4'd2;
  logic [3:0] x = 4'bx000, z = 4'bz000;
  initial begin
    $display("1 + x = %b", one + x);
    $display("1 + z = %b", one + z);
    $display("x - 1 = %b", x - one);
    $display("1 * x = %b", one * x);
    $display("x / 1 = %b", x / one);
    $display("1 %% x = %b", one % x);
    $display("x ** 1 = %b", x ** one);
    $display("2 ** x = %b", two ** x);
    $display("-x = %b", -x);
    $display("-z = %b", -z);
    $display("+x = %b", +x);
    $display("+z = %b", +z);
  end
endmodule

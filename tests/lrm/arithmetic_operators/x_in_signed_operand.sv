// 11.8.4, a ruling: "any nonlogical operation" means the arithmetic operators.
// Bitwise, reduction, shift, conditional and equality operators keep the x rules
// of their own clauses (11.4.5, 11.4.8 to 11.4.11) for signed operands too.
module test;
  logic signed [3:0] s = 4'sb1x00, mask = 4'sb1010, zero = 4'sb0000;
  logic sel = 1'b1;
  initial begin
    $display("s & 1010 = %b", s & mask);
    $display("|s = %b", |s);
    $display("s >>> 1 = %b", s >>> 1);
    $display("1 ? s : 0 = %b", sel ? s : zero);
    $display("s == 0 is %b", s == zero);
  end
endmodule

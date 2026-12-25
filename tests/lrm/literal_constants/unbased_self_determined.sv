// 5.7.1: in a self-determined context an unbased unsized literal is 1 bit wide.
// The right operand of a shift is self-determined (Table 11-21).
module t;
  initial begin
    $display("bits %0d", $bits('1));
    $display("shift %h", 8'h01 << '1);
  end
endmodule

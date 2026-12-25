// 11.4.5: the shorter operand is sign-extended if both operands are signed and
// zero-extended otherwise, for == and === alike.
module t;
  logic signed [3:0] s4 = -4'sd1;
  logic signed [7:0] s8 = -8'sd1;
  logic        [7:0] u8 = 8'hFF;
  initial begin
    $display("signed == signed: %b", s4 == s8);
    $display("signed == unsigned: %b", s4 == u8);
    $display("signed === signed: %b", s4 === s8);
    $display("signed === unsigned: %b", s4 === u8);
  end
endmodule

// 6.19.4: in an expression a variable or a member has the width of the base type.
module top;
  enum bit [1:0] {A, B, C, D} v;
  initial begin
    v = D;
    $display("variable sum %b", {v + 1'b1});
    $display("member sum %b", {D + 1'b1});
    $display("member concatenation %b", {B, C});
    $display("member bits %0d", $bits(B));
  end
endmodule

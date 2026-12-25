// 11.4.12: parentheses do not make an unsized constant a legal operand. This is
// a ruling: the ban covers an operand that is such a constant, not one that
// computes with it.
module t;
  logic [3:0] a = 4'h3;
  logic [7:0] r;
  initial begin
    r = {(5), a};
    $display("%h", r);
    r = {2{4'd5}};
    $display("%h", r);
  end
endmodule

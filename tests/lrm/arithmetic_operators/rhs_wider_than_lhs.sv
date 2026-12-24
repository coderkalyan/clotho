// 11.6.2, 10.7: a right-hand side wider than the left-hand side is evaluated
// at its own size and truncated only when assigned.
module test;
  logic [15:0] a = 16'h0200, b = 16'h0004;
  logic [7:0]  r;
  initial begin
    r = a / b;
    $display("0200 / 4 = %h", r);
  end
endmodule

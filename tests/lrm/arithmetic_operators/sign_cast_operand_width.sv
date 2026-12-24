// 11.7, 6.24.1: the operand of a sign cast has its own size; the context does
// not widen it, so the carry of a 4-bit sum is lost.
module test;
  logic [3:0] a = 4'd15, b = 4'd2;
  logic [7:0] r;
  initial begin
    r = $signed(a + b);
    $display("$signed(15 + 2) = %h", r);
    r = $unsigned(a + b);
    $display("$unsigned(15 + 2) = %h", r);
    r = signed'(a + b);
    $display("signed'(15 + 2) = %h", r);
    r = unsigned'(a + b);
    $display("unsigned'(15 + 2) = %h", r);
  end
endmodule

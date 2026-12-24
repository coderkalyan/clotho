// 16.12.8: both operands of implies are evaluated from the start of the attempt.
// The right operand does not wait for the left one to match, as the consequent
// of an implication does.
// Column k of A, B, C and D holds the values that the attempt from tick k reads.
// The left operand holds in attempts 0, 1 and 2, the right one only in attempt 0.
module implies_same_start;
  bit clk;
  int n;  // the current tick
  logic [0:4] A = 5'b11110;
  logic [0:4] B = 5'b11100;
  logic [0:4] C = 5'b10100;
  logic [0:4] D = 5'b11000;
  wire a = A[n], b = B[n-1], c = C[n], d = D[n-1];
  int pass, fail;

  always @(negedge clk) n <= n + 1;

  assert property (@(posedge clk) (a ##1 b) implies (c ##1 d)) pass++; else fail++;

  initial begin
    repeat (10) #5 clk = ~clk;
    $display("pass %0d fail %0d", pass, fail);
    $finish;
  end
endmodule

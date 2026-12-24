// 16.12.7: the consequent of |=> starts one tick after the antecedent's match
// ends.
// Column k of A, B and C holds the values that the attempt from tick k reads. The
// antecedent matches in attempts 1, 2 and 3; c is 0 only in attempt 2 of these.
module implication_nonoverlapped_start;
  bit clk;
  int n;  // the current tick
  logic [0:5] A = 6'b111100;
  logic [0:5] B = 6'b011100;
  logic [0:5] C = 6'b010100;
  wire a = A[n], b = B[n-1], c = C[n-2];
  int pass, fail;

  always @(negedge clk) n <= n + 1;

  assert property (@(posedge clk) a ##1 b |=> c) pass++; else fail++;

  initial begin
    repeat (12) #5 clk = ~clk;
    $display("pass %0d fail %0d", pass, fail);
    $finish;
  end
endmodule

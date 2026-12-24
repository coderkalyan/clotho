// 16.12.9: the consequent of #-# starts at the tick where the antecedent's match
// ends. An antecedent that starts to match but does not complete has no match.
// Column k of A, B and C holds the values that the attempt from tick k reads. The
// antecedent matches in attempts 1, 2 and 3; c is 0 only in attempt 2 of these.
module followed_by_overlapped_start;
  bit clk;
  int n;  // the current tick
  logic [0:4] A = 5'b11110;
  logic [0:4] B = 5'b01110;
  logic [0:4] C = 5'b01010;
  wire a = A[n], b = B[n-1], c = C[n-1];
  int pass, fail;

  always @(negedge clk) n <= n + 1;

  assert property (@(posedge clk) a ##1 b #-# c) pass++; else fail++;

  initial begin
    repeat (10) #5 clk = ~clk;
    $display("pass %0d fail %0d", pass, fail);
    $finish;
  end
endmodule

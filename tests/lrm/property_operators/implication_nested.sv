// 16.12.7: the consequent of |=> may itself be an implication, which starts one
// tick after the outer match and has its own consequent one tick later.
// Column k of A, B and C holds the values that the attempt from tick k reads.
// Attempt 2 has no match of b; attempt 4 has one but c is 0.
module implication_nested;
  bit clk;
  int n;  // the current tick
  logic [0:6] A = 7'b1111100;
  logic [0:6] B = 7'b1101100;
  logic [0:6] C = 7'b1101000;
  wire a = A[n], b = B[n-1], c = C[n-2];
  int pass, fail;

  always @(negedge clk) n <= n + 1;

  assert property (@(posedge clk) a |=> b |=> c) pass++; else fail++;

  initial begin
    repeat (14) #5 clk = ~clk;
    $display("pass %0d fail %0d", pass, fail);
    $finish;
  end
endmodule

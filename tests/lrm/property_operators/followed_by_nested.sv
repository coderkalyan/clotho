// 16.12.9: the consequent of #=# may itself be a followed-by, which starts one
// tick after the outer match and has its own consequent one tick later.
// Column k of A, B and C holds the values that the attempt from tick k reads.
// Attempts 0 and 3 pass; attempt 1 has c at 0, attempt 2 has b at 0.
module followed_by_nested;
  bit clk;
  int n;  // the current tick
  logic [0:5] A = 6'b111100;
  logic [0:5] B = 6'b110100;
  logic [0:5] C = 6'b100100;
  wire a = A[n], b = B[n-1], c = C[n-2];
  int pass, fail;

  always @(negedge clk) n <= n + 1;

  assert property (@(posedge clk) a #=# b #=# c) pass++; else fail++;

  initial begin
    repeat (12) #5 clk = ~clk;
    $display("pass %0d fail %0d", pass, fail);
    $finish;
  end
endmodule

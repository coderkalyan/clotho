// 16.12.9 with 16.7: the consequent of #-# starts at the end point of a match,
// and an empty match has no end point. It does not make the followed-by true.
// One result per tick: P for a pass, F for a fail.
module followed_by_overlapped_empty_match;
  bit clk;
  int n;  // the current tick
  logic [0:3] A = 4'b0011;
  logic [0:3] B = 4'b0101;
  wire a = A[n], b = B[n];
  string r;

  always @(negedge clk) n <= n + 1;

  assert property (@(posedge clk) a[*0:1] #-# b) r = {r, "P"}; else r = {r, "F"};

  initial begin
    repeat (8) #5 clk = ~clk;
    $display("%s", r);
    $finish;
  end
endmodule

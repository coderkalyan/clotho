// 16.12.9: the whole consequent has to hold at one match. The attempts from ticks
// 0, 3 and 6 have two matches each. In the first, b holds at one match and c at
// the other; in the second and third, both hold at one match. The other six have
// a at 0 and fail.
module followed_by_consequent_per_match;
  bit clk;
  int n;  // the current tick
  logic [0:8] A = 9'b100_100_100;
  logic [0:8] B = 9'b010_010_001;
  logic [0:8] C = 9'b001_010_001;
  wire a = A[n], b = B[n], c = C[n];
  int pass, fail;

  always @(negedge clk) n <= n + 1;

  assert property (@(posedge clk) a ##[1:2] 1'b1 #-# (b and c)) pass++; else fail++;

  initial begin
    repeat (18) #5 clk = ~clk;
    $display("pass %0d fail %0d", pass, fail);
    $finish;
  end
endmodule

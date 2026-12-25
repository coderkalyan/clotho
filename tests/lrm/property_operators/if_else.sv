// 16.12.6: an if-else has the result of the branch its condition selects; the
// other branch has no influence.
// One result per tick: P for a pass, F for a fail.
module if_else;
  bit clk;
  int n;  // the current tick
  logic [0:7] A = 8'b00001111;
  logic [0:7] B = 8'b00110011;
  logic [0:7] C = 8'b01010101;
  wire a = A[n], b = B[n], c = C[n];
  string r;

  always @(negedge clk) n <= n + 1;

  assert property (@(posedge clk) if (a) b else c) r = {r, "P"}; else r = {r, "F"};

  initial begin
    repeat (16) #5 clk = ~clk;
    $display("%s", r);
    $finish;
  end
endmodule

// 16.12, Table 16-3: implies binds tighter than if-else, so it belongs to the else
// branch.
// One result per tick: P for a pass, F for a fail. (if (a) b else c) implies d
// gives PPFPPPFP.
module precedence_else_implies;
  bit clk;
  int n;  // the current tick
  logic [0:7] A = 8'b00001111;
  logic [0:7] B = 8'b00000011;
  logic [0:7] C = 8'b00110000;
  logic [0:7] D = 8'b01010101;
  wire a = A[n], b = B[n], c = C[n], d = D[n];
  string r;

  always @(negedge clk) n <= n + 1;

  assert property (@(posedge clk) if (a) b else c implies d) r = {r, "P"}; else r = {r, "F"};

  initial begin
    repeat (16) #5 clk = ~clk;
    $display("%s", r);
    $finish;
  end
endmodule

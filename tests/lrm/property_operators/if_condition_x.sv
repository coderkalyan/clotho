// 16.12.6 with 16.6: a condition that is x or z is false and selects the else
// branch.
// One result per tick: P for a pass, F for a fail.
module if_condition_x;
  bit clk;
  int n;  // the current tick
  logic [0:3] U = 4'bxxzz;
  logic [0:3] B = 4'b1010;
  logic [0:3] C = 4'b0101;
  wire u = U[n], b = B[n], c = C[n];
  string r;

  always @(negedge clk) n <= n + 1;

  assert property (@(posedge clk) if (u) b else c) r = {r, "P"}; else r = {r, "F"};

  initial begin
    repeat (8) #5 clk = ~clk;
    $display("%s", r);
    $finish;
  end
endmodule

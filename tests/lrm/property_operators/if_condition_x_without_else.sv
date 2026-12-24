// 16.12.6 with 16.6: an if without else is true when its condition is x or z.
// One result per tick: P for a pass, F for a fail.
module if_condition_x_without_else;
  bit clk;
  int n;  // the current tick
  logic [0:3] U = 4'bxz01;
  wire u = U[n];
  logic b = 0;
  string r;

  always @(negedge clk) n <= n + 1;

  assert property (@(posedge clk) if (u) b) r = {r, "P"}; else r = {r, "F"};

  initial begin
    repeat (8) #5 clk = ~clk;
    $display("%s", r);
    $finish;
  end
endmodule

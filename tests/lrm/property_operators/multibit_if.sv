// 16.12.6 with 16.6: a condition is true when it is nonzero, whichever bit is set,
// and a real one also when it is below one half.
// One result per tick and assertion: P for a pass, F for a fail. The conditions
// are nonzero at ticks 1 and 3.
module multibit_if;
  bit clk;
  int n;  // the current tick
  logic [0:3] S = 4'b0101;
  wire s = S[n];
  wire [127:0] v = {27'b0, s, 100'b0};
  real x;
  logic b = 0;
  string r[2];

  always_comb
    if (s) x = 0.25;
    else x = 0.0;

  always @(negedge clk) n <= n + 1;

  assert property (@(posedge clk) if (v) b) r[0] = {r[0], "P"}; else r[0] = {r[0], "F"};
  assert property (@(posedge clk) if (x) b) r[1] = {r[1], "P"}; else r[1] = {r[1], "F"};

  initial begin
    repeat (8) #5 clk = ~clk;
    $display("128 bits: %s", r[0]);
    $display("real: %s", r[1]);
    $finish;
  end
endmodule

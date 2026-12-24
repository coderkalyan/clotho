// 16.12.6: the condition is an expression_or_dist. In an assert, dist tests
// membership as inside does and its weights are ignored (16.14.2).
// One result per tick: P for a pass, F for a fail. v counts from 0 to 7.
module if_condition_dist;
  bit clk;
  int n;  // the current tick
  wire [2:0] v = n[2:0];
  logic b = 0;
  string r;

  always @(negedge clk) n <= n + 1;

  assert property (@(posedge clk) if (v dist {1 := 1, [4:6] :/ 2}) b) r = {r, "P"}; else r = {r, "F"};

  initial begin
    repeat (16) #5 clk = ~clk;
    $display("%s", r);
    $finish;
  end
endmodule

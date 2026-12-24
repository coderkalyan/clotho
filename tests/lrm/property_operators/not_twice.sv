// 16.12.3: the operand of not may itself be a negation.
// One result per tick: P for a pass, F for a fail.
module not_twice;
  bit clk;
  int n;  // the current tick
  logic [0:3] A = 4'b0110;
  wire a = A[n];
  string r;

  always @(negedge clk) n <= n + 1;

  assert property (@(posedge clk) not not a) r = {r, "P"}; else r = {r, "F"};

  initial begin
    repeat (8) #5 clk = ~clk;
    $display("%s", r);
    $finish;
  end
endmodule

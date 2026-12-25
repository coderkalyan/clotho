// 16.12.7: the consequent of |-> may itself be an implication. The whole is false
// only when a and b hold and c does not.
// One result per tick: P for a pass, F for a fail.
module implication_nested_overlapped;
  bit clk;
  int n;  // the current tick
  logic [0:7] A = 8'b00001111;
  logic [0:7] B = 8'b00110011;
  logic [0:7] C = 8'b01010101;
  wire a = A[n], b = B[n], c = C[n];
  string r;

  always @(negedge clk) n <= n + 1;

  assert property (@(posedge clk) a |-> b |-> c) r = {r, "P"}; else r = {r, "F"};

  initial begin
    repeat (16) #5 clk = ~clk;
    $display("%s", r);
    $finish;
  end
endmodule

// 16.12.9 with 16.12.7: an implication without a match is true, so as the consequent of
// a followed-by it makes the followed-by true. It is false only at ticks 4 and 5, and
// true for want of a match at ticks 0 to 3.
// One result per tick: P for a pass, F for a fail.
module vacuous_followed_by_consequent;
  bit clk;
  int n;  // the current tick
  logic [0:7] A = 8'b00001111;
  logic [0:7] B = 8'b00110011;
  logic [0:7] C = 8'b01010101;
  wire a = A[n], b = B[n], c = C[n];
  string r;

  always @(negedge clk) n <= n + 1;

  assert property (@(posedge clk) c #-# (a |-> b)) r = {r, "P"}; else r = {r, "F"};

  initial begin
    repeat (16) #5 clk = ~clk;
    $display("%s", r);
    $finish;
  end
endmodule

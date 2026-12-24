// 16.12.8 with 16.6: implies and iff combine truth values. A vector is true when it is
// nonzero, whichever bit is set, and false when it is x or z.
// One result per tick and assertion: P for a pass, F for a fail. v is true at
// ticks 1 to 3 only, w at ticks 1, 2, 6 and 7 only.
module operand_truth_implies_iff;
  bit clk;
  int n;  // the current tick
  logic [1:0] V [8] = '{2'd0, 2'd1, 2'd2, 2'd3, 2'bxx, 2'bzz, 2'bxx, 2'd0};
  logic [1:0] W [8] = '{2'd0, 2'd2, 2'd1, 2'd0, 2'd0, 2'bxx, 2'd1, 2'd2};
  wire [1:0] v = V[n], w = W[n];
  logic t = 1, f = 0;
  string r[3];

  always @(negedge clk) n <= n + 1;

  assert property (@(posedge clk) v implies f) r[0] = {r[0], "P"}; else r[0] = {r[0], "F"};
  assert property (@(posedge clk) t implies v) r[1] = {r[1], "P"}; else r[1] = {r[1], "F"};
  assert property (@(posedge clk) v iff w) r[2] = {r[2], "P"}; else r[2] = {r[2], "F"};

  initial begin
    repeat (16) #5 clk = ~clk;
    $display("implies, left: %s", r[0]);
    $display("implies, right: %s", r[1]);
    $display("iff: %s", r[2]);
    $finish;
  end
endmodule

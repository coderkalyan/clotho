// 16.12.3 and 16.12.7 with 16.6: the operators combine truth values. A vector is true
// when it is nonzero, whichever bit is set, and false when it is x or z.
// One result per tick and assertion: P for a pass, F for a fail. v is true at
// ticks 1 to 3 only.
module operand_truth;
  bit clk;
  int n;  // the current tick
  logic [1:0] V [6] = '{2'd0, 2'd1, 2'd2, 2'd3, 2'bxx, 2'bzz};
  wire [1:0] v = V[n];
  logic t = 1, f = 0;
  string r[3];

  always @(negedge clk) n <= n + 1;

  assert property (@(posedge clk) not v) r[0] = {r[0], "P"}; else r[0] = {r[0], "F"};
  assert property (@(posedge clk) v |-> f) r[1] = {r[1], "P"}; else r[1] = {r[1], "F"};
  assert property (@(posedge clk) t |-> v) r[2] = {r[2], "P"}; else r[2] = {r[2], "F"};

  initial begin
    repeat (12) #5 clk = ~clk;
    $display("not: %s", r[0]);
    $display("antecedent: %s", r[1]);
    $display("consequent: %s", r[2]);
    $finish;
  end
endmodule

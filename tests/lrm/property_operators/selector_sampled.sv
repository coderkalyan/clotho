// 16.12.6 and 16.12.16 with 16.5.1: the condition of an if and the expression of a
// case are sampled. s changes at the clock tick itself: it is sampled as 1, 0, 1, 0
// and has the opposite value when the property is evaluated.
// One result per tick and assertion: P for a pass, F for a fail.
module selector_sampled;
  bit clk;
  bit s = 1;
  logic a = 1, b = 0;
  string r[2];

  always @(posedge clk) s <= ~s;

  assert property (@(posedge clk) if (s) a else b) r[0] = {r[0], "P"}; else r[0] = {r[0], "F"};
  assert property (@(posedge clk) case (s) 1'b1: a; default: b; endcase) r[1] = {r[1], "P"}; else r[1] = {r[1], "F"};

  initial begin
    repeat (8) #5 clk = ~clk;
    $display("if: %s", r[0]);
    $display("case: %s", r[1]);
    $finish;
  end
endmodule

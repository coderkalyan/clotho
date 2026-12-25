// Two empty matches joined by ##1 are empty, so c comes right after a in every
// sequence here. b and d are never true.
module top;
  bit clk, a, b, c, d;
  int tick;
  string chained, grouped, repeated, nonconsecutive;
  localparam bit [0:3] A = 4'b1000;
  localparam bit [0:3] C = 4'b0100;

  cover property (@(posedge clk) a ##1 b[*0:1] ##1 d[*0:1] ##1 c) chained = {chained, $sformatf(" %0d", tick)};
  cover property (@(posedge clk) a ##1 (b[*0:1] ##1 d[*0:1]) ##1 c) grouped = {grouped, $sformatf(" %0d", tick)};
  cover property (@(posedge clk) a ##1 (b[*0:1])[*2] ##1 c) repeated = {repeated, $sformatf(" %0d", tick)};
  cover property (@(posedge clk) a ##1 b[=0] ##1 c) nonconsecutive = {nonconsecutive, $sformatf(" %0d", tick)};

  initial begin
    for (tick = 0; tick < 4; tick++) begin
      a = A[tick]; c = C[tick];
      #5 clk = 1;
      #5 clk = 0;
    end
    $display("chained:%s", chained);
    $display("grouped:%s", grouped);
    $display("repeated:%s", repeated);
    $display("nonconsecutive:%s", nonconsecutive);
    $finish;
  end
endmodule

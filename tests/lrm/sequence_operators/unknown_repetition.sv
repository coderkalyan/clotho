// An x is no match of b, so b[->1] and b[=1] go on past it: b is x at tick 1, before
// the match at 2, and at tick 3, after it. Written out with !b, the wait does end at
// the x, because !b is x too; only the attempt from tick 4, with b 0 and then 1,
// matches.
module top;
  bit clk, a;
  logic b;
  int tick;
  string goto_rep, nonconsecutive, written_out;
  localparam bit [0:7] A = 8'b1000_1000;
  localparam logic [0:7] B = 8'b0x1x_0010;

  cover sequence (@(posedge clk) a ##1 b[->1]) goto_rep = {goto_rep, $sformatf(" %0d", tick)};
  cover sequence (@(posedge clk) a ##1 b[=1]) nonconsecutive = {nonconsecutive, $sformatf(" %0d", tick)};
  cover sequence (@(posedge clk) a ##1 !b[*0:$] ##1 b) written_out = {written_out, $sformatf(" %0d", tick)};

  initial begin
    for (tick = 0; tick < 8; tick++) begin
      a = A[tick]; b = B[tick];
      #5 clk = 1;
      #5 clk = 0;
    end
    $display("goto:%s", goto_rep);
    $display("nonconsecutive:%s", nonconsecutive);
    $display("written out:%s", written_out);
    $finish;
  end
endmodule

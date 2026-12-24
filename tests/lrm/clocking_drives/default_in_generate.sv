// 14.12: a default clocking in a generate block is the default of the whole
// module: outside the block and in other generate blocks.
module t;
  bit clk;
  if (1) begin : g
    bit v;
    default clocking cb @(posedge clk);
      output v;
    endclocking
  end
  if (1) begin : h
    initial begin
      ##1;
      $display("%0d in another block", $time);
    end
  end
  initial repeat (8) #5 clk = !clk;
  always @(g.v) $display("%0d drive of its output", $time);
  initial begin
    ##2;
    $display("%0d outside the block", $time);
    g.cb.v <= ##1 1;
  end
endmodule

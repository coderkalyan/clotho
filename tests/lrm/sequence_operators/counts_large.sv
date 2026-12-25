// Bounded delays and counts have no upper limit. a is true at ticks 0 and 5, and b
// from tick 1 to 80.
module top;
  bit clk, a, b;
  int tick;
  string delay, rep, goto_rep;

  cover property (@(posedge clk) a ##70 b) delay = {delay, $sformatf(" %0d", tick)};
  cover property (@(posedge clk) a ##1 b[*70]) rep = {rep, $sformatf(" %0d", tick)};
  cover property (@(posedge clk) a ##1 b[->70]) goto_rep = {goto_rep, $sformatf(" %0d", tick)};

  initial begin
    for (tick = 0; tick < 85; tick++) begin
      a = (tick == 0 || tick == 5);
      b = (tick >= 1 && tick <= 80);
      #5 clk = 1;
      #5 clk = 0;
    end
    $display("##70:%s", delay);
    $display("[*70]:%s", rep);
    $display("[->70]:%s", goto_rep);
    $finish;
  end
endmodule

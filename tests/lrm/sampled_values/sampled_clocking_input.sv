// The sampled value of a clocking block input is the value the clocking block
// produced, not a second sample of that value; its past values are the ones produced
// at the past ticks.
module top;
  bit clk, show;
  int v = 1;

  clocking cb @(posedge clk);
    input #1step v;
  endclocking

  always @(cb)
    if (show)
      $display("sampled=%0d past=%0d two back=%0d",
               $sampled(cb.v), $past(cb.v), $past(cb.v, 2));

  task tick(input int value);
    v = value;
    #5 clk = 1;
    #5 clk = 0;
  endtask

  initial begin
    tick(2);
    tick(3);
    show = 1;
    tick(4);
    tick(5);
  end
endmodule

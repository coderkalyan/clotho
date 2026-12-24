// 20.11: neither PassOff nor PassOn affects an attempt that is already executing.
module top;
  bit clk, a, b;
  int n;

  c1: cover property (@(posedge clk) a ##1 b) $display("tick %0d: pass", n);

  task tick(bit va, bit vb);
    n++;
    a = va;
    b = vb;
    #5 clk = 1;
    #5 clk = 0;
  endtask

  initial begin
    tick(1, 0);
    $assertpassoff;
    tick(1, 1);  // ends the attempt of tick 1, started with the action on
    $assertpasson;
    tick(1, 1);  // ends the attempt of tick 2, started with the action off
    tick(0, 1);  // ends the attempt of tick 3, started with the action on
  end
endmodule

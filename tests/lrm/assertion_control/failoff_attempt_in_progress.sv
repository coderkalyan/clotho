// 20.11: FailOff does not affect an attempt that is already executing.
module top;
  bit clk, a, b;
  int n;

  a1: assert property (@(posedge clk) a |=> b)
    else $display("tick %0d: fail", n);

  task tick(bit va, bit vb);
    n++;
    a = va;
    b = vb;
    #5 clk = 1;
    #5 clk = 0;
  endtask

  initial begin
    tick(1, 0);
    $assertfailoff;
    tick(1, 0);  // ends the attempt of tick 1, starts one with the action off
    tick(0, 0);
    $display("done");
  end
endmodule

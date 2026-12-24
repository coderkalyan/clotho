// 20.11: no $assertcontrol affects a locked assertion, so Kill does not abort its attempts.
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
    $assertcontrol(1);
    $assertkill;
    tick(0, 0);
    $display("done");
  end
endmodule

// 20.11, 16.14.8: after PassOff, NonvacuousOn enables the pass action for nonvacuous success only.
module top;
  bit clk, a, b;
  int n;

  a1: assert property (@(posedge clk) a |-> b)
    $display("tick %0d: pass", n); else $display("tick %0d: fail", n);

  task tick(bit va, bit vb);
    n++;
    a = va;
    b = vb;
    #5 clk = 1;
    #5 clk = 0;
  endtask

  initial begin
    $assertpassoff;
    $assertnonvacuouson;
    tick(0, 0);
    tick(1, 1);
  end
endmodule

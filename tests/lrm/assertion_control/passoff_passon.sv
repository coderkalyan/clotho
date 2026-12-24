// 20.11: PassOff stops the pass action for vacuous and nonvacuous success but not the fail action;
// PassOn enables it for both.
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
    $assertcontrol(7);
    tick(0, 0);
    tick(1, 1);
    tick(1, 0);
    $assertcontrol(6);
    tick(0, 0);
    tick(1, 1);
  end
endmodule

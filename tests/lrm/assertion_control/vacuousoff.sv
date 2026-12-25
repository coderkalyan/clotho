// 20.11, 16.14.8: VacuousOff stops the pass action of assert and cover on vacuous success only, until
// PassOn. The success of an immediate assertion is not a vacuous one.
module top;
  bit clk, a, b, passed, failed, covered;
  int n;

  a1: assert property (@(posedge clk) a |-> b) passed = 1; else failed = 1;
  c1: cover property (@(posedge clk) a |-> b) covered = 1;

  task tick(bit va, bit vb);
    n++;
    a = va;
    b = vb;
    passed = 0;
    failed = 0;
    covered = 0;
    #5 clk = 1;
    #5 clk = 0;
    $display("tick %0d: assert pass %0d, assert fail %0d, cover pass %0d",
             n, passed, failed, covered);
  endtask

  initial begin
    $assertcontrol(11);
    tick(0, 0);
    tick(1, 1);
    tick(1, 0);
    a2: assert (a) $display("immediate pass");
    $assertcontrol(6);
    tick(0, 0);
  end
endmodule

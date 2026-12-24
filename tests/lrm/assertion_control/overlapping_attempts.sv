// 20.11: PassOff and FailOff leave the attempts that are already executing alone, so the state belongs
// to the attempt: of two that end at tick 3, only the one started before the tasks runs its action.
module top;
  bit clk, a, c, d;
  int passes, failures;

  c1: cover property (@(posedge clk) a ##[1:2] c) passes++;
  a1: assert property (@(posedge clk) a ##[1:2] c |-> d) else failures++;

  task tick(bit va, bit vc);
    a = va;
    c = vc;
    #5 clk = 1;
    #5 clk = 0;
  endtask

  initial begin
    tick(1, 0);
    $assertpassoff;
    $assertfailoff;
    tick(1, 0);
    $display("tick 2: passes %0d, failures %0d", passes, failures);
    tick(0, 1);
    $display("tick 3: passes %0d, failures %0d", passes, failures);
  end
endmodule

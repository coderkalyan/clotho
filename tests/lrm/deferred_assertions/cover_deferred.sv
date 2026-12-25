// 16.4, 16.4.2: a deferred cover runs its pass statement when the expression is true, but
// not for a value that is only passed through within the time step.
module top;
  bit a, b;
  always_comb begin
    c1: cover final (a != b) $display("final covered");
    c2: cover #0 (a != b) $display("observed covered");
  end
  initial begin
    #1 $display("time 1: b follows a");
    a = 1;
    b <= 1;
    #1 $display("time 2: b does not follow a");
    a = 0;
    #1 $finish;
  end
endmodule

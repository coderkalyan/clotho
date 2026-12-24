// 9.2.2.2: always_comb is triggered once at time zero. The initializer of a takes
// effect before any procedure starts (6.8), so it is not a change that triggers.
module top;
  int a = 5;
  int z;

  always_comb begin
    z = a;
    $display("run at %0d", $time);
  end

  initial #1 $display("z=%0d", z);
endmodule

// 9.2.2.2: always_comb is triggered once at time zero, even with an empty
// sensitivity list.
module top;
  int y;

  always_comb begin
    y = 7;
    $display("run at %0d", $time);
  end

  initial #1 $display("y=%0d", y);
endmodule

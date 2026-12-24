// 6.20.7: a parameter whose value is $ may be used where $ may, here as a range bound.
module top;
  parameter int UNBOUNDED = $;
  int a;
  initial begin
    a = 9;
    $display("%0d %b", a, a inside {[10:UNBOUNDED]});
    a = 1000;
    $display("%0d %b", a, a inside {[10:UNBOUNDED]});
  end
endmodule

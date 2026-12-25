// 6.12: realtime is a synonym of real, so a realtime can be passed to a ref real.
module top;
  realtime t;
  function automatic void halve(ref real x);
    x = x / 2;
  endfunction
  initial begin
    t = 5.0;
    halve(t);
    $display("%.2f", t);
  end
endmodule

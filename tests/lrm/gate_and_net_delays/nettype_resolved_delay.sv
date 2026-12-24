// 6.6.7, 6.7, 28.16: the net delay of a user-defined nettype with a resolution function
// postpones the resolved value.
module top;
  function automatic real add_up(input real driver[]);
    add_up = 0.0;
    foreach (driver[i]) add_up += driver[i];
  endfunction

  nettype real total_t with add_up;
  real x = 1.5, y = 2.0;
  total_t #4 n;
  assign n = x;
  assign n = y;
  initial begin
    #100 $display("%0d n=%.1f", $time, n);
    x = 2.5;
    #3 $display("%0d n=%.1f", $time, n);
    #2 $display("%0d n=%.1f", $time, n);
    $finish;
  end
endmodule

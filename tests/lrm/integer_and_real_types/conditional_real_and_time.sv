// 11.4.11, 10.8, 6.12.1: ?: on a real and a time gives a real, which is rounded
// when it is returned as a time or assigned to one.
`timescale 1ns/1ps
module top;
  time zero, t;
  function automatic time or_now(time x);
    return (x == 0) ? $realtime : x;
  endfunction
  initial begin
    zero = 0;
    #1.5;
    $display("returned at 1.5: %0d", or_now(zero));
    $display("returned argument: %0d", or_now(7));
    #0.75;
    t = (zero == 0) ? $realtime : zero;
    $display("assigned at 2.25: %0d", t);
    #0.5;
    t = (zero == 0) ? $realtime : zero;
    $display("assigned at 2.75: %0d", t);
  end
endmodule

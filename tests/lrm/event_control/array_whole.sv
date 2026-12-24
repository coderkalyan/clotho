// 9.4.2: an event expression is singular; an unpacked array is not.
module top;
  int m [4] = '{10, 20, 30, 40};

  always @(m) $display("change at %0d", $time);

  initial #1 m[1] = 21;
endmodule

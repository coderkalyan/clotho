// 9.4.2: an element of an unpacked array is singular; only its own change counts.
module top;
  int m [4] = '{10, 20, 30, 40};

  always @(m[1]) $display("change at %0d", $time);

  initial begin
    #1 m[2] = 31;
    #1 m[1] = 21;
  end
endmodule

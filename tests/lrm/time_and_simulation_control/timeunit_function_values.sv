// $timeunit and $timeprecision without an argument return the numbers of
// Table 20-2 for the current design element.
`timescale 100s / 10s
module m1;
  function void show(); $display("100s 10s: %0d %0d", $timeunit, $timeprecision); endfunction
endmodule
`timescale 1s / 100ms
module m2;
  function void show(); $display("1s 100ms: %0d %0d", $timeunit, $timeprecision); endfunction
endmodule
`timescale 10ms / 1ms
module m3;
  function void show(); $display("10ms 1ms: %0d %0d", $timeunit, $timeprecision); endfunction
endmodule
`timescale 100us / 10us
module m4;
  function void show(); $display("100us 10us: %0d %0d", $timeunit, $timeprecision); endfunction
endmodule
`timescale 1us / 100ns
module m5;
  function void show(); $display("1us 100ns: %0d %0d", $timeunit, $timeprecision); endfunction
endmodule
`timescale 10ns / 1ns
module m6;
  function void show(); $display("10ns 1ns: %0d %0d", $timeunit, $timeprecision); endfunction
endmodule
`timescale 100ps / 10ps
module m7;
  function void show(); $display("100ps 10ps: %0d %0d", $timeunit, $timeprecision); endfunction
endmodule
`timescale 1ps / 100fs
module m8;
  function void show(); $display("1ps 100fs: %0d %0d", $timeunit, $timeprecision); endfunction
endmodule
`timescale 10fs / 1fs
module m9;
  function void show(); $display("10fs 1fs: %0d %0d", $timeunit, $timeprecision); endfunction
endmodule

module top;
  m1 u1();
  m2 u2();
  m3 u3();
  m4 u4();
  m5 u5();
  m6 u6();
  m7 u7();
  m8 u8();
  m9 u9();
  initial begin
    u1.show();
    u2.show();
    u3.show();
    u4.show();
    u5.show();
    u6.show();
    u7.show();
    u8.show();
    u9.show();
  end
endmodule

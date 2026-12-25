// A 32-bit delay value in seconds is more than 32 bits of nanoseconds.
`timescale 1ns / 1ns
module ns_view;
  function void show();
    $display("ns %0d", $time);
  endfunction
endmodule

`timescale 1s / 1ns
module top;
  int n = 5;
  ns_view v();
  initial begin
    #n $display("s %0d", $time);
    v.show();
  end
endmodule

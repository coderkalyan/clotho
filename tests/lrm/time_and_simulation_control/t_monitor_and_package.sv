// %t scales its argument from the unit of the design element containing the
// call, also in a $monitor that prints later and in a package function.
`timescale 1us / 1us
package pk;
  function automatic void show();
    $display("package %t", $realtime);
  endfunction
endpackage

`timescale 10ns / 1ns
module child;
  initial $monitor("monitor %t a=%0d", $realtime, top.a);
endmodule

`timescale 1ns / 1ns
module top;
  int a = 0;
  child u();
  initial begin
    $timeformat(-9, 0, " ns", 0);
    #20 a = 1;
    #1980 pk::show();
  end
endmodule

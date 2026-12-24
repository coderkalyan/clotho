// 26.2, 3.14.2.2: a package is a time scope; its timeunit scales its delays and may be repeated.
`timescale 1ns/1ns
package p;
  timeunit 10ns / 1ns;
  task pause();
    #2;
  endtask
  timeunit 10ns / 1ns;
endpackage

module top;
  initial begin
    p::pause();
    $display("time %0d", $time);
  end
endmodule

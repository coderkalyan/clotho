// A package task keeps the package's unit and precision for every caller, also
// in the processes it starts.
`timescale 10ns / 1ns
package pk;
  task automatic pause;
    #1.26;
  endtask
  task automatic pause_forked;
    fork
      #1.26;
    join
  endtask
endpackage

`timescale 1ps / 1ps
module ps_caller;
  initial begin
    pk::pause();
    $display("ps %0d", $time);
    pk::pause_forked();
    $display("ps forked %0d", $time);
  end
endmodule

`timescale 1us / 1ns
module top;
  ps_caller u();
  initial begin
    #1;
    pk::pause();
    $display("us %0.3f", $realtime);
    pk::pause_forked();
    $display("us forked %0.3f", $realtime);
  end
endmodule

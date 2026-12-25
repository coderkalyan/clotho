// Delays and time functions in a package's tasks, functions and methods use the
// package's unit, not the caller's, and are evaluated anew at each call.
`timescale 1ns / 1ps
package pk;
  task automatic pause;
    #2.6;
  endtask
  function automatic void show();
    $display("function %0d %0d %0.3f", $time, $stime, $realtime);
  endfunction
  class watch;
    function longint now();
      return $time;
    endfunction
  endclass
endpackage

`timescale 1us / 1ps
module top;
  pk::watch w;
  initial begin
    w = new;
    repeat (2) begin
      pk::pause();
      pk::show();
      $display("method %0d", w.now());
      $display("caller %0.4f", $realtime);
    end
  end
endmodule

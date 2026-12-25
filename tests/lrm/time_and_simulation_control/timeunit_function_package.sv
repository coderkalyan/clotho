// In a package function the current design element is the package, whichever
// module calls it.
`timescale 1us / 100ns
package pk;
  function automatic void show();
    $display("%0d %0d", $timeunit, $timeprecision);
  endfunction
endpackage

`timescale 1ns / 1ps
module top;
  initial pk::show();
endmodule

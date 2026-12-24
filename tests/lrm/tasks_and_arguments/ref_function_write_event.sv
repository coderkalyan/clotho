module top;
  logic y = 1'b0;
  function automatic void pulse(ref logic r);
    r = 1'b1;
    r = 1'b0;
  endfunction
  initial @(y) $display("changed at %0d", $time);
  initial #5 pulse(y);
endmodule

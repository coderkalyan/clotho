module top;
  logic y = 1'b0;
  task automatic wait_change(ref logic r);
    @(r) $display("changed at %0d", $time);
  endtask
  initial wait_change(y);
  initial #3 y = 1'b1;
endmodule

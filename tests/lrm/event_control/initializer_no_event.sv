// 9.4.2 with 6.8: a declaration's initial value is set before any procedure
// starts, so it is neither a change nor an edge that a procedure can see.
module top;
  logic s = 1;

  always @(posedge s) $display("posedge at %0d", $time);
  always @(s) if ($time == 0) $display("change at 0");

  initial begin
    #1 s = 0;
    #1 s = 1;
  end
endmodule

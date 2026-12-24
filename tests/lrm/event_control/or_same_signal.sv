// 9.4.2.1: one change that satisfies two events of the list triggers the
// statement once.
module top;
  logic s = 0;

  always @(posedge s or s) $display("event at %0d", $time);

  initial begin
    #1 s = 1;
    #1 s = 0;
  end
endmodule

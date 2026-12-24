// 9.4.2: an event control waits for a change that happens after it is reached.
// A signal that is already 1, or that changed earlier, does not satisfy it.
module top;
  logic s = 0;

  initial #2 @(posedge s) $display("posedge at %0d", $time);
  initial #2 @(s) $display("change at %0d", $time);

  initial begin
    #1 s = 1;  // t=1, before the waits
    #2 s = 1;  // t=3, no change
    #1 s = 0;  // t=4
    #1 s = 1;  // t=5
  end
endmodule

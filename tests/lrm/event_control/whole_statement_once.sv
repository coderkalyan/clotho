// 9.2.1, 9.4.2: an event control that is the whole statement of an initial procedure
// waits once; later edges do not execute the statement again.
module top;
  logic clk = 0;

  initial @(posedge clk) $display("posedge at %0d", $time);

  initial begin
    repeat (4) #5 clk = ~clk;  // rises at 5 and 15
    #1 $display("end");
  end
endmodule

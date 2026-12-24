// 4.5: a #0 executed by a process that a #0 resumed waits for the next Inactive
// iteration, after everything the current one causes.
module top;
  logic x = 1'b0;
  logic y = 1'b0;

  always @(x) y = x;

  initial begin
    #1;
    #0;
    #0 $display("y=%b", y);
  end

  initial begin
    #1;
    #0 x = 1'b1;
  end
endmodule

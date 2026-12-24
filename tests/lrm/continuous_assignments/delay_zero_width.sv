// A change undone within one time step still cancels the pending update and restarts the delay.
module top;
  logic a, v;
  wire y;
  assign #10 y = a;
  assign #10 v = a;
  initial begin
    a = 1'b0;
    #20 a = 1'b1;
    #4 a = 1'b0;
    #0 a = 1'b1;
    #7 $display("31 y=%b v=%b", y, v);
    #4 $display("35 y=%b v=%b", y, v);
  end
endmodule

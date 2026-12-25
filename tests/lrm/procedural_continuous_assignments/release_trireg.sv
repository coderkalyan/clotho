// 10.6.2, 28.16.2: a trireg net whose drivers are off keeps the state that was on its
// drivers. A force is not a driver, so a release returns the net to that state, at once.
module top;
  logic c = 1'b1;
  trireg charged;

  assign charged = c;

  initial begin
    #1 c = 1'bz;
    #1 force charged = 1'b0;
    #1 release charged;
    $display("trireg charged to 1: %b", charged);
  end
endmodule

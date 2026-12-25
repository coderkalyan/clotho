// After a pending update is cancelled, the same value is scheduled anew with a full delay.
module top;
  logic a, v;
  wire y;
  assign #10 y = a;
  assign #10 v = a;
  initial begin
    a = 0;
    #20 a = 1;
    #2 a = 0;
    #2 a = 1;
    #7 $display("31 y=%b v=%b", y, v);
    #2 $display("33 y=%b v=%b", y, v);
    #2 $display("35 y=%b v=%b", y, v);
  end
endmodule

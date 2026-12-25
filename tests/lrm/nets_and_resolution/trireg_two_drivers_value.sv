// 6.6.4: a trireg is driven while any driver is on, by the resolution of its drivers, and
// holds its value only once all of them are z.
module top;
  logic a, b;
  trireg t;
  assign t = a;
  assign t = b;
  initial begin
    a = 1'b1;
    b = 1'bz;
    #1 $display("1 z: %b", t);
    b = 1'b0;
    #1 $display("1 0: %b", t);
    a = 1'bz;
    #1 $display("z 0: %b", t);
    b = 1'bz;
    #1 $display("z z: %b", t);
  end
endmodule

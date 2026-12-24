// A new value replaces the pending one and is delayed from its own change.
module top;
  logic [3:0] d, v;
  wire [3:0] y;
  assign #10 y = d;
  assign #10 v = d;
  initial begin
    d = 1;
    #20 d = 2;
    #4 d = 3;
    #5 $display("29 y=%0d v=%0d", y, v);
    #2 $display("31 y=%0d v=%0d", y, v);
    #2 $display("33 y=%0d v=%0d", y, v);
    #2 $display("35 y=%0d v=%0d", y, v);
  end
endmodule

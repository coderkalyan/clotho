// 6.6.4: x is a driven value too, and replaces the value held before.
module top;
  logic d;
  trireg t;
  assign t = d;
  initial begin
    d = 1'b1;
    #1 $display("%b", t);
    d = 1'bx;
    #1 $display("%b", t);
    d = 1'bz;
    #1 $display("%b", t);
  end
endmodule

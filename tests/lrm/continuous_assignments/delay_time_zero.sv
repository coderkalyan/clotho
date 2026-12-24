// The time-zero evaluation of a constant is delayed like any other.
module top;
  logic v;
  wire w;
  assign #5 v = 1'b1;
  assign #5 w = 1'b1;
  initial begin
    #4 $display("4 v=%b w is 1: %b", v, w === 1'b1);
    #2 $display("6 v=%b w is 1: %b", v, w === 1'b1);
  end
endmodule

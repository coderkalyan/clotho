// The delay of a net declaration assignment is not added to the net's other drivers.
module top;
  logic a, b;
  wire #10 w = a;
  assign w = b;
  initial begin
    a = 1'b0; b = 1'bz;
    #20 a = 1'bz;
    #20 b = 1'b1;
    #1 $display("b=1 +1  w=%b", w);
    #1 b = 1'bz;
    #18 a = 1'b1;
    #9 $display("a=1 +9  w=%b", w);
    #2 $display("a=1 +11 w=%b", w);
  end
endmodule

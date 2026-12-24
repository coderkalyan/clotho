// %v takes a scalar reference, so a whole vector net is illegal.
module top;
  wire [1:0] w = 2'b11;
  initial begin
    #1 $display("%v", w);
  end
endmodule

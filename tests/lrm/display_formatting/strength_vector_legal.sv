// The legal counterpart of strength_vector.
module top;
  wire w = 1'b1;
  initial begin
    #1 $display("%v", w);
  end
endmodule

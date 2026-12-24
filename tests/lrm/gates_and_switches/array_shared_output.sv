// 28.3.6: a scalar net on the output terminal is driven by every instance of the array.
module top;
  logic [1:0] i;
  wire w;
  buf g [1:0] (w, i);
  initial begin
    i = 2'b11;
    #1 $display("11 %v", w);
    i = 2'b01;
    #1 $display("01 %v", w);
    i = 2'b10;
    #1 $display("10 %v", w);
  end
endmodule

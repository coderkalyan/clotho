// 11.4.14: a stream may be the source of a continuous assignment, left-aligned in the net.
module top;
  logic [15:0] a = 16'h1234;
  wire [23:0] w;
  assign w = {<<byte{a}};
  initial begin
    #1 $display("%h", w);
    a = 16'h5678;
    #1 $display("%h", w);
  end
endmodule

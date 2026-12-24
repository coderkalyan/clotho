// 28.3.6: a connection across an array of instances needs a port of one width in all of them.
module leaf #(parameter int W = 1) (input logic [W-1:0] i);
endmodule
module top;
  wire [1:0] v;
  leaf d[1:0](v); defparam d[0].W = 2;
endmodule

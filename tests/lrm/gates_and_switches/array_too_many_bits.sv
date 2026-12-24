// 28.3.6: five bits do not fit four instances.
module top;
  wire [3:0] o;
  logic [4:0] a;
  buf g [3:0] (o, a);
endmodule

// 28.6: a three-state gate has an output, a data input and a control input.
module top;
  wire o;
  logic d;
  bufif1 g1 (o, d);
endmodule

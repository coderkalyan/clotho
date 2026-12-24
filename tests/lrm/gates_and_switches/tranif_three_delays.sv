// 28.8: a controlled pass switch accepts one or two delays.
module top;
  wire a, b;
  logic c;
  tranif1 #(1, 2, 3) t1 (a, b, c);
endmodule

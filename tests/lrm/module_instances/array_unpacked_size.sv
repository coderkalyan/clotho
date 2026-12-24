// 23.3.3.5: the size of the unpacked array shall match the size of the instance array.
module top;
  logic [7:0] s[3:0] = '{8'h33, 8'h22, 8'h11, 8'h00};
  show u[0:2](s);
endmodule

module show(input logic [7:0] d);
endmodule

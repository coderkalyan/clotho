// 23.3.3.5: the elements of an unpacked array go to the instances left index to left
// index, not by equal index.
module top;
  logic [7:0] s[2:0] = '{8'h22, 8'h11, 8'h00};
  show u[0:2](s);
  initial #1 $display("0 1 2: %h %h %h", u[0].d, u[1].d, u[2].d);
endmodule

module show(input logic [7:0] d);
endmodule

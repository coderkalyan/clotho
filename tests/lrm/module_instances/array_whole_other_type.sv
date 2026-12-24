// 28.3.6: a vector as wide as the port goes whole to each instance even if its type is
// another one. Only the bit lengths are compared.
module top;
  logic signed [3:0] s = 4'b0110;
  bit [3:0] b = 4'b1001;
  show u[3:0](s);
  show v[3:0](b);
  initial begin
    #1;
    $display("signed 3 2 1 0: %b %b %b %b", u[3].d, u[2].d, u[1].d, u[0].d);
    $display("2-state 3 2 1 0: %b %b %b %b", v[3].d, v[2].d, v[1].d, v[0].d);
  end
endmodule

module show(input logic [3:0] d);
endmodule

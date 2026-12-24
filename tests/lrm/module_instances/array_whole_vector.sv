// 23.3.3.5: a connection of the size and type of the port goes whole to each instance,
// even when it has as many bits as there are instances.
module top;
  logic [3:0] d = 4'b0110;
  show u[3:0](d);
  initial #1 $display("3 2 1 0: %b %b %b %b", u[3].d, u[2].d, u[1].d, u[0].d);
endmodule

module show(input logic [3:0] d);
endmodule

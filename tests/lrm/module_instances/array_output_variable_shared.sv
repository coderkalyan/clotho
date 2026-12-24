// 23.3.3.5, 23.3.3.2: a variable of the size and type of an output port goes whole to every
// instance, which gives it more than one continuous assignment.
module top;
  logic [1:0] a = 2'b10;
  logic y; invert u[1:0](a, y);
endmodule

module invert(input logic i, output logic o);
  assign o = ~i;
endmodule

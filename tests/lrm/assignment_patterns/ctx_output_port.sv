// 10.8, 23.3.3: a pattern connected to an output port distributes its elements to the variables.
module child (output logic [7:0] o [2]);
  initial o = '{5, 6};
endmodule

module top;
  logic [7:0] x, y;
  child c (.o('{x, y}));
  initial #1 $display("x=%0d y=%0d", x, y);
endmodule

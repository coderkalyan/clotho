// Two output ports cannot drive the same bit of a variable, here v[1], although
// the selects connected to them differ.
module child(output logic [1:0] o);
  initial o = 2'b11;
endmodule

module top;
  logic [2:0] v; child a(v[1:0]), b(v[2:1]);
endmodule

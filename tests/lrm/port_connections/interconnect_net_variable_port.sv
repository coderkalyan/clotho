// A port variable cannot be connected to an interconnect net. The sink gives the
// net a type, so nothing else is wrong with it.
module source(output logic o);
  initial o = 1'b1;
endmodule

module sink(input wire p);
endmodule

module top;
  interconnect n;
  sink k(n);
  source s(n);
endmodule

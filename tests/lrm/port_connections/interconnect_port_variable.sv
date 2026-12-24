// A port variable cannot be connected to an interconnect port, although the port
// is an input and would accept a net.
module sink(input wire p);
endmodule

module pass(input interconnect p);
  sink k(p);
endmodule

module mid(input var logic v);
  pass q(v);
endmodule

module top;
  logic a;
  mid m(a);
endmodule

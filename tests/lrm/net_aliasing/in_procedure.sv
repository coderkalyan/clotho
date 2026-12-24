// An alias is a module item, not a procedural statement like force.
module top;
  wire a, b;
  initial alias a = b;
endmodule

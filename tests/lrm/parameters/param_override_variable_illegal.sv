// 6.20.2: a parameter can only be set to a constant expression, in an override too.
module leaf;
  parameter int Q = 4;
endmodule
module top;
  int v;
  leaf #(.Q(v)) u();
endmodule

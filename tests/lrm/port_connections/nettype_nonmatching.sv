// Two user-defined nettypes joined by a port must match. Sharing a data type does
// not make them match.
nettype real first_net;
nettype real second_net;

module child(input second_net p);
endmodule

module top;
  first_net n;
  child c(n);
endmodule

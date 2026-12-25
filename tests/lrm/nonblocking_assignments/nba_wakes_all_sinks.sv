// 4.5, 4.9.1, 4.9.6: an update reaches continuous assignments, gates and ports as
// well as processes, all in Active events of the same time slot.
module child (
  input wire i,
  output wire o
);
  assign o = i;
endmodule

module top;
  logic q = 1'b0;
  wire w_assign, w_gate, w_port;

  assign w_assign = q;
  not g (w_gate, q);
  child u (.i(q), .o(w_port));

  always @(q)
    #0 $display("t=%0d assign=%b gate=%b port=%b", $time, w_assign, w_gate, w_port);

  initial #1 q <= 1'b1;
endmodule

// 6.5, 4.9.6, 10.6.2, 9.4.2: a variable connected to an output port has an implied
// continuous assignment. A force overrides it, also when the port changes, which is then
// no event on the variable. Release reestablishes it.
module child (output logic [3:0] o, input logic [3:0] i);
  assign o = i;
endmodule

module top;
  logic [3:0] a = 4'd5;
  logic [3:0] v;

  child u (.o(v), .i(a));

  // The first change of v is at time 0 and is not observed.
  always @(v) if ($time > 0) $display("  v changed to %0d", v);

  initial begin
    #1 $display("driven: %0d", v);
    force v = 4'd9;
    #1 $display("forced: %0d", v);
    release v;
    #1 $display("released: %0d", v);
    force v = 4'd9;
    #1 a = 4'd6;
    #1 $display("port changed while forced: %0d", v);
    release v;
    #1 $display("released again: %0d", v);
  end
endmodule

// 10.6.2: a force on a net overrides all of its drivers: a gate output, a module output
// and a continuous assignment. Release returns the net to their resolution, and it
// follows each of them again.
module child (output wire o, input wire i);
  assign o = i;
endmodule

module top;
  logic a = 1'b0;
  logic b = 1'b0;
  logic c = 1'b0;
  wire w;

  assign w = a;
  buf g (w, b);
  child u (.o(w), .i(c));

  initial begin
    #1 $display("driven: %b", w);
    force w = 1'b1;
    #1 $display("forced: %b", w);
    b = 1'b1;
    #1 $display("gate changed while forced: %b", w);
    a = 1'b1;
    #1 $display("assignment changed while forced: %b", w);
    b = 1'b0;
    #1 c = 1'b1;
    #1 $display("module changed while forced: %b", w);
    release w;
    #1 $display("released, gate drives 0: %b", w);
    b = 1'b1;
    #1 $display("all drive 1: %b", w);
    a = 1'b0;
    b = 1'b0;
    c = 1'b0;
    #1 $display("all drive 0: %b", w);
  end
endmodule

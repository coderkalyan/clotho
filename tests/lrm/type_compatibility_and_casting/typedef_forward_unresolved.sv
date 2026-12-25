// A forward typedef must be completed, even when nothing uses the name.
module top;
  typedef struct t;
  initial $display("done");
endmodule

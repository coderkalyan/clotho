// Table 23-1: a tri1 or tri0 input dominates the wire connected to it, so it
// pulls whenever that wire floats and yields when the wire is driven.
module child(input tri1 up, input tri0 down);
endmodule

module top;
  logic en = 1'b0;
  wire a, b;
  assign a = en ? 1'b0 : 1'bz;
  assign b = en ? 1'b1 : 1'bz;
  child c(a, b);

  initial begin
    #1 $display("floating %b %b", c.up, c.down);
    en = 1'b1;
    #1 $display("driven %b %b", c.up, c.down);
    en = 1'b0;
    #1 $display("released %b %b", c.up, c.down);
  end
endmodule

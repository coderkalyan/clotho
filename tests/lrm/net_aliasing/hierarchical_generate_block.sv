// A name into a generate block is hierarchical even within one module.
module top;
  wire a;
  if (1) begin : g
    wire n;
  end
  alias a = g.n;
endmodule

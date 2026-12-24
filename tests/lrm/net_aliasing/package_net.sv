// A member may be a net of a package. A name that a wildcard import makes
// visible is that net and not an implicit one.
package pk;
  wire n, m;
endpackage

module top;
  import pk::*;
  wire a, b;
  assign a = 1'b1;
  assign b = 1'b0;
  alias a = n;
  alias b = pk::m;

  initial begin
    #1 $display("imported: %b", pk::n);
    $display("with ::: %b", pk::m);
    $finish;
  end
endmodule

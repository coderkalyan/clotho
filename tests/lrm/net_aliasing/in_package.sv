// A package may declare nets, but no alias.
package pk;
  wire a, b;
  alias a = b;
endpackage

module top;
endmodule

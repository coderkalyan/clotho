// A signal cannot be aliased to itself.
module top;
  wire a;
  alias a = a;
endmodule

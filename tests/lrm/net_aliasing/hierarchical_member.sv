// A net of another instance cannot be named in an alias statement.
module child;
  wire n;
endmodule

module top;
  wire a;
  child u();
  alias a = u.n;
endmodule

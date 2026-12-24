// A string parameter takes the length of the value that overrides it.
module child #(parameter string P = "ab", parameter int D = 1);
  initial #D $display("[%s] %0d", P, P.len());
endmodule

module t;
  child #(.D(1)) c1 ();
  child #(.P("much longer"), .D(2)) c2 ();
  child #(.P(""), .D(3)) c3 ();
endmodule

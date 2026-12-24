// %m writes a name that is legal only when escaped with its backslash and a
// space after it. A name that needs no escape is written without them.
module leaf #(parameter int T = 1);
  initial #T $display("%m.x");
endmodule

module mid;
  leaf #(4) u ();
endmodule

module top;
  leaf #(1) \a+b ();
  leaf #(2) \cpu3 ();
  leaf #(3) \wire ();
  mid \c*d ();
endmodule

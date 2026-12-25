// A percent sign in the name that %m prints is not a format specification and
// takes no argument.
module leaf;
  initial $display("%m|%0d", 7);
endmodule

module top;
  leaf \u%d ();
endmodule

// A ref port needs a variable; a net of the same data type will not do.
module child(ref logic r);
endmodule

module top;
  wire w;
  child c(w);
endmodule

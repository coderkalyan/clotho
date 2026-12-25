// 23.3.3.3: the concatenation connected to an output may hold both nets and
// variables, which the left side of an assign may not.
module child(output [1:0] q);
  assign q = 2'b10;
endmodule

module top;
  wire w;
  logic v;
  child c({w, v});

  initial #1 $display("net %b variable %b", w, v);
endmodule

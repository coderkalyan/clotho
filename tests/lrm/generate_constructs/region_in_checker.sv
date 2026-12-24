// A.1.8: a generate region is legal directly in a checker.
checker c;
  generate
    if (1) begin : g
      initial a: assert (1'b0) else $display("in checker");
    end
  endgenerate
endchecker

module top;
  c u();
endmodule

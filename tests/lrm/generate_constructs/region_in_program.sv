// A.1.7: a generate region is legal directly in a program.
program p;
  generate
    if (1) begin : g
      initial $display("in program");
    end
  endgenerate
endprogram

module top;
  p u();
endmodule

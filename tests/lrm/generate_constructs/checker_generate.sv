// 27.3, 17.2: a checker can contain generate constructs whose blocks hold items legal in a checker.
checker c;
  if (1) begin : g
    bit v = 1'b0;
    initial a: assert (v) else $display("selected");
  end
  else begin : g
    bit v = 1'b0;
    initial a: assert (v) else $display("not selected");
  end
endchecker

module top;
  c u();
endmodule

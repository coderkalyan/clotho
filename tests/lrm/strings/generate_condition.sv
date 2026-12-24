// String parameters can be compared at elaboration.
module child #(parameter string P = "slow", parameter int D = 1);
  if (P == "fast") begin : g
    initial #D $display("fast");
  end else begin : g
    initial #D $display("other");
  end
endmodule

module t;
  child #(.D(1)) c1 ();
  child #(.P("fast"), .D(2)) c2 ();
  child #(.P("faster"), .D(3)) c3 ();
endmodule

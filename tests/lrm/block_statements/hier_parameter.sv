// Parameters of named blocks are read by hierarchical name.
module m;
  initial begin : b
    localparam int P = 5;
    parameter int Q = P + 1;
    fork : f
      localparam int R = Q + 1;
    join
  end
  initial $display("%0d %0d %0d", b.P, m.b.Q, m.b.f.R);
endmodule

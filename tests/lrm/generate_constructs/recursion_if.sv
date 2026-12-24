// 27.5: a module can instantiate itself under an if-generate that ends the recursion.
module rec #(parameter N = 3);
  initial begin : p
    #(N) $display("%m");
  end
  if (N > 0) begin : g
    rec #(N - 1) u();
  end
endmodule

module top;
  rec #(2) r();
endmodule

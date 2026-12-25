// 27.5: a loop-generate with no iterations also ends a recursion. Each node counts its subtree.
module tree #(parameter N = 0) (output wire [7:0] total);
  wire [7:0] sum [0:N];
  assign sum[0] = 1;
  for (genvar i = 0; i < N; i++) begin : g
    wire [7:0] t;
    tree #(N - 1) u(t);
    assign sum[i+1] = sum[i] + t;
  end
  assign total = sum[N];
endmodule

module top;
  wire [7:0] total;
  tree #(2) r(total);
  initial #1 $display("%0d", total);
endmodule

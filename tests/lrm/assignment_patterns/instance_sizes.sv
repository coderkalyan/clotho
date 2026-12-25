// 10.9.1, 6.20.2: default and replication fill the array size of each instance.
module child #(parameter int N = 2, parameter int K = 1);
  int a [N] = '{0:9, default:K};
  int r [N] = '{N{K}};
  initial #N $display("N=%0d: %0d %0d %0d", N, a[0], a[N - 1], r[N - 1]);
endmodule

module top;
  child #(.N(2), .K(1)) c2 ();
  child #(.N(3), .K(4)) c3 ();
endmodule

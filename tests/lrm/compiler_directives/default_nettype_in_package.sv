// A package is a design element too (3.2), so `default_nettype cannot be used in
// it (22.8).
package p;
  `default_nettype wire
  parameter int N = 1;
endpackage
module t;
  initial $display("%0d", p::N);
endmodule

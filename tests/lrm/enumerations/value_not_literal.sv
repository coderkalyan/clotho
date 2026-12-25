// 6.19: only a sized literal must have the size of the base type; other expressions need not.
// A real is a value once it is cast to an integer.
module top;
  localparam bit [2:0] P = 3'd5;
  enum bit [3:0] {A = P, B = 3'd3 + 3'd4, C = {1'b1, 1'b0}} v;
  enum {D = int'(2.6)} w;
  initial begin
    $display("size %0d %0d %0d", A, B, C);
    $display("real %0d", D);
  end
endmodule

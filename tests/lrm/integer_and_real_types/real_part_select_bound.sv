// 6.12: the bounds of a part-select cannot be real.
module top;
  logic [7:0] v;
  logic [2:0] p;
  initial begin
    v = 8'b1010_0101;
    p = v[2.0:0];
    $display("%b", p);
  end
endmodule

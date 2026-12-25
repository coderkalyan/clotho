// 6.12: the base of an indexed part-select cannot be real.
module top;
  real        r;
  logic [7:0] v;
  logic [1:0] p;
  initial begin
    r = 6.0;
    v = 8'b1010_0101;
    p = v[r +: 2];
    $display("%b", p);
  end
endmodule

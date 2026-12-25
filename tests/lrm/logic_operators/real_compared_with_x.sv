// 11.4.4, 11.4.5, by a ruling: beside a real operand, any x bit makes a relational
// result x, and makes == x only if some value of the unknown bits equals the real.
module t;
  real r1 = 1.0, r15 = 1.5, r205 = 20.5;
  logic [3:0] all_x = 4'bxxxx, low_x = 4'b000x;
  initial begin
    $display("1.5 < xxxx: %b", r15 < all_x);
    $display("20.5 > xxxx: %b", r205 > all_x);
    $display("1.0 000x: == %b != %b", r1 == low_x, r1 != low_x);
    $display("1.5 000x: == %b != %b", r15 == low_x, r15 != low_x);
  end
endmodule

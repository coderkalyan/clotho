// 6.19, Syntax 6-5: packed dimensions after the member list make a packed array of the
// enumeration; each element is still of the enumerated type.
module top;
  enum bit [1:0] {A, B, C} [2:0] v;
  initial begin
    v[2] = B;
    v[1] = A;
    v[0] = C;
    $display("%0d %b", $bits(v), v);
    $display("%s", v[0].name());
  end
endmodule

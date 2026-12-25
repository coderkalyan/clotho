// 10.9: a typed pattern of a packed type has that type's width, so it can be concatenated.
module top;
  typedef logic [1:0][3:0] nibbles_t;
  shortint s;
  initial begin
    s = {nibbles_t'{1, 2}, nibbles_t'{3, 4}};
    $display("%h", s);
  end
endmodule

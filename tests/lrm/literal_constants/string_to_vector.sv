// 5.9, 11.10: a string literal is right-justified in a wider vector and padded
// with zeros on the left.
module t;
  logic [39:0] v;
  initial begin
    v = "abc";
    $display("%h", v);
  end
endmodule

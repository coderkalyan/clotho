// 5.9: a string literal loses its leftmost bits in a narrower vector, at a bit
// and not a character boundary.
module t;
  logic [23:0] v;
  logic [11:0] p;
  initial begin
    v = "hello";
    $display("24 bits %h", v);
    p = "AB";
    $display("12 bits %h", p);
  end
endmodule

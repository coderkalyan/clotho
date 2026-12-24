// 11.4.11, Table 7-1: with an ambiguous condition, two handles of one object give
// that handle and handles of different objects give null.
module t;
  class C;
  endclass
  logic cx = 1'bx;
  C a, b, r;
  initial begin
    a = new;
    b = a;
    r = cx ? a : b;
    $display("same object: null %b, a %b", r == null, r == a);
    b = new;
    r = cx ? a : b;
    $display("two objects: null %b, a %b, b %b", r == null, r == a, r == b);
  end
endmodule

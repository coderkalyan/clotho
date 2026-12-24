// 6.19.5.5: num counts the members, whatever their values, and is a signed int.
module top;
  enum bit [3:0] {A = 2, B = 9, C = 4} v;
  longint n;
  initial begin
    $display("%0d", v.num());
    n = v.num() - 5;
    $display("%0d", n);
  end
endmodule

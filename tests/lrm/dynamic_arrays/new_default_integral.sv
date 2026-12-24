// 7.5.1, Table 6-7: without an initialization expression, 2-state elements are 0
// and 4-state elements are x.
module test;
  int i[];
  logic [3:0] l[];
  initial begin
    i = new[2];
    l = new[2];
    $display("%0d %0d", i[0], i[1]);
    $display("%b %b", l[0], l[1]);
  end
endmodule

// 11.3.2, Table 11-2: the unary operators bind tighter than every binary one.
module t;
  logic [7:0] n1 = 1, n2 = 2, ones = 8'hFF;
  logic [7:0] r;
  initial begin
    r = !n2 == n1;
    $display("!2 == 1: %0d", r);
    r = |n2 == n2;
    $display("|2 == 2: %0d", r);
    r = ~n2 & n1;
    $display("~2 & 1: %0d", r);
    r = &ones | n2;
    $display("&ff | 2: %0d", r);
  end
endmodule

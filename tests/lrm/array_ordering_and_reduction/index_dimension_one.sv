// 7.12.4: dimension 1 is the slowest varying one, here [2:3], and is the default.
module top;
  int m[2:3][5:9];
  int y;
  initial begin
    y = m.sum(r) with (r.index(1));
    $display("index(1) %0d", y);
    y = m.sum(r) with (r.index());
    $display("index() %0d", y);
  end
endmodule

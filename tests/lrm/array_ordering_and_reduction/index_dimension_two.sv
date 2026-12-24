// 7.12.4: a method visits dimension 1 only, so the index of dimension 2 cannot be asked for.
module top;
  int m[2:3][5:9];
  int y;
  initial begin
    y = m.sum(r) with (r.index(2));
    $display("index(1) %0d", y);
    y = m.sum(r) with (r.index());
    $display("index() %0d", y);
  end
endmodule

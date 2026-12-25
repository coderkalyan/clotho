// 7.9.2, 7.9.11: delete() removes entries, not the default, so deleted elements
// read as the default and are allocated from it again.
module top;
  int a[int] = '{1: 10, 2: 20, default: 7};
  initial begin
    a.delete(1);
    $display("one %0d %0d", a[1], a[2]);
    a.delete();
    $display("all %0d %0d", a[1], a[2]);
    a[1][0] = 1'b0;
    $display("bit write %0d", a[1]);
  end
endmodule

// 7.8.7: an inout argument reads and writes its actual, so a nonexistent element is
// allocated before the copy-in. Nothing nonexistent is read, so there is no warning.
module top;
  int a[int];
  task automatic bump(inout int x);
    $display("inside num %0d value %0d", a.num(), x);
    x = 5;
  endtask
  initial begin
    bump(a[3]);
    $display("after num %0d value %0d", a.num(), a[3]);
  end
endmodule

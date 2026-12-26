// The loop variable over a fixed-size array is a signed int, so i - 2 is negative and
// compares as signed with a signed element (18.5.7.1, 12.7.3).
module t;
  class C;
    rand bit signed [7:0] a[4];
    constraint c { foreach (a[i]) a[i] == i - 2; }
  endclass

  C c;
  int ret;

  initial begin
    c = new;
    ret = c.randomize();
    $display("returned %0d: %0d %0d %0d %0d", ret, c.a[0], c.a[1], c.a[2], c.a[3]);
  end
endmodule

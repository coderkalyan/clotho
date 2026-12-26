// The loop variable of a foreach hides a variable of the caller, which local:: still
// reaches. In a restricted block the loop variable need not be listed (18.5.7.1, 18.7).
module t;
  class C;
    rand bit [15:0] arr[3];
  endclass

  C c;
  int i = 3;
  int ret;

  initial begin
    c = new;
    ret = c.randomize() with { foreach (arr[i]) arr[i] == i + 10 * local::i; };
    $display("unrestricted: %0d, %0d %0d %0d", ret, c.arr[0], c.arr[1], c.arr[2]);
    ret = c.randomize() with (arr) { foreach (arr[k]) arr[k] == k + 50; };
    $display("restricted: %0d, %0d %0d %0d", ret, c.arr[0], c.arr[1], c.arr[2]);
  end
endmodule

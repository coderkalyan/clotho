// The size is random only if the array is one of the arguments. Otherwise a size in the block
// is the current one (18.4, 18.7, 18.11).
module t;
  class C;
    rand bit [7:0] data[];
    rand bit [7:0] n;
  endclass

  C c;
  int ret;

  initial begin
    c = new;
    c.data = new[3];
    ret = c.randomize(n) with { data.size() == n; };
    $display("(n): %0d, size %0d, n %0d", ret, c.data.size(), c.n);
    ret = c.randomize(n) with { data.size() == 5; };
    $display("(n), other size: %0d, size %0d, n %0d", ret, c.data.size(), c.n);
    c.n = 4;
    ret = c.randomize(data) with { data.size() == n; };
    $display("(data): %0d, size %0d, n %0d", ret, c.data.size(), c.n);
  end
endmodule

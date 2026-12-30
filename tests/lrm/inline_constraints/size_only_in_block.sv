// The size is random only in the calls whose block constrains it. A call without a size
// constraint keeps the size and randomizes the elements (18.4, 18.7).
module t;
  class C;
    rand bit [31:0] data[$];
  endclass

  C c;
  bit [31:0] old[$];
  int n;
  int ret;
  bit changed;

  initial begin
    c = new;
    n = 3;
    ret = c.randomize() with { data.size() == n; };
    $display("block: %0d, size %0d", ret, c.data.size());
    old = c.data;
    ret = c.randomize();
    // Each element keeps its value with probability 2**-32.
    changed = 1;
    foreach (old[i]) if (c.data[i] == old[i]) changed = 0;
    $display("no block: %0d, size %0d, elements changed %0d", ret, c.data.size(), changed);
    n = 1;
    ret = c.randomize() with { data.size() == n; };
    $display("block: %0d, size %0d", ret, c.data.size());
  end
endmodule

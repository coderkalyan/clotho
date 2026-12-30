// A call in the with clause of an array method looks a name up in the object first, and then
// in the scope containing the call, where the iterator is: local:: finds the iterator
// (7.12, 18.7, 18.7.1).
module t;
  class C;
    rand int z;
    int n = 70;
    int k;
    function new(int k = 0);
      this.k = k;
    endfunction
  endclass

  C c = new, i, q[$], r[$];
  int five[$] = '{5}, found[$];

  initial begin
    i = new(100);
    begin
      C a = new(1), b = new(2);
      q = '{a, b};
    end

    found = five.find(n) with (c.randomize() with { z == n; } == 1);
    $display("object first %0d", c.z);
    found = five.find(m) with (c.randomize() with { z == m; } == 1);
    $display("iterator %0d", c.z);
    found = five.find(n) with (c.randomize() with { z == local::n; } == 1);
    $display("local iterator %0d", c.z);

    r = q.find(i) with (i.randomize() with { z == local::i.k; } == 1);
    foreach (q[j]) $display("outer name %0d", q[j].z);
    r = q.find() with (item.randomize() with { z == local::item.k + 10; } == 1);
    foreach (q[j]) $display("item %0d", q[j].z);

    foreach (five[j]) begin
      void'(c.randomize() with { foreach (five[n]) z == n + local::j; });
      $display("block loop %0d", c.z);
    end
  end
endmodule

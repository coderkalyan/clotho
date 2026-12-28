// A foreach over a queue of the caller covers the elements that the queue has after
// pre_randomize() (18.5.7.1, 18.6.2, 18.7).
module t;
  bit [1:0] used[$];

  class C;
    rand bit [1:0] x;

    function void pre_randomize();
      used.push_back(0);
      used.push_back(1);
      used.push_back(3);
    endfunction
  endclass

  C c;
  int ret;

  initial begin
    c = new;
    ret = c.randomize() with { foreach (used[i]) x != used[i]; };
    $display("returned %0d: %0d", ret, c.x);
  end
endmodule

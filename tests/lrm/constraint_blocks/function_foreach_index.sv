// In a foreach the function is called for each value of the loop variable (18.5.7.1, 18.5.11).
module t;
  class C;
    rand bit [7:0] a[4];
    int base = 5;
    function int value_at(int index);
      return 10 * index + base;
    endfunction
    constraint c { foreach (a[i]) a[i] == value_at(i); }
  endclass

  C c;
  int ret;

  initial begin
    c = new;
    ret = c.randomize();
    $display("returned %0d: %0d %0d %0d %0d", ret, c.a[0], c.a[1], c.a[2], c.a[3]);
  end
endmodule

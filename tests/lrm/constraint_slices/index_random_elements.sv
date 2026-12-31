// item.index is known in a reduction over random elements too (7.12.4), so it determines them
// here: every selected element equals its index. In a slice of a dynamic array that is the index
// in the array, and in a slice of a queue it counts from 0 (ruling).
module t;
  class C;
    rand bit [3:0] d[] = '{0, 0, 0, 0, 0, 0};
    rand bit [3:0] q[$] = {0, 0, 0, 0, 0, 0};
    int p = 2;
    constraint from_dynamic { d[p +: 3].and() with (item == item.index); }
    constraint from_queue { q[p:p+2].and() with (item == item.index); }
  endclass

  C c;
  int ret;

  initial begin
    c = new;
    ret = c.randomize();
    $display("returned %0d", ret);
    $display("d[2:4]: %0d %0d %0d", c.d[2], c.d[3], c.d[4]);
    $display("q[2:4]: %0d %0d %0d", c.q[2], c.q[3], c.q[4]);
  end
endmodule

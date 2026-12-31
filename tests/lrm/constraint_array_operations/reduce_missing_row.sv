// A reduction over a row that does not exist is an evaluation error, whether or not the
// expression reads an element of it (18.5.7.1, 18.5.12). Each call fails and changes nothing.
module t;
  class Item;
    int k = 0;
  endclass

  class Index;
    rand bit [3:0] m[2][3];
    rand bit [3:0] q[2][2][2];
    int i = 7, z = 0;
    integer u = 'x;
    Item h;
    rand int x;
    constraint index { x == m[i].sum() with (item.index); }
    constraint one { x == m[i].sum() with (1); }
    constraint unknown { x == m[u].sum() with (1); }
    constraint handle { x == m[h.k].sum() with (1); }
    constraint divide { x == m[1 / z].sum() with (1); }
    constraint slice { x == m[i][0:1].sum() with (1); }
    constraint nested { x == q.sum() with (item[i].sum() with (1)); }
  endclass

  class Loop;
    rand bit [3:0] m[2][3];
    rand int n[2];
    constraint c { foreach (n[i]) n[i] == m[i + 1].sum() with (1); }
  endclass

  Index c = new;
  Loop  l = new;
  int   ret;

  task one(int block);
    c.constraint_mode(0);
    case (block)
      0: c.index.constraint_mode(1);
      1: c.one.constraint_mode(1);
      2: c.unknown.constraint_mode(1);
      3: c.handle.constraint_mode(1);
      4: c.divide.constraint_mode(1);
      5: c.slice.constraint_mode(1);
      6: c.nested.constraint_mode(1);
    endcase
    c.x = 9;
    ret = c.randomize();
    $display("%0d: returned %0d, x %0d", block, ret, c.x);
  endtask

  initial begin
    for (int b = 0; b < 7; b++) one(b);
    l.n = '{8, 9};
    ret = l.randomize();
    $display("loop: returned %0d, n %0d %0d", ret, l.n[0], l.n[1]);
  end
endmodule

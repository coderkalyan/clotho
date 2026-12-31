// A false state guard eliminates its constraint, which then can generate no error (18.5.12): a
// slice outside its array or an x in a bound does not matter while on is 0. While on is 1, d[0]
// and d[1] add up to 3, x can only be 5, and y differs from q[0], which is 5.
module t;
  class C;
    rand int n;
    rand bit [3:0] x, y;
    bit on;
    int d[] = '{1, 2, 4, 8};
    bit [3:0] q[$] = {5, 5};
    integer p;
    constraint reduce { on -> n == d[p +: 2].sum(); }
    constraint set { if (on) x inside {q[p:1]}; }
    constraint group { if (!on) y == 9; else unique {y, q[p:0]}; }
  endclass

  C c;

  task automatic show(bit on, integer p);
    bit failed, wrong_n, wrong_x, wrong_y;
    c.on = on;
    c.p = p;
    repeat (200) begin
      if (c.randomize() != 1) failed = 1;
      if (on && c.n != 3) wrong_n = 1;
      if (on && c.x != 5) wrong_x = 1;
      if (on ? c.y == 5 : c.y != 9) wrong_y = 1;
    end
    $display("on %0d, p %0d: failed %0d, wrong n %0d x %0d y %0d",
             on, p, failed, wrong_n, wrong_x, wrong_y);
  endtask

  initial begin
    c = new;
    show(0, 3);
    show(0, 'x);
    show(1, 0);
  end
endmodule

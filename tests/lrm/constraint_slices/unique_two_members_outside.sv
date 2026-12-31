// s[p +: 1] is written twice the same way and counts once (18.5.4, ruling), so with x the group
// has two members. The constraint then has an effect, and a slice outside the array is an
// evaluation error (18.5.12, ruling). With p == 1 the two copies do not contradict each other.
module t;
  class C;
    rand bit [3:0] x;
    bit [3:0] s[4] = '{1, 2, 3, 4};
    int p;
    constraint c { unique {x, s[p +: 1], s[p +: 1]}; }
  endclass

  C c;

  task automatic show(int p);
    int ret;
    c.p = p;
    ret = c.randomize();
    $display("p %0d returned %0d", p, ret);
  endtask

  initial begin
    c = new;
    show(4);
    show(-1);
    show(1);
  end
endmodule

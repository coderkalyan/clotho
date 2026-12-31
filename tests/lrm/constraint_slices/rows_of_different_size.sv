// Each row of an array of queues or dynamic arrays has its own size (7.5, 7.10). $ and the
// range check of a slice use the size of the selected row: d[1][3 +: 2] exists although row 0
// has only two elements.
module t;
  class C;
    rand int from_queue, from_dynamic;
    int q[3][$];
    int d[][];
    int r, p;
    constraint c {
      from_queue == q[r][1:$].sum();
      from_dynamic == d[r][p +: 2].sum();
    }

    function new();
      q[0] = {1, 2};
      q[1] = {4, 8, 16, 32};
      d = new[3];
      d[0] = '{1, 2};
      d[1] = '{4, 8, 16, 32, 64};
      d[2] = '{128, 256, 512};
    endfunction
  endclass

  C c;

  task automatic show(int r, int p);
    int ret;
    c.r = r;
    c.p = p;
    ret = c.randomize();
    $display("returned %0d: q[%0d][1:$] %0d, d[%0d][%0d +: 2] %0d",
             ret, r, c.from_queue, r, p, c.from_dynamic);
  endtask

  initial begin
    c = new;
    show(0, 0);
    show(1, 3);
    show(2, 1);
  end
endmodule

// A soft constraint that reads a missing element and also reads an x bit or divides by zero is
// an error, whichever comes first (docs/lrm/989.md, 997.md).
module t;
  class C;
    rand bit [7:0] x;
    int a[2] = '{1, 2};
    int b[2] = '{0, 1};
    int k = 9, z = 0;
    logic [3:0] q = 'x;
    constraint sum_divisor { soft x == a[k] + 1 / z; }
    constraint divided { soft x == a[k] / z; }
    constraint counted { soft x == a[k] + $countones(q); }
    constraint clog { soft x == a[k] + $clog2(a[0] / z); }
    constraint index_divided { soft x == a[b[k] / z]; }
    constraint nested { soft x == a[a[k] / z]; }
    constraint random_index { soft x == a[$signed(a[k] / z)]; }
  endclass

  C c;

  task automatic only(string name);
    c.sum_divisor.constraint_mode(name == "sum");
    c.divided.constraint_mode(name == "divided");
    c.counted.constraint_mode(name == "counted");
    c.clog.constraint_mode(name == "clog");
    c.index_divided.constraint_mode(name == "index");
    c.nested.constraint_mode(name == "nested");
    c.random_index.constraint_mode(name == "signed");
    c.x = 9;
    $display("%s %0d %0d", name, c.randomize(), c.x);
  endtask

  initial begin
    c = new;
    only("sum");
    only("divided");
    only("counted");
    only("clog");
    only("index");
    only("nested");
    only("signed");
  end
endmodule

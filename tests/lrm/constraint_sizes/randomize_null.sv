// randomize(null) compares the current size and elements with the constraints. It
// does not resize the array to make them true.
module top;
  class C;
    int n;
    rand bit [7:0] d[];
    constraint sizes { d.size() == n; }
    constraint elements { foreach (d[i]) d[i] > i; }
  endclass

  C c;
  int ok;

  task check(int n, bit [7:0] second);
    c.n = n;
    c.d = '{1, second};
    ok = c.randomize(null);
    $display("ok=%0d size=%0d d=%0d %0d", ok, c.d.size(), c.d[0], c.d[1]);
  endtask

  initial begin
    c = new;
    check(2, 2);
    check(3, 2);
    check(2, 1);
  end
endmodule

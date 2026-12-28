// With randomize(n), the array and its size are state, and so is m. The size is 3,
// so n has to be 3. That is possible only if m is above 3.
module top;
  class C;
    rand bit [7:0] a[];
    rand bit [3:0] n, m;
    constraint c1 { a.size() == n; }
    constraint c2 { foreach (a[i]) a[i] < m; }
    constraint c3 { n < m; }
  endclass

  C c;
  int ok;

  task call(bit [3:0] m);
    c.a = '{1, 2, 3};
    c.n = 7;
    c.m = m;
    ok = c.randomize(n);
    $display("ok=%0d size=%0d a=%0d %0d %0d n=%0d m=%0d", ok, c.a.size(),
             c.a[0], c.a[1], c.a[2], c.n, c.m);
  endtask

  initial begin
    c = new;
    call(4);
    call(3);
  end
endmodule

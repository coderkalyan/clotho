// Each random object has its own array with its own size. One call of the outer
// object sizes all three arrays and then constrains their elements.
module top;
  class Inner;
    int n;
    rand bit [7:0] d[];
    constraint sizes { d.size() == n; }
    constraint elements { foreach (d[i]) d[i] == 10 * n + i; }
  endclass

  class Outer;
    rand Inner a, b;
    rand bit [7:0] d[];
    constraint c { d.size() == 1; d[0] == 99; }
    function new;
      a = new;
      b = new;
    endfunction
  endclass

  Outer o;
  int ok;

  task show(string name, Inner h);
    $write("%s size=%0d:", name, h.d.size());
    for (int i = 0; i < h.d.size(); i++) $write(" %0d", h.d[i]);
    $write("\n");
  endtask

  initial begin
    o = new;
    o.a.n = 2;
    o.b.n = 3;
    ok = o.randomize();
    $display("ok=%0d", ok);
    show("a", o.a);
    show("b", o.b);
    $display("outer size=%0d: %0d", o.d.size(), o.d[0]);
  end
endmodule

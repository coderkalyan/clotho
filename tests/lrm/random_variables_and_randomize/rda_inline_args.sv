// 18.11, 18.11.1: the arguments of randomize() are the complete set of random variables for the call;
// with null there are none. An argument that is not declared rand is in its own design.
module top;
  class C;
    rand int d[];
    rand int q[$];
    rand int x;
  endclass

  C p = new;
  int d_was[], q_was[];
  int x_was, ok;

  function automatic int changed(int now[], int was[]);
    int n = 0;
    foreach (now[i]) if (now[i] != was[i]) n++;
    return n;
  endfunction

  task keep();
    d_was = p.d;
    q_was = p.q;
    x_was = p.x;
  endtask

  task show(string name);
    $display("%s: ok=%0d d=%0d q=%0d x=%0d", name, ok,
             changed(p.d, d_was), changed(p.q, q_was), p.x != x_was);
    keep();
  endtask

  initial begin
    p.d = new[8];
    repeat (6) p.q.push_back(0);
    keep();
    ok = p.randomize();
    show("no argument");
    ok = p.randomize(d);
    show("d");
    ok = p.randomize(x, q);
    show("x, q");
    ok = p.randomize(null);
    show("null");
    ok = p.randomize();
    show("no argument");
    $display("sizes: %0d %0d", p.d.size(), p.q.size());
  end
endmodule

// 18.11, 18.11.1: the arguments of randomize() are the complete set of random
// variables for the call, including arrays not declared rand; with null there
// are none.
module top;
  class C;
    rand int d[];
    rand int q[$];
    rand int x;
    int plain[];
  endclass

  C p = new;
  int d_was[], q_was[], plain_was[];
  int x_was, ok;

  function automatic int changed(int now[], int was[]);
    int n = 0;
    foreach (now[i]) if (now[i] != was[i]) n++;
    return n;
  endfunction

  task keep();
    d_was = p.d;
    q_was = p.q;
    plain_was = p.plain;
    x_was = p.x;
  endtask

  task show(string name);
    $display("%s: ok=%0d d=%0d q=%0d x=%0d plain=%0d", name, ok,
             changed(p.d, d_was), changed(p.q, q_was), p.x != x_was,
             changed(p.plain, plain_was));
    keep();
  endtask

  initial begin
    p.d = new[8];
    repeat (6) p.q.push_back(0);
    p.plain = new[4];
    keep();
    ok = p.randomize();
    show("no argument");
    ok = p.randomize(d);
    show("d");
    ok = p.randomize(x, q);
    show("x, q");
    ok = p.randomize(plain);
    show("plain");
    ok = p.randomize(null);
    show("null");
    ok = p.randomize();
    show("no argument");
    $display("sizes: %0d %0d %0d", p.d.size(), p.q.size(), p.plain.size());
  end
endmodule

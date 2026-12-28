// An active random variable gets a new value however the block refers to it, so an x or z in
// its old value is not read. Where the variable is state, an x in it fails the call
// (18.3, 18.5.12, 18.6.1, 18.7.1).
module t;
  typedef enum logic [1:0] { A, B, C } e_t;

  class Item;
    rand logic [7:0] x;
    rand integer n;
    rand reg [3:0] a[2];
    rand logic [3:0] m[2][2];
    rand e_t e;

    function int own_local();
      return randomize() with { local::x == 5; };
    endfunction
  endclass

  Item c, d;
  int ret;

  task send(Item p);
    ret = p.randomize() with { p.x inside {[4:8]}; };
    $display("argument: %0d %0d", ret, p.x inside {[4:8]});
  endtask

  initial begin
    c = new;
    d = c;
    ret = c.randomize() with { d.x == 5; };
    $display("same object: %0d %0d", ret, c.x);
    c = new;
    ret = c.randomize() with { local::c.x == 5; };
    $display("local: %0d %0d", ret, c.x);
    c = new;
    send(c);
    c = new;
    ret = c.own_local();
    $display("own method: %0d %0d", ret, c.x);
    c = new;
    d = c;
    ret = c.randomize() with { x == 6; d.x == 6; d.n == 7; };
    $display("both names: %0d %0d %0d", ret, c.x, c.n);
    c = new;
    d = c;
    ret = c.randomize() with { d.a[1] == 5; d.m[1][0] == 3; d.e == B; };
    $display("elements: %0d %0d %0d %s", ret, c.a[1], c.m[1][0], c.e.name());
    c = new;
    d = c;
    ret = c.randomize() with { foreach (d.a[i]) d.a[i] < 5; foreach (d.m[i, j]) d.m[i][j] > 12; };
    $display("foreach: %0d %0d %0d", ret, c.a[0] < 5 && c.a[1] < 5,
             c.m[0][0] > 12 && c.m[0][1] > 12 && c.m[1][0] > 12 && c.m[1][1] > 12);
    c = new;
    d = c;
    ret = c.randomize() with { if (d.e == A) d.x[3:0] == 5; d.e == A; };
    $display("select and guard: %0d %0d %s", ret, c.x[3:0], c.e.name());

    // State: the old value is read.
    c = new;
    d = c;
    c.x.rand_mode(0);
    ret = c.randomize() with { d.x == 5; };
    $display("inactive: %0d %b", ret, c.x);
    c = new;
    d = c;
    ret = c.randomize(n) with { n == d.x; };
    $display("not in the arguments: %0d", ret);
  end
endmodule

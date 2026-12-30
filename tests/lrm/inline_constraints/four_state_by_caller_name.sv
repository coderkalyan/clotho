// An active random variable of the object gets a new value, so an x or z in its old value is
// not read. Where the name is a state variable, as one through another handle to the object
// is, an x in it fails the call (18.3, 18.5.12, 18.6.1, 18.7.1).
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
    ret = c.randomize() with { local::c.x == 5; };
    $display("local: %0d %0d", ret, c.x);
    c = new;
    send(c);
    c = new;
    ret = c.own_local();
    $display("own method: %0d %0d", ret, c.x);
    // State: the old value is read.
    c = new;
    d = c;
    ret = c.randomize() with { d.x == 5; };
    $display("other handle: %0d", ret);
    c.x.rand_mode(0);
    ret = c.randomize() with { d.x == 5; };
    $display("inactive: %0d %b", ret, c.x);
    c = new;
    d = c;
    ret = c.randomize(n) with { n == d.x; };
    $display("not in the arguments: %0d", ret);
  end
endmodule

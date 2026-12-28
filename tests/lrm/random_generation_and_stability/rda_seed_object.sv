// 18.14, 18.14.3, 18.15: the elements come from the object's own RNG. The same
// seed gives the same sequence of values, whatever else is randomized between
// the calls, and randomizing the object takes nothing from the thread's RNG.
module top;
  class C;
    rand int d[];
    rand int q[$];
    function new();
      d = new[8];
      repeat (8) q.push_back(0);
    endfunction
  endclass

  C a = new;
  C b = new;
  C other = new;
  int first_d[], scratch[];
  int unsigned x, y;
  process self;

  initial begin
    a.srandom(5);
    b.srandom(5);
    void'(a.randomize());
    first_d = a.d;
    void'($urandom());
    void'(other.randomize());
    scratch = new[3];
    void'(std::randomize(scratch));
    void'(b.randomize());
    $display("first call: same=%0d", a.d == b.d && a.q == b.q);

    void'(a.randomize());
    $display("next call: new values=%0d", a.d != first_d);
    void'(b.randomize());
    $display("next call: same=%0d", a.d == b.d && a.q == b.q);

    a.srandom(5);
    void'(a.randomize());
    $display("seeded again: same=%0d", a.d == first_d);

    self = process::self();
    self.srandom(9);
    x = $urandom();
    self.srandom(9);
    void'(a.randomize());
    y = $urandom();
    $display("thread undisturbed=%0d", x == y);
  end
endmodule

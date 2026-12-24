// 18.14.1: every object has an RNG, also one of a class on which nothing calls
// randomize(). Creating it takes a value of the thread as for any object, and
// its random-state methods work (18.13.3 to 18.13.5).
module top;
  typedef bit [3:0][31:0] seq_t;

  class Plain;
    int v;
  endclass

  class R;
    rand int x;
    function seq_t draw();
      seq_t s;
      for (int i = 0; i < 4; i++) begin
        void'(this.randomize());
        s[i] = x;
      end
      return s;
    endfunction
  endclass

  process p;
  Plain   q;
  R       r;
  string  state;
  seq_t   a, b;

  function automatic seq_t draw();
    seq_t s;
    for (int i = 0; i < 4; i++) s[i] = $urandom;
    return s;
  endfunction

  initial begin
    p = process::self();
    p.srandom(5);
    r = new;
    a = draw();
    p.srandom(5);
    q = new;
    b = draw();
    $display("creation advances the thread as far: %b", a == b);

    r.srandom(5);
    a = r.draw();
    q.srandom(5);
    state = q.get_randstate();
    r.set_randstate(state);
    b = r.draw();
    $display("srandom and get_randstate: %b", a == b);

    r.srandom(7);
    state = r.get_randstate();
    a = r.draw();
    q.set_randstate(state);
    state = q.get_randstate();
    r.set_randstate(state);
    b = r.draw();
    $display("set_randstate: %b", a == b);
  end
endmodule

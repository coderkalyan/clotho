// 18.13.4, 18.13.5: the state of an object, taken in the middle of a sequence,
// can be set again in the same object or in another. Taking it does not
// advance the RNG.
module top;
  typedef bit [3:0][31:0] seq_t;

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

  R      o1, o2;
  string state;
  seq_t  undisturbed, a, b;

  initial begin
    o1 = new;
    o2 = new;
    o1.srandom(5);
    repeat (3) void'(o1.randomize());
    undisturbed = o1.draw();
    o1.srandom(5);
    repeat (3) void'(o1.randomize());
    state = o1.get_randstate();
    a = o1.draw();
    $display("get does not advance: %b", a == undisturbed);
    o1.set_randstate(state);
    b = o1.draw();
    $display("same object: %b", a == b);
    o2.set_randstate(state);
    b = o2.draw();
    $display("another object: %b", a == b);
  end
endmodule

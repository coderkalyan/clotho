// 18.14.1, 18.15: new seeds an object with the next random value of the thread
// that executes it, so equal thread seeds give equal objects, and two objects
// created in a row differ.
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

  process p, c;
  R       o1, o2, o3, o4;
  seq_t   a, b;

  initial begin
    p = process::self();
    p.srandom(5);
    o1 = new;
    o2 = new;
    p.srandom(5);
    o3 = new;
    fork
      begin
        c = process::self();
        c.srandom(5);
        o4 = new;
      end
    join
    a = o1.draw();
    b = o2.draw();
    $display("two in a row differ: %b", a != b);
    b = o3.draw();
    $display("same thread, same seed: %b", a == b);
    b = o4.draw();
    $display("another thread, same seed: %b", a == b);
  end
endmodule

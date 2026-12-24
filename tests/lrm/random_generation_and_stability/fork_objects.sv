// 18.14.1: a forked thread is seeded even if it never draws a number itself:
// the objects it creates depend on its seed, and so on that of the parent.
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

  process p;
  R       o1, o2;
  seq_t   a, b, a1, b1;

  task run();
    p.srandom(5);
    fork
      begin
        o1 = new;
        a = o1.draw();
      end
      begin
        o2 = new;
        b = o2.draw();
      end
    join
  endtask

  initial begin
    p = process::self();
    run();
    a1 = a;
    b1 = b;
    run();
    $display("objects of two threads differ: %b", a != b);
    $display("same parent seed repeats: %b %b", a == a1, b == b1);
  end
endmodule

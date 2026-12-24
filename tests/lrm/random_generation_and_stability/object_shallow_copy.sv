// 8.12: a shallow copy also copies the RNG state. Original and copy continue
// with the same sequence, each on its own. As the copy needs no seed, making it
// does not advance the thread (18.14.1).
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
  seq_t   a, b;

  function automatic seq_t draw();
    seq_t s;
    for (int i = 0; i < 4; i++) s[i] = $urandom;
    return s;
  endfunction

  initial begin
    o1 = new;
    void'(o1.randomize());
    o2 = new o1;
    a = o1.draw();
    b = o2.draw();
    $display("same sequence: %b", a == b);
    p = process::self();
    p.srandom(5);
    a = draw();
    p.srandom(5);
    o2 = new o1;
    b = draw();
    $display("thread does not advance: %b", a == b);
  end
endmodule

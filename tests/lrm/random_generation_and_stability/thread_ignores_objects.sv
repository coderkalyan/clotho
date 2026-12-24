// 18.14.1, 18.15: randomizing or seeding an object uses the object's RNG and
// leaves the sequence of the calling thread alone.
module top;
  typedef bit [3:0][31:0] seq_t;

  class R;
    rand int x;
  endclass

  process p;
  R       o;
  seq_t   a, b;

  function automatic seq_t draw();
    seq_t s;
    for (int i = 0; i < 4; i++) s[i] = $urandom;
    return s;
  endfunction

  initial begin
    o = new;
    p = process::self();
    p.srandom(5);
    a = draw();
    p.srandom(5);
    repeat (3) void'(o.randomize());
    b = draw();
    $display("after randomize: %b", a == b);
    p.srandom(5);
    o.srandom(77);
    b = draw();
    $display("after srandom: %b", a == b);
  end
endmodule

// 18.14.1, 18.14.3: an object is seeded when it is created. Numbers the thread
// draws before the first randomize() do not change the object.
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
  R       o;
  seq_t   a, b;

  initial begin
    p = process::self();
    p.srandom(5);
    o = new;
    a = o.draw();
    p.srandom(5);
    o = new;
    repeat (3) void'($urandom);
    b = o.draw();
    $display("object unchanged: %b", a == b);
  end
endmodule

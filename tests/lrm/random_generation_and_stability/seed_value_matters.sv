// 18.13.1, 18.13.3: the seed determines the sequence, so another seed gives
// another sequence.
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

  function automatic seq_t draw();
    seq_t s;
    for (int i = 0; i < 4; i++) s[i] = $urandom;
    return s;
  endfunction

  initial begin
    p = process::self();
    p.srandom(100);  a = draw();
    p.srandom(200);  b = draw();
    $display("process: %b", a != b);
    void'($urandom(100));  a = draw();
    void'($urandom(200));  b = draw();
    $display("$urandom: %b", a != b);
    o = new;
    o.srandom(100);  a = o.draw();
    o.srandom(200);  b = o.draw();
    $display("object: %b", a != b);
  end
endmodule

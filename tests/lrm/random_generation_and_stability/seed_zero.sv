// 18.13.1, 18.13.3: 0 is a seed like any other and gives a random sequence.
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

  function automatic seq_t draw();
    seq_t s;
    for (int i = 0; i < 4; i++) s[i] = $urandom;
    return s;
  endfunction

  function automatic bit varies(seq_t s);
    return s[0] != s[1] || s[1] != s[2] || s[2] != s[3];
  endfunction

  initial begin
    p = process::self();
    p.srandom(0);
    $display("process: %b", varies(draw()));
    void'($urandom(0));
    $display("$urandom: %b", varies(draw()));
    o = new;
    o.srandom(0);
    $display("object: %b", varies(o.draw()));
  end
endmodule

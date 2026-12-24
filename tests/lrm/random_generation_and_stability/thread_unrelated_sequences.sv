// 18.14.1, 18.14.2: threads have independent RNGs, so the sequence of one is
// not that of its parent or sibling moved along by some places.
module top;
  typedef bit [7:0][31:0] seq_t;
  process p;
  seq_t   before_fork, after_fork, a, b, static_a, static_b;

  function automatic seq_t draw();
    seq_t s;
    for (int i = 0; i < 8; i++) s[i] = $urandom;
    return s;
  endfunction

  // Whether one sequence is the other moved along by 0 to 4 places.
  function automatic bit shifted(seq_t s, seq_t t);
    for (int bits = 0; bits <= 128; bits += 32) begin
      if ((s >> bits) == ((t << bits) >> bits)) return 1;
      if ((t >> bits) == ((s << bits) >> bits)) return 1;
    end
    return 0;
  endfunction

  initial static_a = draw();

  initial static_b = draw();

  initial begin
    #1;
    p = process::self();
    p.srandom(5);
    before_fork = draw();
    p.srandom(5);
    fork
      a = draw();
      b = draw();
    join
    after_fork = draw();
    $display("siblings: %b", shifted(a, b));
    $display("first child and parent: %b %b",
             shifted(a, before_fork), shifted(a, after_fork));
    $display("second child and parent: %b %b",
             shifted(b, before_fork), shifted(b, after_fork));
    $display("static processes: %b", shifted(static_a, static_b));
  end
endmodule

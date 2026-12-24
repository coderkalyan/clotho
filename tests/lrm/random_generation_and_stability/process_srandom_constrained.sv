// 18.13.3, 18.14.1: seeding a process also determines the values that
// std::randomize chooses under a constraint.
module top;
  typedef bit [3:0][31:0] seq_t;
  process p;
  seq_t   a, b;

  function automatic seq_t draw();
    seq_t s;
    int   v;
    for (int i = 0; i < 4; i++) begin
      void'(std::randomize(v) with { v > 0; });
      s[i] = v;
    end
    return s;
  endfunction

  initial begin
    p = process::self();
    p.srandom(5);
    a = draw();
    p.srandom(5);
    b = draw();
    $display("std::randomize with repeats: %b", a == b);
  end
endmodule

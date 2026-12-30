// A random guard does not discard an error that follows from state alone: RANDOM || ERROR is
// ERROR (Figure 18-3, applied to !b || body by a ruling). The call returns 0 even though b can
// only be 0, and changes nothing (18.6.3).
module t;
  class C;
    rand bit b;
    rand bit [3:0] n;
    logic [3:0] s[2] = '{4'd1, 4'bxxxx};
    constraint c { b -> n == s.sum(); }
    constraint off { b == 0; }
  endclass

  C c;
  int ret;

  initial begin
    c = new;
    c.n = 5;
    ret = c.randomize();
    $display("returned %0d: %0d", ret, c.n);
  end
endmodule

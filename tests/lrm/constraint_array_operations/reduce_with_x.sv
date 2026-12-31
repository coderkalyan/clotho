// A with expression over 2-state elements can still give x, here by dividing by zero (11.4.3).
// That is an evaluation error too (18.3), so the call returns 0 and changes nothing (18.6.3).
module t;
  class C;
    rand int n;
    bit [3:0] s[2] = '{0, 5};
    constraint c { n == s.sum() with (10 / item); }
  endclass

  C c;
  int ret;

  initial begin
    c = new;
    c.n = 7;
    ret = c.randomize();
    $display("returned %0d: %0d", ret, c.n);
  end
endmodule

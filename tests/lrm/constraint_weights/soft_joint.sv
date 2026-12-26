// Three soft constraints of which any two can hold together, but not all three: the one of the
// lowest priority is discarded (18.5.13, 18.5.13.1).
module t;
  class C;
    rand bit a, b;
    constraint c { soft a == b; soft a == 1; soft b == 0; }
  endclass

  C c;
  int ret;

  initial begin
    c = new;
    ret = c.randomize();
    $display("returned %0d a=%0d b=%0d", ret, c.a, c.b);
  end
endmodule

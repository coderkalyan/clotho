// If a condition of state variables is false, the dist is eliminated, and an x in its weight is no
// error (18.5.3, 18.5.12).
module t;
  class C;
    rand bit x;
    bit m;
    logic [3:0] w = 4'bxxxx;
    constraint c { if (m) x dist {0 := w, 1 := 1}; }
  endclass

  C c;
  int ret;

  initial begin
    c = new;
    c.m = 0;
    ret = c.randomize();
    $display("returned %0d", ret);
  end
endmodule

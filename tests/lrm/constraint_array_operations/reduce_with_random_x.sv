// Random element values for which the with expression gives x, here by dividing by zero (11.4.3),
// are excluded, and the call succeeds with the others (18.3, ruling).
module t;
  class C;
    rand bit [3:0] d[2];
    constraint c { d.sum() with (10 / item) < 100; }
  endclass

  C c;
  bit failed, zero;

  initial begin
    c = new;
    repeat (500) begin
      if (c.randomize() != 1) failed = 1;
      if (c.d[0] == 0 || c.d[1] == 0) zero = 1;
    end
    $display("failed: %0d", failed);
    $display("element is 0: %0d", zero);
  end
endmodule

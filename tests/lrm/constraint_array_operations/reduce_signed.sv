// A reduction over signed random elements is evaluated in their signed type, which wraps in
// its width (7.12.3, 11.6, 11.8).
module t;
  class C;
    rand bit signed [3:0] a[3];
    rand int total;
    constraint elements { foreach (a[i]) a[i] inside {[-8:7]}; }
    constraint wide { total == a.sum() with (int'(item)); total == -20; }
    constraint narrow { a.sum() < 0; }
  endclass

  C c;
  bit failed, wrong;
  bit signed [3:0] narrow;

  initial begin
    c = new;
    repeat (100) begin
      if (c.randomize() != 1) failed = 1;
      if (int'(c.a[0]) + int'(c.a[1]) + int'(c.a[2]) != -20) wrong = 1;
      narrow = c.a[0] + c.a[1] + c.a[2];
      if (narrow >= 0) wrong = 1;
    end
    $display("failed: %0d, wrong: %0d", failed, wrong);
  end
endmodule

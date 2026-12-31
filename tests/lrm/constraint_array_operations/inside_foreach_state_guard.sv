// `inside` over a state array as the guard of a foreach is decided before the loop: true,
// the body applies; false, it does not; an evaluation error in it fails the call (18.5.12).
module t;
  class C;
    bit [3:0] s[2] = '{1, 2};
    integer u[2] = '{1, 'x};
    bit [3:0] two = 2, seven = 7;
    rand bit [3:0] a[4];
    rand bit [3:0] b[4];
    rand bit [3:0] c[4];
    constraint yes { if (two inside {s}) foreach (a[i]) a[i] == 5; }
    constraint no { if (seven inside {s}) foreach (b[i]) b[i] == 5; }
    constraint error { if (two inside {u}) foreach (c[i]) c[i] == 5; }
  endclass

  C c = new;
  int ret;
  bit failed, wrong, varied;

  initial begin
    c.error.constraint_mode(0);
    repeat (50) begin
      if (c.randomize() != 1) failed = 1;
      foreach (c.a[i]) if (c.a[i] != 5) wrong = 1;
      foreach (c.b[i]) if (c.b[i] != 5) varied = 1;
    end
    $display("failed: %0d, wrong: %0d, b varies: %0d", failed, wrong, varied);
    c.error.constraint_mode(1);
    c.a = '{0, 0, 0, 0};
    ret = c.randomize();
    $display("error: returned %0d, a %0d %0d %0d %0d", ret, c.a[0], c.a[1], c.a[2], c.a[3]);
  end
endmodule

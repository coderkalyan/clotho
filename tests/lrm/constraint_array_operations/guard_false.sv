// A false state guard eliminates its constraint, which then can generate no error, whatever is
// wrong in it (18.5.12).
module t;
  class Reduction;
    rand bit [3:0] n;
    bit on;
    logic [3:0] s[2] = '{4'bxxxx, 4'd1};
    constraint c { on -> n == s.sum(); }
  endclass

  class Uniqueness;
    rand logic [3:0] n;
    bit on;
    logic [3:0] s[2] = '{4'bxxxx, 4'd1};
    constraint c { if (on) unique {n, s}; }
  endclass

  class Membership;
    rand bit [3:0] n;
    bit on;
    logic [3:0] s[2] = '{4'bxxxx, 4'd1};
    constraint c { on -> n inside {s}; }
  endclass

  class Index;
    rand bit [3:0] n;
    bit on;
    bit [3:0] a[2] = '{1, 2};
    int outside = 7;
    constraint c { if (on) n == a[outside]; }
  endclass

  Reduction r;
  Uniqueness u;
  Membership m;
  Index i;
  int ret;

  initial begin
    r = new;
    u = new;
    m = new;
    i = new;
    ret = r.randomize();
    $display("reduction: %0d", ret);
    ret = u.randomize();
    $display("unique: %0d", ret);
    ret = m.randomize();
    $display("inside: %0d", ret);
    ret = i.randomize();
    $display("index: %0d", ret);
  end
endmodule

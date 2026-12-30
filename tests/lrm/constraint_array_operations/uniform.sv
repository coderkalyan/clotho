// All legal combinations of values are equally likely (18.5.9).
//   Membership: x is 1 or 2, each with probability 1/2, however often the set repeats the 1.
//   Index: the 8 pairs (i, x) are equally likely, so x is 2 with probability 1/8.
//   Sum: the 16 values of a are equally likely, so n is 0 with probability 1/16.
//   Bound: the 11 pairs (i, x) with x <= s[i] are equally likely, so i is 7 with
//   probability 4/11.
// Each limit is more than 9 standard deviations from the expected count.
module t;
  class Membership;
    rand bit [1:0] x;
    bit [1:0] s[8] = '{1, 1, 1, 1, 1, 1, 1, 2};
    constraint c { x inside {s}; }
  endclass

  class Index;
    rand bit [2:0] i;
    rand bit [1:0] x;
    bit [1:0] s[8] = '{1, 1, 1, 1, 1, 1, 1, 2};
    constraint c { x == s[i]; }
  endclass

  class Bound;
    rand bit [2:0] i;
    rand bit [1:0] x;
    bit [1:0] s[8] = '{0, 0, 0, 0, 0, 0, 0, 3};
    constraint c { x <= s[i]; }
  endclass

  class Sum;
    rand bit a[4];
    rand bit [2:0] n;
    constraint c { n == a.sum() with (3'(item)); }
  endclass

  Membership m;
  Index i;
  Bound b;
  Sum s;
  bit failed;
  int twos_m, twos_i, zeros, lasts;

  initial begin
    m = new;
    i = new;
    s = new;
    b = new;
    repeat (4000) begin
      if (m.randomize() != 1) failed = 1;
      if (i.randomize() != 1) failed = 1;
      if (s.randomize() != 1) failed = 1;
      if (b.randomize() != 1) failed = 1;
      if (m.x == 2) twos_m++;
      if (i.x == 2) twos_i++;
      if (s.n == 0) zeros++;
      if (b.i == 7) lasts++;
    end
    $display("failed: %0d", failed);
    $display("inside, expected 2000, from 1500 to 2500: %0d", twos_m >= 1500 && twos_m <= 2500);
    $display("index, expected 500, from 250 to 750: %0d", twos_i >= 250 && twos_i <= 750);
    $display("sum, expected 250, from 100 to 400: %0d", zeros >= 100 && zeros <= 400);
    $display("bound, expected 1455, from 1000 to 1900: %0d", lasts >= 1000 && lasts <= 1900);
  end
endmodule

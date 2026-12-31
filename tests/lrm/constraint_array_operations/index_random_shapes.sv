// A random index into a random array: of a negative and of a descending declared range
// (7.4.2), of two dimensions (11.5.2), and of signed elements (11.8.1).
module t;
  class Negative;
    rand bit signed [2:0] i;
    rand bit [1:0] a[-2:1];
    constraint c { a[i] == 3; foreach (a[j]) (j != i) -> a[j] != 3; }
  endclass

  class Descending;
    rand bit [2:0] i;
    rand bit [1:0] a[6:4];
    constraint c { a[i] == 3; foreach (a[j]) (j != i) -> a[j] != 3; }
  endclass

  class Two;
    rand bit [1:0] y, z;
    rand bit [1:0] m[2][3];
    constraint c { m[y][z] == 3; foreach (m[j, k]) (j != y || k != z) -> m[j][k] != 3; }
  endclass

  class Signed;
    rand bit [1:0] y;
    rand int n;
    rand byte s[3];
    constraint c { s[y] < 0; n == s[y]; }
  endclass

  Negative a = new;
  Descending d = new;
  Two two = new;
  Signed s = new;
  bit [7:0] seen_a, seen_d, seen_s;
  bit [15:0] seen_two;
  int failed, wrong;

  initial begin
    repeat (300) begin
      if (!a.randomize() || !d.randomize() || !two.randomize() || !s.randomize()) failed++;
      else begin
        if (a.a[a.i] != 3 || d.a[d.i] != 3 || two.m[two.y][two.z] != 3) wrong++;
        if (s.n >= 0 || s.n != s.s[s.y]) wrong++;
        seen_a[int'(a.i) + 4] = 1;
        seen_d[d.i] = 1;
        seen_two[{two.y, two.z}] = 1;
        seen_s[s.y] = 1;
      end
    end
    $display("failed %0d, wrong %0d", failed, wrong);
    $display("%8b %8b %16b %8b", seen_a, seen_d, seen_two, seen_s);
  end
endmodule

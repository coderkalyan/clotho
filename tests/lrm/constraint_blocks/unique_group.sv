// The members of a unique group, here variables and an array slice, all differ. Elements
// outside the slice are not in the group (18.5.4).
module t;
  class C;
    rand bit [1:0] a[4];
    rand bit [1:0] b, excluded;
    constraint u { unique {b, a[2:3], excluded}; }
    constraint exclusion { excluded == 1; }
  endclass

  C c;
  bit [3:0] used;
  bit distinct, outside_excluded, outside_repeats;

  initial begin
    c = new;
    distinct = 1;
    repeat (1000) begin
      if (c.randomize() != 1) distinct = 0;
      used = 0;
      used[c.b] = 1;
      used[c.a[2]] = 1;
      used[c.a[3]] = 1;
      used[c.excluded] = 1;
      if (used != 4'b1111 || c.excluded != 1) distinct = 0;
      if (c.a[0] == 1) outside_excluded = 1;
      if (c.a[1] == c.a[2]) outside_repeats = 1;
    end
    $display("group distinct: %0d", distinct);
    $display("a[0] can be the excluded value: %0d", outside_excluded);
    $display("a[1] can equal a[2]: %0d", outside_repeats);
  end
endmodule

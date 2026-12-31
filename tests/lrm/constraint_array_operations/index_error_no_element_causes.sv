// An error that no random variable causes fails the call, also under a random guard and
// where the same expression has a random index (18.5.12, Figure 18-3). Row 1 of `Rows` has an
// element, so the `with` clause is written for it whichever row is selected (18.5.7.2).
module t;
  class Bit;
    bit [3:0] a[2] = '{1, 2};
    int k = 9;
    rand bit b;
    rand bit y;
    constraint c { b -> a[y][k] == 1; }
  endclass

  class Member;
    struct packed { bit [3:0] f; } a[2];
    int k = 9;
    rand bit b;
    rand bit y;
    constraint c { b -> a[y].f[k] == 0; }
  endclass

  class Packed;
    bit [1:0][3:0] a[2];
    int k = 9;
    rand bit b;
    rand bit y;
    constraint c { b -> a[y][k][1] == 0; }
  endclass

  class Iterator;
    bit [3:0] m[2][2];
    int k = 9;
    rand bit b;
    rand bit y;
    constraint c { b -> m[y].sum() with (int'(item[k])) == 0; }
  endclass

  class Up;
    bit [3:0] a[2];
    int k = 9;
    rand bit b;
    rand bit y;
    constraint c { b -> a[y][k+:2] == 0; }
  endclass

  class Down;
    bit [3:0] a[2];
    int k = 9;
    rand bit b;
    rand bit y;
    constraint c { b -> a[y][k-:2] == 0; }
  endclass

  class Base;
    bit [3:0] a[2];
    int z;
    rand bit b;
    rand bit y;
    constraint c { b -> a[y][(10 / z)+:2] == 0; }
  endclass

  class Divide;
    int m[2][2];
    int z;
    rand bit b;
    rand bit y;
    constraint c { b -> m[y].sum() with (item / z) == 0; }
  endclass

  class Modulo;
    int m[2][2];
    int z;
    rand bit b;
    rand bit y;
    constraint c { b -> m[y].sum() with (item % z) == 0; }
  endclass

  class Range;
    int m[2][2];
    int z;
    rand bit b;
    rand bit y;
    constraint c { b -> m[y].sum() with (int'(item inside {[0:10 / z]})) == 0; }
  endclass

  class Copies;
    bit [3:0] m[2][2];
    int z;
    rand bit b;
    rand bit y;
    constraint c { b -> m[y].sum() with (int'({2{4'(item + 1 / z)}})) == 0; }
  endclass

  class Added;
    bit [3:0] s[4];
    bit [3:0] m[2][2];
    int k = 7;
    rand bit [3:0] x;
    rand bit b;
    rand bit y;
    constraint c { b -> x == m[y].sum() with (item + s[k]); }
  endclass

  class Column;
    bit [3:0] m[2][2];
    int k = 7;
    rand bit [3:0] x;
    rand bit b;
    rand bit y;
    constraint c { b -> x == m[y][k]; }
  endclass

  class Set;
    bit [3:0] s[4];
    bit [3:0] m[2][2];
    int k = 7;
    rand bit b;
    rand bit y;
    constraint c { b -> s[k] inside {m[y]}; }
  endclass

  class NoRows;
    bit [3:0] s[4];
    bit [3:0] m[][];
    int k = 7;
    rand bit b;
    rand bit y;
    constraint c { b -> s[k] inside {m[y]}; }
  endclass

  class Rows;
    bit [3:0] s[4];
    bit [3:0] e[2][];
    int k = 7;
    rand bit [3:0] x;
    rand bit b;
    rand bit y;
    constraint c { x == e[y].sum() with (item + s[k]); }
  endclass

  Bit c_bit = new;
  Member c_member = new;
  Packed c_packed = new;
  Iterator c_iterator = new;
  Up c_up = new;
  Down c_down = new;
  Base c_base = new;
  Divide c_divide = new;
  Modulo c_modulo = new;
  Range c_range = new;
  Copies c_copies = new;
  Added c_added = new;
  Column c_column = new;
  Set c_set = new;
  NoRows c_norows = new;
  Rows c_rows = new;
  int solved[16];

  initial begin
    c_rows.e[1] = '{5};
    repeat (20) begin
      if (c_bit.randomize()) solved[0]++;
      if (c_member.randomize()) solved[1]++;
      if (c_packed.randomize()) solved[2]++;
      if (c_iterator.randomize()) solved[3]++;
      if (c_up.randomize()) solved[4]++;
      if (c_down.randomize()) solved[5]++;
      if (c_base.randomize()) solved[6]++;
      if (c_divide.randomize()) solved[7]++;
      if (c_modulo.randomize()) solved[8]++;
      if (c_range.randomize()) solved[9]++;
      if (c_copies.randomize()) solved[10]++;
      if (c_added.randomize()) solved[11]++;
      if (c_column.randomize()) solved[12]++;
      if (c_set.randomize()) solved[13]++;
      if (c_norows.randomize()) solved[14]++;
      if (c_rows.randomize()) solved[15]++;
    end
    foreach (solved[k]) $write("%0d ", solved[k]);
    $display("");
  end
endmodule

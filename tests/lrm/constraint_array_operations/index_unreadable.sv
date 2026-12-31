// An index value that selects something that cannot be read is excluded, and the call can
// succeed with another (docs/lrm/1010.md): a row with an x, reduced or used as a set, and a
// null handle.
module t;
  class Item;
    int x;
  endclass

  class Rows;
    rand bit [1:0] i, j;
    rand bit [3:0] y, z;
    integer m[2][2] = '{'{1, 2}, '{3, 'x}};
    constraint c { y inside {m[i]}; z == m[j].sum(); }
  endclass

  class Handles;
    rand bit [1:0] i;
    rand int y;
    Item h[3];
    constraint c { y == h[i].x; }
  endclass

  Rows r = new;
  Handles h = new;
  int bad;

  initial begin
    h.h[0] = new;
    h.h[0].x = 10;
    h.h[2] = new;
    h.h[2].x = 30;
    repeat (200) begin
      if (!r.randomize() || r.i != 0 || r.j != 0 || !(r.y inside {1, 2}) || r.z != 3) bad++;
      if (!h.randomize() || !((h.i == 0 && h.y == 10) || (h.i == 2 && h.y == 30))) bad++;
    end
    $display("bad %0d", bad);
    h.h[0] = null;
    h.h[2] = null;
    $display("all null: %0d", h.randomize());
  end
endmodule

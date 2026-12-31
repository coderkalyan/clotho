// In nested reductions the inner item hides the outer one, and an outer iterator with its own
// name stays visible in the inner with expression (7.12, 7.12.3, 7.12.4).
module t;
  class C;
    rand int hidden, visible;
    bit [3:0] m[2][2] = '{'{1, 2}, '{3, 4}};
    constraint c {
      hidden == m.sum() with (item.sum() with (int'(item) * item.index));
      visible == m.sum(row) with (row.sum(e) with (int'(e) * (10 * row.index + e.index)));
    }
  endclass

  C c;
  int ret;

  initial begin
    c = new;
    ret = c.randomize();
    $display("returned %0d", ret);
    $display("same name: %0d", c.hidden);
    $display("different names: %0d", c.visible);
  end
endmodule

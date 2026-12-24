// 8.25, 23.10.2: a specialization overrides parameters by order or by name; the rest
// keep their defaults, which follow the overridden ones.
class V #(int size = 1, int depth = size * 2);
  bit [size-1:0] a;
  function void show(string how);
    $display("%s size=%0d depth=%0d bits=%0d", how, size, depth, $bits(a));
  endfunction
endclass

module t;
  V a = new;
  V #(10) b = new;
  V #(10, 3) c = new;
  V #(.depth(9)) d = new;
  V #(.size(4)) e = new;
  V #(.size(), .depth(7)) f = new;
  initial begin
    a.show("none");
    b.show("first");
    c.show("both");
    d.show("named depth");
    e.show("named size");
    f.show("empty size");
  end
endmodule

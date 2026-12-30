// A reduction over random elements restricts them to exactly the combinations whose result, in
// the 2 bits of the element type, is the required one (7.12.3, 18.5.7.2, 18.3).
module t;
  class C;
    rand bit [1:0] s[2], p[2], a[2], o[2], x[2];
    constraint c {
      s.sum() == 1;
      p.product() == 2;
      a.and() == 1;
      o.or() == 1;
      x.xor() == 2;
    }
  endclass

  C c;
  bit failed;
  bit [15:0] seen_s, seen_p, seen_a, seen_o, seen_x;

  function automatic void show(string name, bit [15:0] seen);
    $write("%s:", name);
    for (int i = 0; i < 16; i++) if (seen[i]) $write(" %0d%0d", i / 4, i % 4);
    $write("\n");
  endfunction

  initial begin
    c = new;
    repeat (1000) begin
      if (c.randomize() != 1) failed = 1;
      seen_s[{c.s[0], c.s[1]}] = 1;
      seen_p[{c.p[0], c.p[1]}] = 1;
      seen_a[{c.a[0], c.a[1]}] = 1;
      seen_o[{c.o[0], c.o[1]}] = 1;
      seen_x[{c.x[0], c.x[1]}] = 1;
    end
    $display("failed: %0d", failed);
    show("sum", seen_s);
    show("product", seen_p);
    show("and", seen_a);
    show("or", seen_o);
    show("xor", seen_x);
  end
endmodule

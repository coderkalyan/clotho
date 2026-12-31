// A field of the packed structure that a random index selects can be constrained (7.2.1, 18.4). The
// other fields of the structure and the same field of the other elements stay free.
module t;
  typedef struct packed {
    bit [2:0] a;
    bit [3:0] b;
    bit [1:0] c;
  } fields_t;

  class C;
    rand bit [1:0] y;
    rand fields_t p[4];
    constraint c { p[y].b == 9; }
  endclass

  C c;
  bit failed, wrong, other_differs;
  bit [7:0] seen_a;
  bit [3:0] seen_c;
  bit seen[4];

  initial begin
    c = new;
    repeat (500) begin
      if (c.randomize() != 1) failed = 1;
      if (c.p[c.y].b != 9) wrong = 1;
      for (int j = 0; j < 4; j++) if (j != c.y && c.p[j].b != 9) other_differs = 1;
      seen_a[c.p[c.y].a] = 1;
      seen_c[c.p[c.y].c] = 1;
      seen[c.y] = 1;
    end
    $display("failed: %0d", failed);
    $display("wrong b: %0d", wrong);
    $display("b of another element is free: %0d", other_differs);
    $display("values of a: %b, of c: %b", seen_a, seen_c);
    $write("y:");
    foreach (seen[j]) if (seen[j]) $write(" %0d", j);
    $write("\n");
  end
endmodule

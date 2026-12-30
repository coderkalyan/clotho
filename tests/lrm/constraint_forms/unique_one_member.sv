// A group of fewer than two members has no effect (18.5.4), also where its member has an x, is
// an element outside its array (docs/lrm/991.md), or is a state member listed twice.
module t;
  class C;
    rand bit [1:0] y;
    logic [1:0] s;
    rand bit [1:0] a[2];
    bit [1:0] held[2];
    int i = 9;
    constraint k { unique { s }; unique { s, s }; unique { y }; unique { a[i] }; unique { held[i] }; }
  endclass

  C c = new;
  bit seen[4];
  int failed = 0;

  initial begin
    repeat (200) begin
      if (c.randomize() != 1) failed++;
      seen[c.y] = 1;
    end
    $display("failed %0d, y %b%b%b%b", failed, seen[0], seen[1], seen[2], seen[3]);
  end
endmodule

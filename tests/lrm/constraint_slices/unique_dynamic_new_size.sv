// A unique group over an indexed slice of a dynamic array has the selected elements of the size
// that the call chooses (18.5.4, 18.4, 7.4.5). The elements before the slice are not members.
module t;
  class C;
    rand bit [1:0] d[] = '{0};
    int p = 2;
    constraint size { d.size() == 5; }
    constraint c { unique {d[p +: 3]}; }
  endclass

  C c;
  bit failed, repeated, others_equal, other_equals_member;

  initial begin
    c = new;
    repeat (500) begin
      if (c.randomize() != 1) failed = 1;
      if (c.d[2] == c.d[3] || c.d[2] == c.d[4] || c.d[3] == c.d[4]) repeated = 1;
      if (c.d[0] == c.d[1]) others_equal = 1;
      if (c.d[1] == c.d[2]) other_equals_member = 1;
    end
    $display("failed %0d, repeated in slice %0d", failed, repeated);
    $display("d[0] can equal d[1] %0d, d[1] can equal d[2] %0d",
             others_equal, other_equals_member);
  end
endmodule

// The elements of a slice in a set can be random. They are solved together with x (18.3), and
// they are the elements of the array with the size that the call chooses (18.4). x equals one of
// them, and each of them can be the one.
module t;
  class C;
    rand bit [3:0] x;
    rand bit [3:0] d[] = '{0, 0};
    int p = 3;
    constraint size { d.size() == 5; }
    constraint c { x inside {d[p +: 2]}; }
  endclass

  C c;
  bit failed, wrong, only_3, only_4;

  initial begin
    c = new;
    repeat (300) begin
      if (c.randomize() != 1) failed = 1;
      if (c.x != c.d[3] && c.x != c.d[4]) wrong = 1;
      if (c.x == c.d[3] && c.x != c.d[4]) only_3 = 1;
      if (c.x != c.d[3] && c.x == c.d[4]) only_4 = 1;
    end
    $display("failed %0d, no match %0d", failed, wrong);
    $display("only d[3] matches %0d, only d[4] matches %0d", only_3, only_4);
  end
endmodule

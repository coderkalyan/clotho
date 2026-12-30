// A whole packed array is one member, compared as a vector. Its elements are not members and
// can be equal (18.5.4).
module t;
  class C;
    rand bit [1:0][1:0] pa;
    rand bit [1:0] b;
    rand bit [3:0] d;
    constraint u { unique {pa, d}; }
  endclass

  C c;
  bit failed, members_equal, elements_equal;

  initial begin
    c = new;
    repeat (200) begin
      if (c.randomize() != 1) failed = 1;
      if (c.pa == c.d) members_equal = 1;
      if (c.pa[0] == c.pa[1]) elements_equal = 1;
    end
    $display("failed: %0d", failed);
    $display("pa can equal d: %0d", members_equal);
    $display("pa[0] can equal pa[1]: %0d", elements_equal);
  end
endmodule

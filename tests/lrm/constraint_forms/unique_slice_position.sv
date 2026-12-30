// The size of a slice is constant, but a state variable can give its position, so the
// elements in the group follow the value of that variable (7.4.5, 18.5.4).
module t;
  class C;
    rand bit [1:0] a[4];
    rand bit [1:0] b;
    int k;
    constraint u { unique {b, a[k +: 2]}; }
  endclass

  C c;

  function automatic void show(int k, int outside);
    bit failed = 0;
    bit members_equal = 0;
    bit outside_equal = 0;
    c.k = k;
    repeat (1000) begin
      if (c.randomize() != 1) failed = 1;
      if (c.a[k] == c.b || c.a[k + 1] == c.b || c.a[k] == c.a[k + 1]) members_equal = 1;
      if (c.a[outside] == c.b) outside_equal = 1;
    end
    $display("k=%0d failed: %0d", k, failed);
    $display("k=%0d members can be equal: %0d", k, members_equal);
    $display("k=%0d b can equal a[%0d]: %0d", k, outside, outside_equal);
  endfunction

  initial begin
    c = new;
    show(0, 3);
    show(2, 0);
  end
endmodule

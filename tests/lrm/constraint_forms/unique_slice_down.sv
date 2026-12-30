// A slice [k -: 2] of an array declared [5:2] has the elements k and k-1, by the declared
// indexes of the array (7.4.5, 11.5.1, 18.5.4).
module t;
  class C;
    rand bit [1:0] a[5:2];
    rand bit [1:0] b;
    int k;
    constraint u { unique {b, a[k -: 2]}; }
  endclass

  C c;

  function automatic void show(int k, int outside);
    bit failed = 0;
    bit members_equal = 0;
    bit outside_equal = 0;
    c.k = k;
    repeat (1000) begin
      if (c.randomize() != 1) failed = 1;
      if (c.a[k] == c.b || c.a[k - 1] == c.b || c.a[k] == c.a[k - 1]) members_equal = 1;
      if (c.a[outside] == c.b) outside_equal = 1;
    end
    $display("k=%0d failed: %0d", k, failed);
    $display("k=%0d members can be equal: %0d", k, members_equal);
    $display("k=%0d b can equal a[%0d]: %0d", k, outside, outside_equal);
  endfunction

  initial begin
    c = new;
    show(5, 3);
    show(3, 4);
  end
endmodule

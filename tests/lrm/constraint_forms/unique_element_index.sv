// A member can be an array element selected by a constant or by a state variable, whose
// value at the call decides which element is in the group (18.4, 18.5.4).
module t;
  class C;
    rand bit [1:0] a[3];
    rand bit [1:0] b, d;
    int k;
    constraint by_state { unique {a[k], b}; }
    constraint by_constant { unique {a[1], d}; }
  endclass

  C c;

  function automatic void show(int k, int other);
    bit failed = 0;
    bit selected_equal = 0;
    bit other_equal = 0;
    bit constant_equal = 0;
    c.k = k;
    repeat (1000) begin
      if (c.randomize() != 1) failed = 1;
      if (c.a[k] == c.b) selected_equal = 1;
      if (c.a[other] == c.b) other_equal = 1;
      if (c.a[1] == c.d) constant_equal = 1;
    end
    $display("k=%0d failed: %0d", k, failed);
    $display("k=%0d b can equal a[%0d]: %0d", k, k, selected_equal);
    $display("k=%0d b can equal a[%0d]: %0d", k, other, other_equal);
    $display("k=%0d d can equal a[1]: %0d", k, constant_equal);
  endfunction

  initial begin
    c = new;
    show(0, 2);
    show(2, 0);
  end
endmodule

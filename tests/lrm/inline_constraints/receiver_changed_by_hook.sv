// The call randomizes the object that the handle referred to when it was made, also if
// pre_randomize() assigns another object to that handle (18.6.2, 18.7).
module t;
  typedef class C;
  C c, first, second;

  class C;
    rand bit [15:0] x;

    function void pre_randomize();
      c = second;
    endfunction
  endclass

  int ret;

  initial begin
    first = new;
    second = new;
    first.x = 5;
    second.x = 6;
    c = first;
    ret = c.randomize() with { x == 100; };
    $display("returned %0d: %0d %0d", ret, first.x, second.x);
  end
endmodule

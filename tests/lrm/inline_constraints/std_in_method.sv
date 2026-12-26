// std::randomize() in a method of a class does not randomize the object: the constraints
// and the hooks of the class have no part in it, and its properties are state variables
// (18.12, 18.12.1).
module t;
  class C;
    rand bit [15:0] x;
    constraint never { x > 5; x < 3; }

    function void pre_randomize();
      $display("pre");
    endfunction

    function void run();
      bit [15:0] v;
      int ret;
      ret = std::randomize(v) with { v == x + 1; };
      $display("returned %0d: %0d %0d", ret, v, x);
    endfunction
  endclass

  C c;

  initial begin
    c = new;
    c.x = 99;
    c.run();
  end
endmodule

// A static method has no object of its own, but this in an inline block is the object that is
// randomized, so it can be used there (8.11, 18.7).
module t;
  class C;
    rand bit [15:0] x;
  endclass

  class Caller;
    int x = 5;

    static function int run(C c);
      return c.randomize() with { this.x == 100; };
    endfunction
  endclass

  C c;
  int ret;

  initial begin
    c = new;
    ret = Caller::run(c);
    $display("returned %0d: %0d", ret, c.x);
  end
endmodule

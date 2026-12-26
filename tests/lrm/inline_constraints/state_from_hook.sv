// pre_randomize() runs before the constraints are solved, so an inline block uses the value
// that it gives to a property (18.6.2, 18.7).
module t;
  class C;
    rand bit [15:0] x;
    int target;

    function void pre_randomize();
      target = target + 100;
    endfunction
  endclass

  C c;
  int ret;

  initial begin
    c = new;
    repeat (2) begin
      ret = c.randomize() with { x == target; };
      $display("returned %0d: %0d", ret, c.x);
    end
  end
endmodule

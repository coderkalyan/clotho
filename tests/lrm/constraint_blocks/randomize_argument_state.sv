// randomize(x) makes only the variables it names random (18.11): y is state, so the constraint
// x < y holds for y == 2, and x takes 0 and 1 and no larger value. The call returns 1.
module t;
  class C;
    rand bit [2:0] x, y;
    constraint k { x < y; }
    function int go();
      return randomize(x);
    endfunction
  endclass

  initial begin
    automatic C c = new;
    bit seen[8];
    automatic int ok;
    c.y = 2;
    repeat (1000) begin
      ok = c.go();
      seen[c.x] = 1;
    end
    $display("%0d %0d %0d %0d", seen[0], seen[1], seen[2] || seen[3], c.y);
  end
endmodule
